// SPDX-FileCopyrightText: 2026 Eike Hein <hein@kde.org>
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

#include "TerminalPaletteModel.h"
#include "ConfigSync_p.h"
#include "TerminalColors.h"
#include "TerminalSettings.h"

#include <KConfig>
#include <KConfigGroup>
#include <KDirWatch>
#include <KLocalizedString>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QList>
#include <QPalette>
#include <QRegularExpression>
#include <QSet>
#include <QStandardPaths>
#include <QStringList>
#include <QTemporaryFile>
#include <QUuid>
#include <QVariant>
#include <QXmlStreamReader>
#include <algorithm>
#include <array>
#include <memory>
#include <optional>
#include <utility>

namespace Kwi
{
namespace
{
QString schemeDirectory()
{
    return QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + QStringLiteral("/kwi/color-schemes");
}

QString userDirectory()
{
    return schemeDirectory() + QStringLiteral("/user");
}

QString writableCustomPalettePath(const QString &id)
{
    const bool user = id.startsWith(QLatin1String("user:"));
    const bool imported = id.startsWith(QLatin1String("imported:"));
    if (!user && !imported)
        return {};
    const QString filename = id.sliced(user ? 5 : 9);
    if (!QRegularExpression(QStringLiteral("^[A-Za-z0-9_-]+\\.colorscheme$")).match(filename).hasMatch())
        return {};
    return (user ? userDirectory() : schemeDirectory()) + QLatin1Char('/') + filename;
}

struct ImportedScheme {
    QString format{};
    QColor foreground{};
    QColor background{};
    QColor selectionForeground{};
    QColor selectionBackground{};
    QColor boldForeground{};
    QColor cursor{};
    QColor cursorText{};
    std::array<QColor, 256> ansi{};
    std::array<bool, 256> hasAnsi{};
};

struct GhosttyThemeSelection {
    bool present{};
    bool valid{true};
    QString light;
    QString dark;
};

bool parseTextScheme(const QByteArray &bytes, const QString &extension, ImportedScheme &scheme);

QColor importedColor(QString value)
{
    value = value.trimmed();
    if (value.size() >= 2 && value.startsWith(QLatin1Char('"')) && value.endsWith(QLatin1Char('"'))) {
        value = value.sliced(1, value.size() - 2);
    }
    const QColor color{value};
    return color.isValid() && color.alpha() == 255 ? color : QColor{};
}

bool setImportedColor(ImportedScheme &scheme, QString key, const QString &rawValue, int ansiIndex = -1)
{
    const QColor color{importedColor(rawValue)};
    if (!color.isValid())
        return false;
    key = key.toLower();
    if (ansiIndex >= 0) {
        if (ansiIndex < int(scheme.ansi.size())) {
            scheme.ansi[ansiIndex] = color;
            scheme.hasAnsi[ansiIndex] = true;
        }
        return true;
    }
    if (key == QLatin1String("foreground") || key == QLatin1String("foreground-color"))
        scheme.foreground = color;
    else if (key == QLatin1String("background") || key == QLatin1String("background-color"))
        scheme.background = color;
    else if (key == QLatin1String("selection-foreground") || key == QLatin1String("selection_foreground"))
        scheme.selectionForeground = color;
    else if (key == QLatin1String("selection-background") || key == QLatin1String("selection_background"))
        scheme.selectionBackground = color;
    else if (key == QLatin1String("cursor-color") || key == QLatin1String("cursor"))
        scheme.cursor = color;
    else if (key == QLatin1String("cursor-text") || key == QLatin1String("cursor_text_color"))
        scheme.cursorText = color;
    else if (key == QLatin1String("bold-color") || key == QLatin1String("bright_foreground"))
        scheme.boldForeground = color;
    return true;
}

bool readPlistValue(QXmlStreamReader &reader, QVariant &value)
{
    const QString element{reader.name().toString()};
    if (element == QLatin1String("dict")) {
        QVariantMap map;
        while (reader.readNextStartElement()) {
            if (reader.name() != QLatin1String("key"))
                return false;
            const QString key{reader.readElementText()};
            if (key.isEmpty() || !reader.readNextStartElement())
                return false;
            QVariant child;
            if (!readPlistValue(reader, child))
                return false;
            map.insert(key, child);
        }
        value = map;
        return !reader.hasError();
    }
    if (element == QLatin1String("string") || element == QLatin1String("real") || element == QLatin1String("integer")) {
        value = reader.readElementText();
        return !reader.hasError();
    }
    if (element == QLatin1String("true") || element == QLatin1String("false")) {
        value = element == QLatin1String("true");
        reader.skipCurrentElement();
        return !reader.hasError();
    }
    return false;
}

QColor itermColor(const QVariant &value)
{
    const auto components = value.toMap();
    if (components.isEmpty())
        return {};
    const auto component = [&components](const QString &key, double &result) {
        bool ok = false;
        result = components.value(key).toString().toDouble(&ok);
        return ok && result >= 0.0 && result <= 1.0;
    };
    double red = 0.0;
    double green = 0.0;
    double blue = 0.0;
    double alpha = 1.0;
    if (!component(QStringLiteral("Red Component"), red) || !component(QStringLiteral("Green Component"), green)
        || !component(QStringLiteral("Blue Component"), blue))
        return {};
    if (components.contains(QStringLiteral("Alpha Component")) && (!component(QStringLiteral("Alpha Component"), alpha) || alpha != 1.0))
        return {};
    return QColor::fromRgbF(red, green, blue, alpha);
}

GhosttyThemeSelection parseGhosttyThemeSelection(const QByteArray &bytes)
{
    GhosttyThemeSelection selection;
    const QString text{QString::fromUtf8(bytes)};
    if (text.toUtf8() != bytes) {
        selection.valid = false;
        return selection;
    }

    const QRegularExpression assignment{QStringLiteral("^theme\\s*=\\s*(.*?)\\s*(?:#.*)?$")};
    const QRegularExpression variant{QStringLiteral("^(light|dark)\\s*:\\s*(.+)$"), QRegularExpression::CaseInsensitiveOption};
    for (QString line : text.split(QLatin1Char('\n'))) {
        line = line.trimmed();
        if (line.isEmpty() || line.startsWith(QLatin1Char('#')))
            continue;
        const auto match = assignment.match(line);
        if (!match.hasMatch())
            continue;
        if (selection.present) {
            selection.valid = false;
            return selection;
        }
        selection.present = true;
        QString value{match.captured(1).trimmed()};
        if (value.size() >= 2 && value.startsWith(QLatin1Char('"')) && value.endsWith(QLatin1Char('"')))
            value = value.sliced(1, value.size() - 2).trimmed();
        const auto variants = value.split(QLatin1Char(','), Qt::KeepEmptyParts);
        if (variants.size() != 2) {
            selection.valid = false;
            return selection;
        }
        for (const auto &item : variants) {
            const auto variantMatch = variant.match(item.trimmed());
            if (!variantMatch.hasMatch()) {
                selection.valid = false;
                return selection;
            }
            const QString name{variantMatch.captured(2).trimmed()};
            if (name.isEmpty()) {
                selection.valid = false;
                return selection;
            }
            QString &target = variantMatch.captured(1).compare(QLatin1String("light"), Qt::CaseInsensitive) == 0 ? selection.light : selection.dark;
            if (!target.isEmpty()) {
                selection.valid = false;
                return selection;
            }
            target = name;
        }
        if (selection.light.isEmpty() || selection.dark.isEmpty())
            selection.valid = false;
    }
    return selection;
}

QString resolveGhosttyTheme(const QString &name, const QString &sourcePath)
{
    QStringList candidates;
    QString resolvedName{name};
    if (resolvedName.startsWith(QStringLiteral("~/")))
        resolvedName = QDir::home().filePath(resolvedName.sliced(2));
    const QFileInfo requested{resolvedName};
    if (requested.isAbsolute()) {
        candidates.append(requested.filePath());
    } else {
        if (resolvedName.contains(QLatin1Char('/')) || resolvedName.contains(QLatin1Char('\\')))
            return {};
        candidates.append(QDir{QFileInfo{sourcePath}.absolutePath()}.filePath(QStringLiteral("themes/") + resolvedName));
        const QString configTheme = QDir{QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation)}
                                        .filePath(QStringLiteral("ghostty/themes/") + resolvedName);
        candidates.append(configTheme);
        candidates.append(QStandardPaths::locateAll(QStandardPaths::GenericDataLocation,
                                                     QStringLiteral("ghostty/themes/") + resolvedName,
                                                     QStandardPaths::LocateFile));
    }
    for (const auto &candidate : candidates) {
        const QFileInfo info{candidate};
        if (info.isFile() && info.isReadable() && info.size() <= 256 * 1024)
            return info.canonicalFilePath();
    }
    return {};
}

bool loadGhosttyTheme(const QString &name, const QString &sourcePath, ImportedScheme &scheme)
{
    const QString path{resolveGhosttyTheme(name, sourcePath)};
    if (path.isEmpty())
        return false;
    QFile input{path};
    if (!input.open(QIODevice::ReadOnly))
        return false;
    const QByteArray bytes{input.readAll()};
    return bytes.size() <= 256 * 1024 && parseTextScheme(bytes, {}, scheme) && scheme.foreground.isValid() && scheme.background.isValid()
        && std::all_of(scheme.hasAnsi.cbegin(), scheme.hasAnsi.cbegin() + 8, [](bool present) {
               return present;
           });
}

void applyGhosttyOverrides(ImportedScheme &target, const ImportedScheme &overrides)
{
    if (overrides.foreground.isValid())
        target.foreground = overrides.foreground;
    if (overrides.background.isValid())
        target.background = overrides.background;
    if (overrides.selectionForeground.isValid())
        target.selectionForeground = overrides.selectionForeground;
    if (overrides.selectionBackground.isValid())
        target.selectionBackground = overrides.selectionBackground;
    if (overrides.boldForeground.isValid())
        target.boldForeground = overrides.boldForeground;
    if (overrides.cursor.isValid())
        target.cursor = overrides.cursor;
    if (overrides.cursorText.isValid())
        target.cursorText = overrides.cursorText;
    for (int index = 0; index < int(target.ansi.size()); ++index) {
        if (overrides.hasAnsi[index]) {
            target.ansi[index] = overrides.ansi[index];
            target.hasAnsi[index] = true;
        }
    }
}

bool parseItermScheme(const QByteArray &bytes, ImportedScheme &scheme)
{
    const auto lowerBytes = bytes.toLower();
    if (lowerBytes.contains("<!doctype") || lowerBytes.contains("<!entity"))
        return false;
    QXmlStreamReader reader{bytes};
    while (!reader.atEnd() && !reader.isStartElement()) {
        if (reader.readNext() == QXmlStreamReader::DTD)
            return false;
    }
    if (!reader.isStartElement() || reader.name() != QLatin1String("plist") || !reader.readNextStartElement() || reader.name() != QLatin1String("dict"))
        return false;
    QVariant root;
    if (!readPlistValue(reader, root))
        return false;
    while (!reader.atEnd()) {
        if (reader.readNext() == QXmlStreamReader::StartElement || reader.tokenType() == QXmlStreamReader::DTD)
            return false;
    }
    if (reader.hasError())
        return false;

    const auto colors = root.toMap();
    scheme.format = QStringLiteral("iTerm2");
    for (int index = 0; index < 256; ++index) {
        const QString key{QStringLiteral("Ansi %1 Color").arg(index)};
        if (!colors.contains(key))
            continue;
        const QColor color{itermColor(colors.value(key))};
        if (!color.isValid())
            return false;
        scheme.ansi[index] = color;
        scheme.hasAnsi[index] = true;
    }
    const auto set = [&colors, &scheme](const QString &source, const QString &target) {
        const QColor color{itermColor(colors.value(source))};
        if (!colors.contains(source))
            return true;
        if (!color.isValid())
            return false;
        return setImportedColor(scheme, target, color.name(QColor::HexRgb));
    };
    return set(QStringLiteral("Foreground Color"), QStringLiteral("foreground")) && set(QStringLiteral("Background Color"), QStringLiteral("background"))
        && set(QStringLiteral("Selected Text Color"), QStringLiteral("selection-foreground"))
        && set(QStringLiteral("Selection Color"), QStringLiteral("selection-background")) && set(QStringLiteral("Bold Color"), QStringLiteral("bold-color"))
        && set(QStringLiteral("Cursor Color"), QStringLiteral("cursor-color")) && set(QStringLiteral("Cursor Text Color"), QStringLiteral("cursor-text"));
}

int ansiNameIndex(QString key)
{
    key = key.toLower();
    if (key == QLatin1String("black"))
        return 0;
    if (key == QLatin1String("red"))
        return 1;
    if (key == QLatin1String("green"))
        return 2;
    if (key == QLatin1String("yellow"))
        return 3;
    if (key == QLatin1String("blue"))
        return 4;
    if (key == QLatin1String("magenta") || key == QLatin1String("purple"))
        return 5;
    if (key == QLatin1String("cyan"))
        return 6;
    if (key == QLatin1String("white"))
        return 7;
    return -1;
}

bool parseTextScheme(const QByteArray &bytes, const QString &extension, ImportedScheme &scheme)
{
    const QString text{QString::fromUtf8(bytes)};
    if (text.toUtf8() != bytes)
        return false;
    const bool alacritty = extension.compare(QLatin1String("toml"), Qt::CaseInsensitive) == 0;
    const bool ghostty = !alacritty && text.contains(QRegularExpression(QStringLiteral("(?m)^\\s*[A-Za-z0-9_-]+\\s*=")));
    scheme.format = alacritty ? QStringLiteral("Alacritty") : ghostty ? QStringLiteral("Ghostty") : QStringLiteral("kitty");
    QString section;
    const QRegularExpression assignment{QStringLiteral("^([A-Za-z_]+)\\s*=\\s*\"([^\"]+)\"\\s*(?:#.*)?$")};
    const QRegularExpression kittyPair{QStringLiteral("^([A-Za-z0-9_]+)\\s+(#[0-9A-Fa-f]{6}|[A-Za-z]+)\\s*$")};
    const QRegularExpression ghosttyPalette{QStringLiteral("^([0-9]{1,3})\\s*=\\s*(#[0-9A-Fa-f]{6}|[A-Za-z]+)(?:\\s+#.*)?$")};
    for (QString line : text.split(QLatin1Char('\n'))) {
        line = line.trimmed();
        if (line.isEmpty() || line.startsWith(QLatin1Char('#')))
            continue;
        if (alacritty && line.startsWith(QLatin1Char('[')) && line.endsWith(QLatin1Char(']'))) {
            section = line.sliced(1, line.size() - 2).trimmed().toLower();
            continue;
        }
        if (alacritty) {
            const auto match = assignment.match(line);
            if (!match.hasMatch())
                continue;
            const QString key{match.captured(1).toLower()};
            if (section == QLatin1String("colors.primary")) {
                if (key == QLatin1String("foreground") || key == QLatin1String("background") || key == QLatin1String("bright_foreground")) {
                    if (!setImportedColor(scheme, key, match.captured(2)))
                        return false;
                }
            } else if (section == QLatin1String("colors.normal") || section == QLatin1String("colors.bright")) {
                const int index = ansiNameIndex(key);
                if (index >= 0 && !setImportedColor(scheme, key, match.captured(2), index + (section == QLatin1String("colors.bright") ? 8 : 0)))
                    return false;
            } else if (section == QLatin1String("colors.selection") || section == QLatin1String("colors.cursor")) {
                if (key == QLatin1String("text") || key == QLatin1String("background") || key == QLatin1String("cursor")) {
                    const QString mapped = section == QLatin1String("colors.selection")
                        ? (key == QLatin1String("text") ? QStringLiteral("selection-foreground") : QStringLiteral("selection-background"))
                        : (key == QLatin1String("text") ? QStringLiteral("cursor-text") : QStringLiteral("cursor-color"));
                    if (!setImportedColor(scheme, mapped, match.captured(2)))
                        return false;
                }
            }
            continue;
        }
        if (ghostty) {
            const qsizetype separator = line.indexOf(QLatin1Char('='));
            if (separator < 1)
                continue;
            const QString key{line.first(separator).trimmed().toLower()};
            const QString value{line.sliced(separator + 1).trimmed()};
            if (key == QLatin1String("palette")) {
                const auto match = ghosttyPalette.match(value);
                if (!match.hasMatch())
                    return false;
                bool ok = false;
                const int index = match.captured(1).toInt(&ok);
                if (!ok || index > 255 || !setImportedColor(scheme, {}, match.captured(2), index))
                    return false;
            } else if (key == QLatin1String("foreground") || key == QLatin1String("background") || key == QLatin1String("selection-foreground")
                       || key == QLatin1String("selection-background") || key == QLatin1String("cursor-color") || key == QLatin1String("cursor-text")
                       || key == QLatin1String("bold-color")) {
                if (!setImportedColor(scheme, key, value))
                    return false;
            }
            continue;
        }
        const auto match = kittyPair.match(line);
        if (!match.hasMatch())
            continue;
        const QString key{match.captured(1).toLower()};
        const auto paletteMatch = QRegularExpression(QStringLiteral("^color([0-9]{1,3})$")).match(key);
        if (paletteMatch.hasMatch()) {
            bool ok = false;
            const int index = paletteMatch.captured(1).toInt(&ok);
            if (!ok || index > 255 || !setImportedColor(scheme, {}, match.captured(2), index))
                return false;
        } else if (key == QLatin1String("foreground") || key == QLatin1String("background") || key == QLatin1String("selection_foreground")
                   || key == QLatin1String("selection_background") || key == QLatin1String("cursor") || key == QLatin1String("cursor_text_color")) {
            if (!setImportedColor(scheme, key, match.captured(2)))
                return false;
        }
    }
    return true;
}
}

TerminalPaletteModel::TerminalPaletteModel(TerminalSettings *settings, QObject *parent)
    : QObject{parent}
    , m_settings{settings}
{
    Q_ASSERT(settings);

    connect(settings, &TerminalSettings::colorSchemeChanged, this, &TerminalPaletteModel::changed);
}

void TerminalPaletteModel::ensureWatcher() const
{
    if (m_watcherReady) return;
    m_watcherReady = true;
    auto *model = const_cast<TerminalPaletteModel *>(this);
    auto *watcher = new KDirWatch(model);
    const auto dataDirectories = QStandardPaths::standardLocations(QStandardPaths::GenericDataLocation);

    for (const auto &directory : dataDirectories) {
        watcher->addDir(directory + QStringLiteral("/konsole"), KDirWatch::WatchFiles);
        watcher->addDir(directory + QStringLiteral("/kwi/color-schemes/stock"), KDirWatch::WatchFiles);
    }

    watcher->addDir(schemeDirectory(), KDirWatch::WatchFiles);
    watcher->addDir(userDirectory(), KDirWatch::WatchFiles);
    connect(watcher, &KDirWatch::dirty, model, &TerminalPaletteModel::refresh);
    connect(watcher, &KDirWatch::created, model, &TerminalPaletteModel::refresh);
    connect(watcher, &KDirWatch::deleted, model, &TerminalPaletteModel::refresh);
}

void TerminalPaletteModel::refresh()
{
    m_entries.clear();
    Q_EMIT changed();
}

int TerminalPaletteModel::indexOfScheme(QStringView id) const
{
    const auto selectedId = canonicalTerminalPaletteId(id);
    const auto schemes = entries();

    for (qsizetype index{0}; index < schemes.size(); ++index) {
        if (schemes[index].toMap().value(QStringLiteral("id")).toString() == selectedId) {
            return index;
        }
    }

    return -1;
}

int TerminalPaletteModel::currentIndex() const
{
    return std::max(0, indexOfScheme(m_settings->colorScheme()));
}

bool TerminalPaletteModel::canRemoveCurrent() const
{
    return entries().value(currentIndex()).toMap().value(QStringLiteral("editable")).toBool();
}

bool TerminalPaletteModel::canEditCurrent() const
{
    return indexOfScheme(m_settings->colorScheme()) >= 0;
}

QString TerminalPaletteModel::errorString() const
{
    return m_error;
}

QVariantList TerminalPaletteModel::entries() const
{
    ensureWatcher();
    if (!m_entries.isEmpty()) {
        return m_entries;
    }

    m_entries = {
        QVariantMap{{QStringLiteral("id"), QStringLiteral("system")},
                    {QStringLiteral("name"), i18nc("@item:inlistbox", "System")},
                    {QStringLiteral("editable"), false}},
    };

    QSet<QString> ids{};
    const auto appendDirectory = [this, &ids](const QString &directory, const QString &prefix, bool translateName = false) {
        const auto files = QDir(directory).entryInfoList({QStringLiteral("*.colorscheme")}, QDir::Files | QDir::Readable, QDir::Name | QDir::IgnoreCase);

        for (const auto &file : files) {
            const QString id{prefix + file.fileName()};

            if (ids.contains(id)) {
                continue;
            }

            const auto palette = loadTerminalPaletteFile(file.filePath(), QGuiApplication::palette());

            if (!palette) {
                continue;
            }

            ids.insert(id);
            QString name{palette->description.trimmed()};

            if (translateName) {
                // Messages.sh extracts the stock descriptions into Kwi's catalog.
                name = i18n(name.toUtf8().constData());
            }

            m_entries.append(
                QVariantMap{{QStringLiteral("id"), id}, {QStringLiteral("name"), name}, {QStringLiteral("editable"), prefix != QLatin1String("konsole:")}});
        }
    };

    const auto stockDirectories =
        QStandardPaths::locateAll(QStandardPaths::GenericDataLocation, QStringLiteral("kwi/color-schemes/stock"), QStandardPaths::LocateDirectory);

    for (const auto &directory : stockDirectories) {
        appendDirectory(directory, QStringLiteral("konsole:"), true);
    }

    const auto konsoleDirectories = QStandardPaths::locateAll(QStandardPaths::GenericDataLocation, QStringLiteral("konsole"), QStandardPaths::LocateDirectory);

    for (const auto &directory : konsoleDirectories) {
        appendDirectory(directory, QStringLiteral("konsole:"));
    }

    appendDirectory(schemeDirectory(), QStringLiteral("imported:"));
    appendDirectory(userDirectory(), QStringLiteral("user:"));

    std::sort(m_entries.begin() + 1, m_entries.end(), [](const QVariant &left, const QVariant &right) {
        return QString::localeAwareCompare(left.toMap().value(QStringLiteral("name")).toString(), right.toMap().value(QStringLiteral("name")).toString()) < 0;
    });

    return m_entries;
}

bool TerminalPaletteModel::importScheme(const QUrl &url)
{
    if (!url.isLocalFile()) {
        setError(i18nc("@info", "Choose a local terminal color scheme file."));

        return false;
    }

    const QFileInfo source{url.toLocalFile()};

    if (!source.isFile() || !source.isReadable() || source.size() > 256 * 1024) {
        setError(i18nc("@info", "The color scheme could not be read or is too large."));

        return false;
    }

    if (source.suffix().compare(QLatin1String("colorscheme"), Qt::CaseInsensitive) == 0) {
        const auto palette = loadTerminalPaletteFile(source.filePath(), QGuiApplication::palette());
        if (!palette) {
            setError(i18nc("@info", "This file does not contain a valid terminal color scheme."));
            return false;
        }
        if (!validateName({}, palette->description.trimmed()))
            return false;
        const QString filename{QUuid::createUuid().toString(QUuid::WithoutBraces) + QStringLiteral(".colorscheme")};
        if (!QDir{}.mkpath(userDirectory())) {
            setError(i18nc("@info", "The color scheme directory could not be created."));
            return false;
        }
        const KConfig sourceConfig{source.filePath(), KConfig::SimpleConfig};
        const std::unique_ptr<KConfig> target{sourceConfig.copyTo(userDirectory() + QLatin1Char('/') + filename)};
        KConfigGroup(target.get(), QStringLiteral("General")).writeEntry("Description", palette->description.trimmed());
        if (!syncConfig(*target)) {
            setError(i18nc("@info", "The imported color scheme could not be saved."));
            return false;
        }
        refresh();
        m_settings->setColorScheme(QStringLiteral("user:") + filename);
        m_settings->save();
        clearError();
        return true;
    }

    QFile input{source.filePath()};
    if (!input.open(QIODevice::ReadOnly)) {
        setError(i18nc("@info", "The color scheme could not be read."));
        return false;
    }
    const QByteArray bytes{input.readAll()};

    const auto variantDefaults = terminalColors(QStringLiteral("system"), QGuiApplication::palette()).ansi;
    const auto variantAppPalette = QGuiApplication::palette();
    const auto uniqueName = [this](const QString &baseName) {
        QString name{baseName.left(80).trimmed()};
        const QString initial{name};
        for (int suffix = 2; std::ranges::any_of(entries(), [&name](const QVariant &entry) {
                 return entry.toMap().value(QStringLiteral("name")).toString().compare(name, Qt::CaseInsensitive) == 0;
             }); ++suffix) {
            const QString postfix{QStringLiteral(" %1").arg(suffix)};
            name = initial.left(80 - postfix.size()).trimmed() + postfix;
        }
        return name;
    };
    const auto saveVariant = [this, &variantDefaults, &variantAppPalette, &uniqueName](const ImportedScheme &scheme, const QString &name) {
        QVariantList ansi;
        ansi.reserve(256);
        for (int index = 0; index < 256; ++index) {
            QColor color;
            if (scheme.hasAnsi[index])
                color = scheme.ansi[index];
            else if (index < 16)
                color = scheme.ansi[index % 8];
            else
                color = QColor::fromRgb(variantDefaults.at(index));
            ansi.append(color);
        }
        const QColor selectionForeground = scheme.selectionForeground.isValid()
            ? scheme.selectionForeground
            : variantAppPalette.color(QPalette::Active, QPalette::HighlightedText);
        const QColor selectionBackground = scheme.selectionBackground.isValid()
            ? scheme.selectionBackground
            : variantAppPalette.color(QPalette::Active, QPalette::Highlight);
        const QString storedName{uniqueName(name)};
        if (!saveScheme({},
                        storedName,
                        scheme.foreground,
                        scheme.background,
                        selectionForeground,
                        selectionBackground,
                        ansi,
                        scheme.boldForeground,
                        false,
                        {},
                        scheme.cursor,
                        scheme.cursorText,
                        false))
            return QString{};
        for (const auto &entry : entries()) {
            const auto values = entry.toMap();
            if (values.value(QStringLiteral("name")).toString() == storedName)
                return values.value(QStringLiteral("id")).toString();
        }
        return QString{};
    };
    const auto activateVariants = [this](const QString &lightId, const QString &darkId, const QString &fallbackId, const QStringList &created) {
        const QString oldLight{m_settings->lightColorScheme()};
        const QString oldDark{m_settings->darkColorScheme()};
        const QString oldFallback{m_settings->colorScheme()};
        if (!lightId.isEmpty())
            m_settings->setLightColorScheme(lightId);
        if (!darkId.isEmpty())
            m_settings->setDarkColorScheme(darkId);
        if (!fallbackId.isEmpty())
            m_settings->setColorScheme(fallbackId);
        const bool selected = (lightId.isEmpty() || m_settings->lightColorScheme() == lightId)
            && (darkId.isEmpty() || m_settings->darkColorScheme() == darkId) && (fallbackId.isEmpty() || m_settings->colorScheme() == fallbackId);
        if (!selected) {
            m_settings->setLightColorScheme(oldLight);
            m_settings->setDarkColorScheme(oldDark);
            m_settings->setColorScheme(oldFallback);
            for (const auto &id : created)
                removeScheme(id);
            setError(i18nc("@info", "The imported theme variants could not be selected because appearance settings are locked."));
            return false;
        }
        m_settings->save();
        clearError();
        return true;
    };

    if (source.suffix().compare(QLatin1String("itermcolors"), Qt::CaseInsensitive) != 0
        && source.suffix().compare(QLatin1String("toml"), Qt::CaseInsensitive) != 0) {
        const GhosttyThemeSelection selection{parseGhosttyThemeSelection(bytes)};
        if (selection.present) {
            if (!selection.valid) {
                setError(i18nc("@info", "The Ghostty theme setting must name exactly one light and one dark theme."));
                return false;
            }

            ImportedScheme light;
            ImportedScheme dark;
            ImportedScheme overrides;
            if (!loadGhosttyTheme(selection.light, source.filePath(), light) || !loadGhosttyTheme(selection.dark, source.filePath(), dark)
                || !parseTextScheme(bytes, source.suffix(), overrides)) {
                setError(i18nc("@info", "Both Ghostty theme files must be available and contain opaque foreground, background, and eight ANSI colors."));
                return false;
            }
            applyGhosttyOverrides(light, overrides);
            applyGhosttyOverrides(dark, overrides);

            const QString lightId{saveVariant(light, i18nc("@item color scheme", "Ghostty light: %1", selection.light))};
            if (lightId.isEmpty())
                return false;
            const QString darkId{saveVariant(dark, i18nc("@item color scheme", "Ghostty dark: %1", selection.dark))};
            if (darkId.isEmpty()) {
                removeScheme(lightId);
                return false;
            }
            return activateVariants(lightId, darkId, {}, {lightId, darkId});
        }
    }

    const QString sourceName{source.fileName().toLower()};
    const bool kittyAutoTheme = sourceName == QLatin1String("light-theme.auto.conf") || sourceName == QLatin1String("dark-theme.auto.conf")
        || sourceName == QLatin1String("no-preference-theme.auto.conf");
    if (kittyAutoTheme) {
        const QDir directory{source.absolutePath()};
        QString lightId;
        QString darkId;
        QString fallbackId;
        QStringList created;
        const std::array<std::pair<QString, QString>, 3> variants{{
            {QStringLiteral("light"), QStringLiteral("light-theme.auto.conf")},
            {QStringLiteral("dark"), QStringLiteral("dark-theme.auto.conf")},
            {QStringLiteral("no-preference"), QStringLiteral("no-preference-theme.auto.conf")},
        }};
        QList<std::pair<QString, ImportedScheme>> parsedVariants;
        for (const auto &[mode, fileName] : variants) {
            const QString path{directory.filePath(fileName)};
            const QFileInfo info{path};
            if (!info.exists())
                continue;
            if (!info.isFile() || !info.isReadable() || info.size() > 256 * 1024) {
                setError(i18nc("@info", "A kitty automatic theme file could not be read or is too large."));
                return false;
            }
            QByteArray variantBytes;
            if (info.canonicalFilePath() == source.canonicalFilePath()) {
                variantBytes = bytes;
            } else {
                QFile variantFile{path};
                if (!variantFile.open(QIODevice::ReadOnly)) {
                    setError(i18nc("@info", "A kitty automatic theme file could not be read."));
                    return false;
                }
                variantBytes = variantFile.readAll();
            }
            ImportedScheme scheme;
            if (variantBytes.size() > 256 * 1024 || !parseTextScheme(variantBytes, QStringLiteral("conf"), scheme) || !scheme.foreground.isValid()
                || !scheme.background.isValid() || std::any_of(scheme.hasAnsi.cbegin(), scheme.hasAnsi.cbegin() + 8, [](bool present) {
                       return !present;
                   })) {
                setError(i18nc("@info", "Each kitty automatic theme file must define opaque foreground, background, and eight ANSI colors."));
                return false;
            }
            parsedVariants.append({mode, scheme});
        }

        for (const auto &[mode, scheme] : parsedVariants) {
            const QString id{saveVariant(scheme, i18nc("@item color scheme", "kitty %1 theme", mode))};
            if (id.isEmpty()) {
                for (const auto &createdId : created)
                    removeScheme(createdId);
                return false;
            }
            created.append(id);
            if (mode == QLatin1String("light"))
                lightId = id;
            else if (mode == QLatin1String("dark"))
                darkId = id;
            else
                fallbackId = id;
        }
        return activateVariants(lightId, darkId, fallbackId, created);
    }

    ImportedScheme imported;
    const bool parsed = source.suffix().compare(QLatin1String("itermcolors"), Qt::CaseInsensitive) == 0 ? parseItermScheme(bytes, imported)
                                                                                                        : parseTextScheme(bytes, source.suffix(), imported);
    if (!parsed || !imported.foreground.isValid() || !imported.background.isValid()
        || std::any_of(imported.hasAnsi.cbegin(), imported.hasAnsi.cbegin() + 8, [](bool present) {
               return !present;
           })) {
        setError(i18nc("@info",
                       "The file must define opaque foreground and background colors and all eight standard terminal colors. Supported formats are Konsole, "
                       "iTerm2, kitty, Ghostty, and Alacritty."));
        return false;
    }

    QVariantList ansi;
    ansi.reserve(256);
    const auto defaults = terminalColors(QStringLiteral("system"), QGuiApplication::palette()).ansi;
    for (int index = 0; index < 256; ++index) {
        if (!imported.hasAnsi[index]) {
            if (index < 16)
                imported.ansi[index] = imported.ansi[index % 8];
            else
                imported.ansi[index] = QColor::fromRgb(defaults.at(index));
        }
        ansi.append(imported.ansi[index]);
    }
    const auto appPalette = QGuiApplication::palette();
    const QColor selectionForeground =
        imported.selectionForeground.isValid() ? imported.selectionForeground : appPalette.color(QPalette::Active, QPalette::HighlightedText);
    const QColor selectionBackground =
        imported.selectionBackground.isValid() ? imported.selectionBackground : appPalette.color(QPalette::Active, QPalette::Highlight);
    QString baseName{source.completeBaseName()};
    if (baseName.isEmpty())
        baseName = source.fileName();
    baseName = i18nc("@item color scheme", "%1: %2", imported.format, baseName).left(80).trimmed();
    QString name{baseName};
    for (int suffix = 2; std::ranges::any_of(entries(),
                                             [&name](const QVariant &entry) {
                                                 return entry.toMap().value(QStringLiteral("name")).toString().compare(name, Qt::CaseInsensitive) == 0;
                                             });
         ++suffix) {
        const auto postfix = QStringLiteral(" %1").arg(suffix);
        name = baseName.left(80 - postfix.size()).trimmed() + postfix;
    }
    if (!saveScheme({},
                    name,
                    imported.foreground,
                    imported.background,
                    selectionForeground,
                    selectionBackground,
                    ansi,
                    imported.boldForeground,
                    false,
                    {},
                    imported.cursor,
                    imported.cursorText))
        return false;
    clearError();
    return true;
}

QString TerminalPaletteModel::importKittyPaletteForPreset(const QVariantMap &palette, const QUrl &sourceUrl)
{
    if (!sourceUrl.isLocalFile() || !sourceUrl.host().isEmpty()) {
        setError(i18nc("@info", "Choose a local kitty configuration file."));
        return {};
    }
    ImportedScheme imported;
    const auto readColor = [&palette](const QString &key) {
        const QString value{palette.value(key).toString()};
        if (!QRegularExpression(QStringLiteral("^(#[0-9A-Fa-f]{6}|[A-Za-z]+)$")).match(value).hasMatch())
            return QColor{};
        const QColor color{value};
        return color.isValid() && color.alpha() == 255 ? color : QColor{};
    };
    static const QRegularExpression ansiKey{QStringLiteral("^color([0-9]{1,3})$")};
    for (auto it = palette.cbegin(); it != palette.cend(); ++it) {
        const auto match = ansiKey.match(it.key());
        if (!match.hasMatch()) {
            if (it.key() != QLatin1String("foreground") && it.key() != QLatin1String("background")
                && it.key() != QLatin1String("selection_foreground") && it.key() != QLatin1String("selection_background")
                && it.key() != QLatin1String("cursor") && it.key() != QLatin1String("cursor_text_color")) {
                setError(i18nc("@info", "The kitty palette contains an unsupported field."));
                return {};
            }
            continue;
        }
        bool ok = false;
        const int index = match.captured(1).toInt(&ok);
        const QColor color = readColor(it.key());
        if (!ok || index > 255 || !color.isValid()) {
            setError(i18nc("@info", "The kitty palette contains an invalid ANSI color."));
            return {};
        }
        imported.ansi[index] = color;
        imported.hasAnsi[index] = true;
    }
    imported.foreground = readColor(QStringLiteral("foreground"));
    imported.background = readColor(QStringLiteral("background"));
    imported.selectionForeground = readColor(QStringLiteral("selection_foreground"));
    imported.selectionBackground = readColor(QStringLiteral("selection_background"));
    imported.cursor = readColor(QStringLiteral("cursor"));
    imported.cursorText = readColor(QStringLiteral("cursor_text_color"));
    if (!imported.foreground.isValid() || !imported.background.isValid()
        || std::any_of(imported.hasAnsi.cbegin(), imported.hasAnsi.cbegin() + 8, [](bool present) { return !present; })) {
        setError(i18nc("@info", "The kitty palette must define opaque foreground, background, and all eight standard colors."));
        return {};
    }

    const auto defaults = terminalColors(QStringLiteral("system"), QGuiApplication::palette()).ansi;
    for (int index = 0; index < 256; ++index) {
        if (!imported.hasAnsi[index])
            imported.ansi[index] = index < 16 ? imported.ansi[index % 8] : QColor::fromRgb(defaults.at(index));
    }
    const auto appPalette = QGuiApplication::palette();
    const QColor selectionForeground = imported.selectionForeground.isValid()
        ? imported.selectionForeground
        : appPalette.color(QPalette::Active, QPalette::HighlightedText);
    const QColor selectionBackground = imported.selectionBackground.isValid()
        ? imported.selectionBackground
        : appPalette.color(QPalette::Active, QPalette::Highlight);
    const QFileInfo source{sourceUrl.toLocalFile()};
    const QString sourceName = source.completeBaseName().isEmpty() ? QStringLiteral("Kitty Profile") : source.completeBaseName();
    QString baseName{i18nc("@item color scheme", "kitty profile: %1", sourceName)};
    baseName = baseName.left(80).trimmed();
    QString name{baseName};
    for (int suffix = 2; std::ranges::any_of(entries(), [&name](const QVariant &entry) {
             return entry.toMap().value(QStringLiteral("name")).toString().compare(name, Qt::CaseInsensitive) == 0;
         }); ++suffix) {
        const QString postfix = QStringLiteral(" %1").arg(suffix);
        name = baseName.left(80 - postfix.size()).trimmed() + postfix;
    }
    QVariantList ansi;
    ansi.reserve(256);
    for (const QColor &color : imported.ansi)
        ansi.append(color);
    if (!saveScheme({}, name, imported.foreground, imported.background, selectionForeground, selectionBackground, ansi,
                    imported.boldForeground, false, {}, imported.cursor, imported.cursorText, false))
        return {};
    for (const auto &entry : entries()) {
        const auto values = entry.toMap();
        if (values.value(QStringLiteral("name")).toString() == name) {
            clearError();
            return values.value(QStringLiteral("id")).toString();
        }
    }
    setError(i18nc("@info", "The kitty color scheme was saved but could not be found."));
    return {};
}

QString TerminalPaletteModel::importWindowsTerminalScheme(const QVariantMap &scheme)
{
    const auto sourceName = scheme.value(QStringLiteral("name")).toString().trimmed();
    if (sourceName.isEmpty() || sourceName.size() > 200) {
        setError(i18nc("@info", "The Windows Terminal color scheme has no usable name."));
        return {};
    }
    const QColor foreground{scheme.value(QStringLiteral("foreground")).toString()};
    const QColor background{scheme.value(QStringLiteral("background")).toString()};
    const auto sourceAnsi = scheme.value(QStringLiteral("ansi")).toList();
    const auto defaults = terminalColors(QStringLiteral("system"), QGuiApplication::palette()).ansi;
    QVariantList ansi;
    if (sourceAnsi.size() != 16 && sourceAnsi.size() != 256) {
        setError(i18nc("@info", "The Windows Terminal color scheme is incomplete."));
        return {};
    }
    ansi.reserve(256);
    for (int index = 0; index < 256; ++index) {
        const QColor color = index < sourceAnsi.size() ? QColor{sourceAnsi.at(index).toString()} : QColor::fromRgb(defaults.at(index));
        if (!color.isValid() || color.alpha() != 255) {
            setError(i18nc("@info", "The Windows Terminal color scheme contains an invalid palette color."));
            return {};
        }
        ansi.append(color);
    }
    const auto selectionValue = scheme.value(QStringLiteral("selectionBackground"));
    const QColor selectionBackground = selectionValue.isValid() ? QColor{selectionValue.toString()} : background;
    const auto cursorValue = scheme.value(QStringLiteral("cursorColor"));
    const QColor cursor = cursorValue.isValid() ? QColor{cursorValue.toString()} : QColor{};
    if (!foreground.isValid() || !background.isValid() || foreground.alpha() != 255 || background.alpha() != 255
        || (selectionValue.isValid() && (!selectionBackground.isValid() || selectionBackground.alpha() != 255))
        || (cursorValue.isValid() && (!cursor.isValid() || cursor.alpha() != 255))) {
        setError(i18nc("@info", "The Windows Terminal color scheme is incomplete."));
        return {};
    }

    QString base = i18nc("@item color scheme", "Windows Terminal: %1", sourceName).left(80).trimmed();
    auto name = base;
    for (int suffix = 2; std::ranges::any_of(entries(), [&name](const QVariant &entry) {
             return entry.toMap().value(QStringLiteral("name")).toString().compare(name, Qt::CaseInsensitive) == 0;
         }); ++suffix) {
        const auto postfix = QStringLiteral(" %1").arg(suffix);
        name = base.left(80 - postfix.size()).trimmed() + postfix;
    }
    if (!saveScheme({}, name, foreground, background, foreground, selectionBackground, ansi, {}, true, {}, cursor, {}, false)) return {};
    for (const auto &entry : entries()) {
        const auto values = entry.toMap();
        if (values.value(QStringLiteral("name")).toString() == name) return values.value(QStringLiteral("id")).toString();
    }
    setError(i18nc("@info", "The Windows Terminal color scheme was saved but could not be found."));
    return {};
}

bool TerminalPaletteModel::exportScheme(const QString &id, const QUrl &url)
{
    const auto palette = loadTerminalPalette(id, QGuiApplication::palette());
    const QFileInfo destination(url.toLocalFile());
    if (!palette || !url.isLocalFile() || !url.host().isEmpty() || !destination.isAbsolute() || destination.exists() || destination.isSymLink()
        || QFileInfo(destination.absolutePath()).canonicalFilePath().isEmpty()) {
        setError(i18nc("@info", "Choose a new local color scheme file. Existing files are not overwritten."));
        return false;
    }

    QTemporaryFile output(QDir(destination.absolutePath()).filePath(QStringLiteral(".kwi-colorscheme-XXXXXX")));
    if (!output.open() || !output.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner)) {
        setError(i18nc("@info", "Could not prepare the color scheme export."));
        return false;
    }

    if (!palette->path.isEmpty()) {
        QFile source(palette->path);
        if (!source.open(QIODevice::ReadOnly) || source.size() > 256 * 1024) {
            setError(i18nc("@info", "The selected color scheme could not be read."));
            return false;
        }
        const auto bytes = source.readAll();
        if (bytes.size() != source.size() || output.write(bytes) != bytes.size() || !output.flush()) {
            setError(i18nc("@info", "Could not export the color scheme."));
            return false;
        }
    } else {
        const auto write = [&output](const QByteArray &bytes) {
            return output.write(bytes) == bytes.size();
        };
        const auto writeColor = [&write](const QByteArray &group, const QColor &color) {
            return !color.isValid() || (write("[" + group + "]\nColor=") && write(color.name(QColor::HexRgb).toLatin1()) && write("\n"));
        };
        const auto &colors = palette->colors;
        const auto description = palette->description.isEmpty() ? i18nc("@item color scheme", "System") : palette->description;
        if (!write("[General]\nDescription=") || !write(description.toUtf8()) || !write("\n")
            || !writeColor("Foreground", colors.foreground) || !writeColor("Background", colors.background)
            || !writeColor("SelectionForeground", colors.selectionForeground) || !writeColor("SelectionBackground", colors.selectionBackground)
            || !writeColor("ForegroundIntense", colors.boldForeground) || !writeColor("Cursor", colors.cursor) || !writeColor("CursorText", colors.cursorText)) {
            setError(i18nc("@info", "Could not export the color scheme."));
            return false;
        }
        for (int index = 0; index < qMin(colors.ansi.size(), 16); ++index) {
            const auto group = QByteArray("Color") + QByteArray::number(index % 8) + (index >= 8 ? QByteArray("Intense") : QByteArray{});
            if (!writeColor(group, QColor::fromRgb(colors.ansi[index]))) {
                setError(i18nc("@info", "Could not export the color scheme."));
                return false;
            }
        }
        if (colors.ansi.size() > 16) {
            if (!write("[ExtendedColors]\n")) {
                setError(i18nc("@info", "Could not export the color scheme."));
                return false;
            }
            for (int index = 16; index < qMin(colors.ansi.size(), 256); ++index) {
                const auto line = QByteArray("Color") + QByteArray::number(index) + '='
                    + QColor::fromRgb(colors.ansi[index]).name(QColor::HexRgb).toLatin1() + '\n';
                if (!write(line)) {
                    setError(i18nc("@info", "Could not export the color scheme."));
                    return false;
                }
            }
        }
        if (colors.faint) {
            if (!writeColor("ForegroundFaint", colors.faint->foreground) || !writeColor("BackgroundFaint", colors.faint->background)) {
                setError(i18nc("@info", "Could not export the color scheme."));
                return false;
            }
            for (int index = 0; index < int(colors.faint->ansi.size()); ++index) {
                if (!writeColor(QByteArray("Color") + QByteArray::number(index) + "Faint", colors.faint->ansi[index])) {
                    setError(i18nc("@info", "Could not export the color scheme."));
                    return false;
                }
            }
        }
        if (!output.flush()) {
            setError(i18nc("@info", "Could not export the color scheme."));
            return false;
        }
    }

    output.close();
    if (!output.rename(destination.absoluteFilePath())) {
        setError(i18nc("@info", "The export destination exists or cannot be written."));
        return false;
    }
    output.setAutoRemove(false);
    clearError();
    return true;
}

bool TerminalPaletteModel::removeScheme(const QString &id)
{
    const QString path{ownedTerminalPalettePath(id)};

    if (path.isEmpty() || !QFile::remove(path)) {
        setError(i18nc("@info", "Only color schemes imported or created in kwiNG can be removed."));

        return false;
    }

    if (m_settings->colorScheme() == id) {
        m_settings->setColorScheme(QStringLiteral("system"));
        m_settings->save();
    }

    refresh();
    clearError();

    return true;
}

QVariantMap TerminalPaletteModel::schemeData(const QString &id) const
{
    const auto palette = loadTerminalPalette(id, QGuiApplication::palette());

    if (!palette) {
        return {};
    }

    const auto entry = entries().value(indexOfScheme(id)).toMap();
    QVariantList ansi{};
    ansi.reserve(palette->colors.ansi.size());

    for (const auto color : palette->colors.ansi) {
        ansi.append(QColor::fromRgb(color));
    }

    QVariantMap faintColors;

    if (const auto &faint = palette->colors.faint) {
        const auto add = [&faintColors](const QString &group, const QColor &color) {
            if (color.isValid()) {
                faintColors.insert(group, color);
            }
        };
        add(QStringLiteral("Foreground"), faint->foreground);
        add(QStringLiteral("Background"), faint->background);

        for (int index{0}; index < 8; ++index) {
            add(QStringLiteral("Color%1").arg(index), faint->ansi[index]);
        }
    }

    return {{QStringLiteral("id"), id},
            {QStringLiteral("name"), entry.value(QStringLiteral("name")).toString()},
            {QStringLiteral("editable"), entry.value(QStringLiteral("editable"))},
            {QStringLiteral("foreground"), palette->colors.foreground},
            {QStringLiteral("boldForeground"), palette->colors.boldForeground},
            {QStringLiteral("selectionForeground"), palette->colors.selectionForeground},
            {QStringLiteral("background"), palette->colors.background},
            {QStringLiteral("selectionBackground"), palette->colors.selectionBackground},
            {QStringLiteral("cursor"), palette->colors.cursor},
            {QStringLiteral("cursorText"), palette->colors.cursorText},
            {QStringLiteral("ansi"), ansi},
            {QStringLiteral("faintColors"), faintColors}};
}

QVariantMap TerminalPaletteModel::portableSchemeData(const QString &id) const
{
    if (!id.startsWith(QLatin1String("user:")) && !id.startsWith(QLatin1String("imported:")))
        return {};
    const QVariantMap data = schemeData(id);
    if (data.isEmpty() || !data.value(QStringLiteral("editable")).toBool())
        return {};
    const auto hex = [](const QVariant &value) {
        const QColor color = value.value<QColor>();
        return color.isValid() && color.alpha() == 255 ? color.name(QColor::HexRgb) : QString{};
    };
    QVariantMap result{{QStringLiteral("name"), data.value(QStringLiteral("name"))},
                       {QStringLiteral("foreground"), hex(data.value(QStringLiteral("foreground")))},
                       {QStringLiteral("background"), hex(data.value(QStringLiteral("background")))},
                       {QStringLiteral("selectionForeground"), hex(data.value(QStringLiteral("selectionForeground")))},
                       {QStringLiteral("selectionBackground"), hex(data.value(QStringLiteral("selectionBackground")))}};
    for (const auto &[source, target] : {std::pair{QStringLiteral("boldForeground"), QStringLiteral("boldForeground")},
                                        std::pair{QStringLiteral("cursor"), QStringLiteral("cursor")},
                                        std::pair{QStringLiteral("cursorText"), QStringLiteral("cursorText")}}) {
        const QString color = hex(data.value(source));
        if (!color.isEmpty())
            result.insert(target, color);
    }
    const QVariantList sourceAnsi = data.value(QStringLiteral("ansi")).toList();
    if (result.value(QStringLiteral("foreground")).toString().isEmpty()
        || result.value(QStringLiteral("background")).toString().isEmpty() || sourceAnsi.size() != 256)
        return {};
    QVariantList ansi;
    ansi.reserve(256);
    for (const QVariant &value : sourceAnsi) {
        const QString color = hex(value);
        if (color.isEmpty())
            return {};
        ansi.append(color);
    }
    result.insert(QStringLiteral("ansi"), ansi);
    QVariantMap faintColors;
    const QVariantMap sourceFaint = data.value(QStringLiteral("faintColors")).toMap();
    for (auto it = sourceFaint.cbegin(); it != sourceFaint.cend(); ++it) {
        const QString color = hex(it.value());
        if (!color.isEmpty())
            faintColors.insert(it.key(), color);
    }
    if (!faintColors.isEmpty())
        result.insert(QStringLiteral("faintColors"), faintColors);
    return result;
}

bool TerminalPaletteModel::hasOwnedSchemeFile(const QString &id) const
{
    return !ownedTerminalPalettePath(id).isEmpty();
}

QString TerminalPaletteModel::importPortableSchemeForPreset(const QString &id, const QVariantMap &data, bool replaceExisting)
{
    if (writableCustomPalettePath(id).isEmpty()) {
        setError(i18nc("@info", "The portable color scheme has an invalid identity."));
        return {};
    }
    static const QSet<QString> allowedFields{QStringLiteral("name"),
                                             QStringLiteral("foreground"),
                                             QStringLiteral("background"),
                                             QStringLiteral("selectionForeground"),
                                             QStringLiteral("selectionBackground"),
                                             QStringLiteral("boldForeground"),
                                             QStringLiteral("cursor"),
                                             QStringLiteral("cursorText"),
                                             QStringLiteral("ansi"),
                                             QStringLiteral("faintColors")};
    for (auto it = data.cbegin(); it != data.cend(); ++it) {
        if (!allowedFields.contains(it.key())) {
            setError(i18nc("@info", "The portable color scheme contains an unsupported field."));
            return {};
        }
    }
    const auto readColor = [&data](const QString &key) {
        if (!data.contains(key))
            return QColor{};
        const QString value = data.value(key).toString();
        if (!QRegularExpression(QStringLiteral("^#[0-9A-Fa-f]{6}$")).match(value).hasMatch())
            return QColor{};
        const QColor color{value};
        return color.isValid() && color.alpha() == 255 ? color : QColor{};
    };
    const QString name = data.value(QStringLiteral("name")).toString().trimmed();
    const QColor foreground = readColor(QStringLiteral("foreground"));
    const QColor background = readColor(QStringLiteral("background"));
    const QColor selectionForeground = readColor(QStringLiteral("selectionForeground"));
    const QColor selectionBackground = readColor(QStringLiteral("selectionBackground"));
    const QColor boldForeground = readColor(QStringLiteral("boldForeground"));
    const QColor cursor = readColor(QStringLiteral("cursor"));
    const QColor cursorText = readColor(QStringLiteral("cursorText"));
    const QVariantList sourceAnsi = data.value(QStringLiteral("ansi")).toList();
    if (name.isEmpty() || name.size() > 80 || !foreground.isValid() || !background.isValid() || !selectionForeground.isValid()
        || !selectionBackground.isValid() || sourceAnsi.size() != 256 || (data.contains(QStringLiteral("boldForeground")) && !boldForeground.isValid())
        || (data.contains(QStringLiteral("cursor")) && !cursor.isValid()) || (data.contains(QStringLiteral("cursorText")) && !cursorText.isValid())) {
        setError(i18nc("@info", "The portable color scheme is incomplete or invalid."));
        return {};
    }
    QVariantList ansi;
    ansi.reserve(256);
    for (const QVariant &value : sourceAnsi) {
        const QString colorText = value.toString();
        if (!QRegularExpression(QStringLiteral("^#[0-9A-Fa-f]{6}$")).match(colorText).hasMatch()) {
            setError(i18nc("@info", "The portable color scheme has an invalid ANSI entry."));
            return {};
        }
        ansi.append(QColor{colorText});
    }
    QVariantMap faintColors;
    const QVariantMap sourceFaint = data.value(QStringLiteral("faintColors")).toMap();
    static const QSet<QString> faintFields{QStringLiteral("Foreground"), QStringLiteral("Background"),
                                           QStringLiteral("Color0"), QStringLiteral("Color1"), QStringLiteral("Color2"),
                                           QStringLiteral("Color3"), QStringLiteral("Color4"), QStringLiteral("Color5"),
                                           QStringLiteral("Color6"), QStringLiteral("Color7")};
    for (auto it = sourceFaint.cbegin(); it != sourceFaint.cend(); ++it) {
        const QString colorText = it.value().toString();
        if (!faintFields.contains(it.key()) || !QRegularExpression(QStringLiteral("^#[0-9A-Fa-f]{6}$")).match(colorText).hasMatch()) {
            setError(i18nc("@info", "The portable color scheme has invalid faint colors."));
            return {};
        }
        faintColors.insert(it.key(), QColor{colorText});
    }

    const QString existingPath = ownedTerminalPalettePath(id);
    if (!existingPath.isEmpty()) {
        const QVariantMap current = portableSchemeData(id);
        if (current == data)
            return id;
        if (replaceExisting) {
            if (current.isEmpty()) {
                setError(i18nc("@info", "The existing color scheme cannot be read safely and was left unchanged."));
                return {};
            }
            if (!saveScheme(id, name, foreground, background, selectionForeground, selectionBackground, ansi, boldForeground, false,
                            faintColors, cursor, cursorText, false))
                return {};
            clearError();
            return id;
        }
    }

    QString savedId = id;
    if (!existingPath.isEmpty())
        savedId.clear();
    QString uniqueName = name;
    for (int suffix = 2; std::ranges::any_of(entries(), [&uniqueName, &savedId](const QVariant &entry) {
             const auto values = entry.toMap();
             return values.value(QStringLiteral("id")).toString() != savedId
                 && values.value(QStringLiteral("name")).toString().compare(uniqueName, Qt::CaseInsensitive) == 0;
         }); ++suffix) {
        const QString postfix = QStringLiteral(" %1").arg(suffix);
        uniqueName = name.left(80 - postfix.size()).trimmed() + postfix;
    }
    const bool createCopy = savedId.isEmpty();
    if (!saveScheme(savedId, uniqueName, foreground, background, selectionForeground, selectionBackground, ansi, boldForeground, false,
                    faintColors, cursor, cursorText, false))
        return {};
    for (const QVariant &entry : entries()) {
        const QVariantMap values = entry.toMap();
        if ((createCopy || values.value(QStringLiteral("id")).toString() == savedId)
            && values.value(QStringLiteral("name")).toString() == uniqueName) {
            clearError();
            return values.value(QStringLiteral("id")).toString();
        }
    }
    setError(i18nc("@info", "The portable color scheme was saved but could not be found."));
    return {};
}

QString TerminalPaletteModel::editingName(const QString &id, bool createCopy) const
{
    const auto schemes = entries();
    const auto scheme = schemes.value(indexOfScheme(id)).toMap();

    if (scheme.isEmpty()) {
        return {};
    }

    const auto original = scheme.value(QStringLiteral("name")).toString();

    if (!createCopy && scheme.value(QStringLiteral("editable")).toBool()) {
        return original;
    }

    const QString base{createCopy ? i18nc("@item color scheme", "Copy of %1", original) : i18nc("@item color scheme", "%1 (Modified)", original)};
    const auto exists = [&schemes](const QString &name) {
        return std::ranges::any_of(schemes, [&name](const QVariant &entry) {
            return entry.toMap().value(QStringLiteral("name")).toString().compare(name, Qt::CaseInsensitive) == 0;
        });
    };

    QString name{base.left(80).trimmed()};

    for (int index{2}; exists(name); ++index) {
        const auto suffix = QStringLiteral(" %1").arg(index);
        name = base.left(80 - suffix.size()) + suffix;
    }

    return name;
}

bool TerminalPaletteModel::saveScheme(const QString &id,
                                      const QString &name,
                                      const QColor &foreground,
                                      const QColor &background,
                                      const QColor &selectionForeground,
                                      const QColor &selectionBackground,
                                      const QVariantList &ansi,
                                      const QColor &boldForeground,
                                      bool createCopy,
                                      const QVariantMap &faintColors,
                                      const QColor &cursor,
                                      const QColor &cursorText,
                                      bool selectAfterSave)
{
    const QString trimmedName{name.trimmed()};
    QString savedId{createCopy ? QString{} : id};

    if (!validateName(savedId, trimmedName)) {
        return false;
    }

    QList<QColor> colors{foreground, background, selectionForeground, selectionBackground};
    colors.reserve(colors.size() + ansi.size() + faintColors.size());

    for (const auto &value : ansi) {
        // Append converted colors directly without transform's lambda and output iterator.
        // cppcheck-suppress useStlAlgorithm
        colors.append(value.value<QColor>());
    }

    for (const auto &value : faintColors) {
        if (!value.isNull()) {
            colors.append(value.value<QColor>());
        }
    }

    if ((boldForeground.isValid() && boldForeground.alpha() != 255) || (ansi.size() != 16 && ansi.size() != 256)
        || (cursor.isValid() && cursor.alpha() != 255)
        || (cursorText.isValid() && cursorText.alpha() != 255) || std::any_of(colors.cbegin(), colors.cend(), [](const QColor &color) {
               return !color.isValid() || color.alpha() != 255;
           })) {
        setError(i18nc("@info", "Choose opaque text, background, and terminal colors."));

        return false;
    }

    QString destination{};

    if (savedId.isEmpty()) {
        const QString filename{QUuid::createUuid().toString(QUuid::WithoutBraces) + QStringLiteral(".colorscheme")};
        savedId = QStringLiteral("user:") + filename;
        destination = userDirectory() + QLatin1Char('/') + filename;
    } else {
        destination = ownedTerminalPalettePath(id);
        if (destination.isEmpty()) {
            const QString writablePath = writableCustomPalettePath(id);
            if (!writablePath.isEmpty() && !QFileInfo::exists(writablePath))
                destination = writablePath;
        }
    }

    if (destination.isEmpty()) {
        setError(i18nc("@info", "This color scheme cannot be overwritten. Create a new copy instead."));

        return false;
    }

    if (!QDir{}.mkpath(QFileInfo(destination).absolutePath())) {
        setError(i18nc("@info", "The color scheme directory could not be created."));

        return false;
    }

    KConfig config{destination, KConfig::SimpleConfig};
    const auto source = createCopy ? loadTerminalPalette(id, QGuiApplication::palette()) : std::nullopt;

    if (source && !source->path.isEmpty()) {
        const KConfig original{source->path, KConfig::SimpleConfig};
        const auto groups = original.groupList();

        for (const auto &groupName : groups) {
            if (groupName.endsWith(QLatin1String("Faint"))) {
                auto target = config.group(groupName);
                original.group(groupName).copyTo(&target);
            }
        }
    }

    KConfigGroup(&config, QStringLiteral("General")).writeEntry("Description", trimmedName);
    KConfigGroup(&config, QStringLiteral("Foreground")).writeEntry("Color", foreground);
    KConfigGroup(&config, QStringLiteral("Background")).writeEntry("Color", background);
    KConfigGroup(&config, QStringLiteral("SelectionForeground")).writeEntry("Color", selectionForeground);
    KConfigGroup(&config, QStringLiteral("SelectionBackground")).writeEntry("Color", selectionBackground);

    const auto writeOptionalColor = [&config](const QString &groupName, const QColor &color) {
        auto group = config.group(groupName);

        if (color.isValid()) {
            group.writeEntry("Color", color);
        } else {
            group.deleteEntry("Color");
        }
    };
    writeOptionalColor(QStringLiteral("ForegroundIntense"), boldForeground);
    writeOptionalColor(QStringLiteral("Cursor"), cursor);
    writeOptionalColor(QStringLiteral("CursorText"), cursorText);

    for (const auto &[groupName, value] : faintColors.asKeyValueRange()) {
        writeOptionalColor(groupName + QStringLiteral("Faint"), value.value<QColor>());
    }

    const auto defaults = terminalColors(QStringLiteral("system"), QGuiApplication::palette()).ansi;
    QVector<QColor> completeAnsi;
    completeAnsi.reserve(256);
    for (const auto color : defaults)
        completeAnsi.append(QColor::fromRgb(color));
    for (int index = 0; index < ansi.size(); ++index)
        completeAnsi[index] = ansi.at(index).value<QColor>();

    for (int index{0}; index < 16; ++index) {
        KConfigGroup(&config, QStringLiteral("Color%1%2").arg(index % 8).arg(index >= 8 ? QStringLiteral("Intense") : QString{}))
            .writeEntry("Color", completeAnsi[index]);
    }
    auto extendedColors = config.group(QStringLiteral("ExtendedColors"));
    for (int index = 16; index < 256; ++index)
        extendedColors.writeEntry(QStringLiteral("Color%1").arg(index), completeAnsi[index]);

    if (!syncConfig(config)) {
        setError(i18nc("@info", "The color scheme could not be saved."));

        return false;
    }

    refresh();
    if (selectAfterSave) {
        m_settings->setColorScheme(savedId);
        m_settings->save();
    }
    clearError();

    return true;
}

bool TerminalPaletteModel::validateName(const QString &id, const QString &name)
{
    if (name.isEmpty() || name.size() > 80 || std::any_of(name.begin(), name.end(), [](QChar character) {
            return character.category() == QChar::Other_Control;
        })) {
        setError(i18nc("@info", "Enter a color scheme name of 1 to 80 characters without control characters."));

        return false;
    }

    const auto schemes = entries();

    if (std::ranges::any_of(schemes, [&id, &name](const QVariant &entry) {
            const auto values = entry.toMap();

            return values.value(QStringLiteral("editable")).toBool() && values.value(QStringLiteral("id")).toString() != id
                && values.value(QStringLiteral("name")).toString().compare(name, Qt::CaseInsensitive) == 0;
        })) {
        setError(i18nc("@info", "A color scheme with this name already exists. Choose another name."));

        return false;
    }

    return true;
}

void TerminalPaletteModel::clearError()
{
    setError({});
}

void TerminalPaletteModel::setError(const QString &error)
{
    if (m_error == error) {
        return;
    }

    m_error = error;

    Q_EMIT errorChanged();
}

}
