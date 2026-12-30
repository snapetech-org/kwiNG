// SPDX-FileCopyrightText: 2026 Eike Hein <hein@kde.org>
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

#include "TerminalPresets.h"
#include "ConfigSync_p.h"
#include "OpenSshConfigImport_p.h"
#include "TerminalPaletteModel.h"
#include "TerminalSettings.h"
#include "WorkflowStore.h"

#include <KConfig>
#include <KConfigGroup>
#include <KDirWatch>
#include <KLocalizedString>
#include <KSharedConfig>
#include <QColor>
#include <QDir>
#include <QCryptographicHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QKeySequence>
#include <QSaveFile>
#include <QLockFile>
#include <QTemporaryFile>
#include <QFile>
#include <QFileInfo>
#include <QFont>
#include <QMap>
#include <QProcess>
#include <QRegularExpression>
#include <QSet>
#include <QStandardPaths>
#include <QStringView>
#include <QUuid>
#include <yaml-cpp/yaml.h>

#include <QVariantMap>
#include <algorithm>
#include <cctype>
#include <cmath>
#include <functional>
#include <iterator>
#include <limits>
#include <utility>

namespace Kwi
{
namespace
{
QString userDirectory()
{
    return QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + QStringLiteral("/kwi/presets");
}

bool validName(const QString &name)
{
    return !name.isEmpty() && name.size() <= 80 && name == name.trimmed() && std::none_of(name.begin(), name.end(), [](QChar character) {
        return character.category() == QChar::Other_Control || character.isNull() || character.isNonCharacter();
    });
}

QStringList menuFolderPrefixes(const QString &path)
{
    const auto segments = path.split(QLatin1Char('/'), Qt::SkipEmptyParts);
    QStringList result;
    QString current;
    for (const auto &segment : segments) {
        if (!current.isEmpty())
            current += QLatin1Char('/');
        current += segment;
        if (!result.contains(current))
            result.append(current);
    }
    return result;
}

bool validMenuFolderPath(const QString &path)
{
    if (path.isEmpty() || path.size() > 64 || path.contains(QLatin1Char('\\')))
        return false;
    const auto segments = path.split(QLatin1Char('/'), Qt::KeepEmptyParts);
    return std::all_of(segments.cbegin(), segments.cend(), [](const QString &segment) { return validName(segment); });
}

void appendUnique(QStringList &destination, const QStringList &paths)
{
    for (const auto &path : paths) {
        if (!destination.contains(path))
            destination.append(path);
    }
}

bool validPaletteReference(const QString &colorScheme)
{
    if (colorScheme.size() > 512 || colorScheme != colorScheme.trimmed()
        || std::any_of(colorScheme.cbegin(), colorScheme.cend(), [](QChar character) {
               return character.category() == QChar::Other_Control || character.isNull() || character.isNonCharacter();
           })) {
        return false;
    }
    if (colorScheme.isEmpty() || colorScheme == QLatin1String("system") || colorScheme == QLatin1String("dark")
        || colorScheme == QLatin1String("light")) return true;
    const qsizetype separator{colorScheme.indexOf(QLatin1Char(':'))};
    if (separator < 0 || colorScheme.indexOf(QLatin1Char(':'), separator + 1) >= 0) return false;
    const auto prefix = colorScheme.first(separator);
    const auto fileName = colorScheme.sliced(separator + 1);
    return (prefix == QLatin1String("konsole") || prefix == QLatin1String("imported") || prefix == QLatin1String("user"))
        && !fileName.isEmpty() && !fileName.contains(QLatin1Char('/')) && !fileName.contains(QLatin1Char('\\'))
        && fileName.endsWith(QLatin1String(".colorscheme"));
}

bool validOpenTypeMap(const QVariantMap &values, bool integerValues)
{
    if (values.size() > 128)
        return false;
    for (auto it = values.cbegin(); it != values.cend(); ++it) {
        if (it.key().size() != 4 || std::any_of(it.key().cbegin(), it.key().cend(), [](QChar ch) {
                const ushort code = ch.unicode();
                return code < 0x20 || code > 0x7e;
            }))
            return false;
        bool ok{false};
        const double number = it.value().toDouble(&ok);
        if (!ok || !std::isfinite(number) || std::abs(number) > 1000000
            || (integerValues && (number < 0 || number > 4294967295.0 || std::floor(number) != number)))
            return false;
    }
    return true;
}

std::optional<QString> normalizedPadding(const QString &source)
{
    if (source.trimmed().isEmpty())
        return QString{};
    const auto parts = source.split(QLatin1Char(','), Qt::KeepEmptyParts);
    if (parts.size() != 1 && parts.size() != 2 && parts.size() != 4)
        return {};
    QList<int> values;
    for (const auto &part : parts) {
        bool ok{false};
        const int value = part.trimmed().toInt(&ok);
        if (!ok || value < 0 || value > 64)
            return {};
        values.append(value);
    }
    if (values.size() == 1)
        values = {values.first(), values.first(), values.first(), values.first()};
    else if (values.size() == 2)
        values = {values.first(), values.last(), values.first(), values.last()};
    return QStringLiteral("%1, %2, %3, %4").arg(values.at(0)).arg(values.at(1)).arg(values.at(2)).arg(values.at(3));
}

bool validBackgroundImage(const TerminalBackgroundImage &image)
{
    static const QStringList alignments{QStringLiteral("center"), QStringLiteral("left"), QStringLiteral("top"), QStringLiteral("right"),
                                        QStringLiteral("bottom"), QStringLiteral("topLeft"), QStringLiteral("topRight"),
                                        QStringLiteral("bottomLeft"), QStringLiteral("bottomRight")};
    static const QStringList stretchModes{QStringLiteral("none"), QStringLiteral("fill"), QStringLiteral("uniform"), QStringLiteral("uniformToFill")};
    const QString &source{image.source};
    const QUrl sourceUrl{source};
    const bool localPath{sourceUrl.isLocalFile() || QDir::isAbsolutePath(source) || source.startsWith(QStringLiteral("\\\\"))
                         || (source.size() > 2 && source.at(1) == QLatin1Char(':')
                             && (source.at(2) == QLatin1Char('/') || source.at(2) == QLatin1Char('\\')))};
    const bool safeSource{source.isEmpty() || source == QLatin1String("desktopWallpaper") || localPath};
    const bool safeCharacters{std::none_of(source.cbegin(), source.cend(), [](QChar character) {
        return character.category() == QChar::Other_Control || character.isNull() || character.isNonCharacter();
    })};
    return source.size() <= 4096 && safeCharacters && safeSource && std::isfinite(image.opacity) && image.opacity >= 0 && image.opacity <= 1
        && alignments.contains(image.alignment) && stretchModes.contains(image.stretchMode);
}

bool validWindowsTerminalCursorShape(const QString &shape)
{
    return shape.isEmpty() || shape == QLatin1String("bar") || shape == QLatin1String("vintage")
        || shape == QLatin1String("underscore") || shape == QLatin1String("filledBox") || shape == QLatin1String("emptyBox")
        || shape == QLatin1String("doubleUnderscore");
}

bool validWindowsTerminalTabColor(const QString &color)
{
    if (color.isEmpty())
        return true;
    if ((color.size() != 4 && color.size() != 7) || color.front() != QLatin1Char('#'))
        return false;
    return std::all_of(color.cbegin() + 1, color.cend(), [](QChar character) {
        return character.isDigit() || (character.toLower() >= QLatin1Char('a') && character.toLower() <= QLatin1Char('f'));
    });
}

bool validWindowsTerminalTabTitle(const QString &title)
{
    return title.size() <= 128 && std::none_of(title.cbegin(), title.cend(), [](QChar character) {
        return character.category() == QChar::Other_Control || character.isNull() || character.isNonCharacter();
    });
}

bool validWindowsTerminalIcon(const QString &icon)
{
    if (icon.size() > 4096 || std::any_of(icon.cbegin(), icon.cend(), [](QChar character) {
            return character.category() == QChar::Other_Control || character.isNull() || character.isNonCharacter();
        })) {
        return false;
    }
    const bool windowsAbsolute{icon.size() > 2 && icon.at(1) == QLatin1Char(':')
                               && (icon.at(2) == QLatin1Char('\\') || icon.at(2) == QLatin1Char('/'))};
    const QString scheme{QUrl(icon).scheme().toLower()};
    return windowsAbsolute || scheme.isEmpty() || scheme == QLatin1String("file") || scheme == QLatin1String("ms-appdata");
}

bool windowsTerminalIconUsesImage(const QString &icon)
{
    if (icon.isEmpty())
        return false;
    const QUrl url{icon};
    const bool windowsAbsolute{icon.size() > 2 && icon.at(1) == QLatin1Char(':')
                               && (icon.at(2) == QLatin1Char('\\') || icon.at(2) == QLatin1Char('/'))};
    const QString suffix{QFileInfo(icon).suffix().toLower()};
    return url.isLocalFile() || url.scheme() == QLatin1String("ms-appdata") || windowsAbsolute || QDir::isAbsolutePath(icon)
        || icon.contains(QLatin1Char('/')) || icon.contains(QLatin1Char('\\'))
        || QStringList{QStringLiteral("png"), QStringLiteral("gif"), QStringLiteral("ico"), QStringLiteral("jpg"), QStringLiteral("jpeg"), QStringLiteral("svg")}.contains(suffix);
}

std::optional<QString> resolveWindowsTerminalAppDataImage(const QString &source, const QString &settingsPath)
{
    const QUrl url{source};
    if (url.scheme() != QLatin1String("ms-appdata") || !url.host().isEmpty() || !url.query().isEmpty() || !url.fragment().isEmpty()
        || settingsPath.isEmpty()) {
        return {};
    }

    const auto parts = url.path(QUrl::FullyDecoded).split(QLatin1Char('/'), Qt::SkipEmptyParts);
    if (parts.size() < 2 || (parts.first() != QLatin1String("Local") && parts.first() != QLatin1String("Roaming"))) {
        return {};
    }

    const QFileInfo settingsInfo{settingsPath};
    QDir base{settingsInfo.absolutePath()};
    if (parts.first() == QLatin1String("Roaming")) {
        if (base.dirName() == QLatin1String("LocalState")) {
            base.cdUp();
        }
        if (!base.cd(QStringLiteral("RoamingState"))) {
            return {};
        }
    }

    const QString relativePath = parts.sliced(1).join(QLatin1Char('/'));
    const QString resolvedPath = QDir::cleanPath(base.filePath(relativePath));
    const QString checkedRelativePath = QDir::cleanPath(base.relativeFilePath(resolvedPath));
    if (checkedRelativePath == QLatin1String("..") || checkedRelativePath.startsWith(QStringLiteral("../"))
        || QDir::isAbsolutePath(checkedRelativePath)) {
        return {};
    }

    const QFileInfo imageInfo{resolvedPath};
    if (!imageInfo.isFile()) {
        return {};
    }
    return imageInfo.absoluteFilePath();
}

bool validAppearance(const QString &colorScheme,
                     const QString &fontFamily,
                     qreal fontPointSize,
                     qreal backgroundOpacity = -1,
                     const QString &lightColorScheme = {},
                     const QString &darkColorScheme = {},
                     const QString &unfocusedColorScheme = {},
                     const QString &unfocusedLightColorScheme = {},
                     const QString &unfocusedDarkColorScheme = {},
                     int fontWeight = 0,
                     const QVariantMap &fontFeatures = {},
                     const QVariantMap &fontAxes = {},
                     qreal unfocusedBackgroundOpacity = -1,
                     const QString &padding = {},
                     const QString &scrollbarState = {},
                     const TerminalBackgroundImage &backgroundImage = {},
                     bool unfocusedBackgroundImageOverride = false,
                     const TerminalBackgroundImage &unfocusedBackgroundImage = {},
                     const QString &intenseTextStyle = {},
                     const QString &cursorShape = {},
                     int cursorHeight = 0,
                     const QString &unfocusedCursorShape = {},
                     int unfocusedCursorHeight = 0,
                     int useAcrylic = -1,
                     int unfocusedUseAcrylic = -1,
                     int retroTerminalEffect = -1,
                     int unfocusedRetroTerminalEffect = -1)
{
    const auto hasUnsafeCharacter = [](const QString &value) {
        return std::any_of(value.cbegin(), value.cend(), [](QChar character) {
            return character.category() == QChar::Other_Control || character.isNull() || character.isNonCharacter();
        });
    };
    if (fontFamily.size() > 256 || fontFamily != fontFamily.trimmed() || hasUnsafeCharacter(colorScheme) || hasUnsafeCharacter(fontFamily)
        || !std::isfinite(fontPointSize) || (fontPointSize != 0 && (fontPointSize < 6 || fontPointSize > 48)) || !std::isfinite(backgroundOpacity)
        || (backgroundOpacity != -1 && (backgroundOpacity < 0 || backgroundOpacity > 1)) || !std::isfinite(unfocusedBackgroundOpacity)
        || (unfocusedBackgroundOpacity != -1 && (unfocusedBackgroundOpacity < 0 || unfocusedBackgroundOpacity > 1))
        || (fontWeight != 0 && (fontWeight < 1 || fontWeight > 1000)) || !validOpenTypeMap(fontFeatures, true) || !validOpenTypeMap(fontAxes, false)
        || !validPaletteReference(colorScheme)
        || !normalizedPadding(padding) || (scrollbarState != QLatin1String("") && scrollbarState != QLatin1String("visible")
            && scrollbarState != QLatin1String("hidden") && scrollbarState != QLatin1String("always"))
        || !validBackgroundImage(backgroundImage)
        || ((unfocusedBackgroundImageOverride || unfocusedBackgroundImage != TerminalBackgroundImage{})
            && !validBackgroundImage(unfocusedBackgroundImage))
        || (!intenseTextStyle.isEmpty() && intenseTextStyle != QLatin1String("none") && intenseTextStyle != QLatin1String("bold")
            && intenseTextStyle != QLatin1String("bright") && intenseTextStyle != QLatin1String("all"))
        || !validWindowsTerminalCursorShape(cursorShape) || cursorHeight < 0 || cursorHeight > 100
        || !validWindowsTerminalCursorShape(unfocusedCursorShape) || unfocusedCursorHeight < 0 || unfocusedCursorHeight > 100
        || useAcrylic < -1 || useAcrylic > 1 || unfocusedUseAcrylic < -1 || unfocusedUseAcrylic > 1
        || retroTerminalEffect < -1 || retroTerminalEffect > 1 || unfocusedRetroTerminalEffect < -1 || unfocusedRetroTerminalEffect > 1
        || !validPaletteReference(lightColorScheme) || !validPaletteReference(darkColorScheme) || !validPaletteReference(unfocusedColorScheme)
        || !validPaletteReference(unfocusedLightColorScheme) || !validPaletteReference(unfocusedDarkColorScheme)) {
        return false;
    }
    return true;
}

std::optional<TerminalPreset> readPreset(const QString &path)
{
    const QFileInfo info{path};

    // Command, environment and directory each allow 64 Ki UTF-16 code units.
    // UTF-8 and KConfig escaping need at most four bytes per unit. 1 MiB also
    // leaves room for list separators, the name and configuration keys.
    if (!info.isFile() || info.size() > 1024 * 1024) {
        return {};
    }

    const KConfig config{path, KConfig::SimpleConfig};
    const KConfigGroup general{&config, QStringLiteral("General")};

    const int version{general.readEntry("Version", 0)};
    if (general.readEntry("Format", QString{}) != QLatin1String("KwiLaunchPreset") || (version < 1 || version > 17)) {
        return {};
    }

    TerminalPreset preset{};
    preset.name = general.readEntry("Name", QString{});

    if (!validName(preset.name) || preset.name == TerminalPresets::builtinPresetName()) {
        return {};
    }

    preset.path = info.absoluteFilePath();
    preset.id = QUrl::fromLocalFile(preset.path).toString();
    preset.editable = info.absolutePath() == userDirectory();
    const KConfigGroup launch{&config, QStringLiteral("Launch")};
    preset.launch.command = launch.readEntry("Command", QStringList{});
    preset.launch.directory = launch.readEntry("Directory", QString{});
    preset.launch.environment = launch.readEntry("Environment", QStringList{});
    preset.launch.container = launch.readEntry("Container", QString{});
    preset.launch.inheritContainerContext = launch.readEntry("InheritContainerContext", false);
    if (version >= 2) {
        const KConfigGroup appearance{&config, QStringLiteral("Appearance")};
        preset.colorScheme = appearance.readEntry("ColorScheme", QString{});
        preset.fontFamily = appearance.readEntry("FontFamily", QString{});
        preset.fontPointSize = appearance.readEntry("FontPointSize", 0.0);
        if (version >= 3)
            preset.backgroundOpacity = appearance.readEntry("BackgroundOpacity", -1.0);
        if (version >= 4) {
            preset.lightColorScheme = appearance.readEntry("LightColorScheme", QString{});
            preset.darkColorScheme = appearance.readEntry("DarkColorScheme", QString{});
        }
        if (version >= 5) {
            preset.unfocusedColorScheme = appearance.readEntry("UnfocusedColorScheme", QString{});
            preset.unfocusedLightColorScheme = appearance.readEntry("UnfocusedLightColorScheme", QString{});
            preset.unfocusedDarkColorScheme = appearance.readEntry("UnfocusedDarkColorScheme", QString{});
        }
        if (version >= 6) {
            preset.fontWeight = appearance.readEntry("FontWeight", 0);
            const auto featureBytes = appearance.readEntry("FontFeatures", QByteArray{});
            const auto axisBytes = appearance.readEntry("FontAxes", QByteArray{});
            const auto featureDocument = QJsonDocument::fromJson(featureBytes);
            const auto axisDocument = QJsonDocument::fromJson(axisBytes);
            if ((!featureBytes.isEmpty() && !featureDocument.isObject()) || (!axisBytes.isEmpty() && !axisDocument.isObject()))
                return {};
            preset.fontFeatures = featureDocument.object().toVariantMap();
            preset.fontAxes = axisDocument.object().toVariantMap();
            preset.unfocusedBackgroundOpacity = appearance.readEntry("UnfocusedBackgroundOpacity", -1.0);
        }
        if (version >= 7) {
            preset.padding = appearance.readEntry("Padding", QString{});
            preset.scrollbarState = appearance.readEntry("ScrollbarState", QString{});
        }
        if (version >= 8) {
            preset.backgroundImage.source = appearance.readEntry("BackgroundImageSource", QString{});
            preset.backgroundImage.opacity = appearance.readEntry("BackgroundImageOpacity", 1.0);
            preset.backgroundImage.alignment = appearance.readEntry("BackgroundImageAlignment", QStringLiteral("center"));
            preset.backgroundImage.stretchMode = appearance.readEntry("BackgroundImageStretchMode", QStringLiteral("uniformToFill"));
        }
        if (version >= 9) {
            preset.unfocusedBackgroundImageOverride = appearance.readEntry("UnfocusedBackgroundImageOverride", false);
            preset.unfocusedBackgroundImage.source = appearance.readEntry("UnfocusedBackgroundImageSource", QString{});
            preset.unfocusedBackgroundImage.opacity = appearance.readEntry("UnfocusedBackgroundImageOpacity", 1.0);
            preset.unfocusedBackgroundImage.alignment = appearance.readEntry("UnfocusedBackgroundImageAlignment", QStringLiteral("center"));
            preset.unfocusedBackgroundImage.stretchMode = appearance.readEntry("UnfocusedBackgroundImageStretchMode", QStringLiteral("uniformToFill"));
        }
        if (version >= 10)
            preset.intenseTextStyle = appearance.readEntry("IntenseTextStyle", QString{});
        if (version >= 11) {
            preset.cursorShape = appearance.readEntry("CursorShape", QString{});
            preset.cursorHeight = appearance.readEntry("CursorHeight", 0);
            preset.unfocusedCursorShape = appearance.readEntry("UnfocusedCursorShape", QString{});
            preset.unfocusedCursorHeight = appearance.readEntry("UnfocusedCursorHeight", 0);
        }
        if (version >= 12)
            preset.tabColor = appearance.readEntry("TabColor", QString{});
        if (version >= 13) {
            preset.tabTitle = appearance.readEntry("TabTitle", QString{});
            preset.suppressApplicationTitle = appearance.readEntry("SuppressApplicationTitle", false);
        }
        if (version >= 14)
            preset.hidden = appearance.readEntry("Hidden", false);
        if (version >= 15)
            preset.icon = appearance.readEntry("Icon", QString{});
        if (version >= 16) {
            preset.useAcrylic = appearance.readEntry("UseAcrylic", -1);
            preset.unfocusedUseAcrylic = appearance.readEntry("UnfocusedUseAcrylic", -1);
        }
        if (version >= 17) {
            preset.retroTerminalEffect = appearance.readEntry("RetroTerminalEffect", -1);
            preset.unfocusedRetroTerminalEffect = appearance.readEntry("UnfocusedRetroTerminalEffect", -1);
        }
        if (!validWindowsTerminalTabColor(preset.tabColor) || !validWindowsTerminalTabTitle(preset.tabTitle))
            return {};
        if (!validWindowsTerminalIcon(preset.icon))
            return {};
        const auto normalized = normalizedPadding(preset.padding);
        if (!normalized)
            return {};
        preset.padding = *normalized;
        if (!validAppearance(preset.colorScheme,
                             preset.fontFamily,
                             preset.fontPointSize,
                             preset.backgroundOpacity,
                             preset.lightColorScheme,
                             preset.darkColorScheme,
                             preset.unfocusedColorScheme,
                             preset.unfocusedLightColorScheme,
                             preset.unfocusedDarkColorScheme,
                             preset.fontWeight,
                             preset.fontFeatures,
                             preset.fontAxes,
                             preset.unfocusedBackgroundOpacity,
                             preset.padding,
                             preset.scrollbarState,
                             preset.backgroundImage,
                             preset.unfocusedBackgroundImageOverride,
                             preset.unfocusedBackgroundImage,
                             preset.intenseTextStyle,
                             preset.cursorShape,
                             preset.cursorHeight,
                             preset.unfocusedCursorShape,
                             preset.unfocusedCursorHeight,
                             preset.useAcrylic,
                             preset.unfocusedUseAcrylic,
                             preset.retroTerminalEffect,
                             preset.unfocusedRetroTerminalEffect))
            return {};
    }
    const QString mode{launch.readEntry("DirectoryMode", QStringLiteral("Current"))};

    if (mode == QLatin1String("Current")) {
        preset.launch.directoryMode = LaunchSettings::DirectoryMode::Current;
    } else if (mode == QLatin1String("Home")) {
        preset.launch.directoryMode = LaunchSettings::DirectoryMode::Home;
    } else if (mode == QLatin1String("Custom")) {
        preset.launch.directoryMode = LaunchSettings::DirectoryMode::Custom;
    } else {
        return {};
    }

    return validateLaunchSettings(preset.launch) ? std::optional<TerminalPreset>(preset) : std::nullopt;
}

bool writePreset(const QString &path,
                 const QString &name,
                 const LaunchSettings &launch,
                 const QString &colorScheme,
                 const QString &fontFamily,
                 qreal fontPointSize,
                 qreal backgroundOpacity,
                 const QString &lightColorScheme = {},
                 const QString &darkColorScheme = {},
                 const QString &unfocusedColorScheme = {},
                 const QString &unfocusedLightColorScheme = {},
                 const QString &unfocusedDarkColorScheme = {},
                 int fontWeight = 0,
                 const QVariantMap &fontFeatures = {},
                 const QVariantMap &fontAxes = {},
                 qreal unfocusedBackgroundOpacity = -1,
                 const QString &padding = {},
                 const QString &scrollbarState = {},
                 const TerminalBackgroundImage &backgroundImage = {},
                 bool unfocusedBackgroundImageOverride = false,
                 const TerminalBackgroundImage &unfocusedBackgroundImage = {},
                 const QString &intenseTextStyle = {},
                 const QString &cursorShape = {},
                 int cursorHeight = 0,
                 const QString &unfocusedCursorShape = {},
                 int unfocusedCursorHeight = 0,
                 const QString &tabColor = {},
                 const QString &tabTitle = {},
                 bool suppressApplicationTitle = false,
                 bool hidden = false,
                 const QString &icon = {},
                 int useAcrylic = -1,
                 int unfocusedUseAcrylic = -1,
                 int retroTerminalEffect = -1,
                 int unfocusedRetroTerminalEffect = -1)
{
    if (QFileInfo(path).isSymLink() || (QFileInfo::exists(path) && !QFileInfo(path).isFile())
        || !validAppearance(colorScheme,
                            fontFamily,
                            fontPointSize,
                            backgroundOpacity,
                            lightColorScheme,
                            darkColorScheme,
                            unfocusedColorScheme,
                            unfocusedLightColorScheme,
                            unfocusedDarkColorScheme,
                            fontWeight,
                            fontFeatures,
                            fontAxes,
                            unfocusedBackgroundOpacity,
                            padding,
                            scrollbarState,
                            backgroundImage,
                            unfocusedBackgroundImageOverride,
                            unfocusedBackgroundImage,
                            intenseTextStyle,
                            cursorShape,
                            cursorHeight,
                            unfocusedCursorShape,
                            unfocusedCursorHeight,
                            useAcrylic,
                            unfocusedUseAcrylic,
                            retroTerminalEffect,
                            unfocusedRetroTerminalEffect)
        || !validWindowsTerminalTabColor(tabColor) || !validWindowsTerminalTabTitle(tabTitle) || !validWindowsTerminalIcon(icon))
        return false;
    QTemporaryFile scratch;
    if (!scratch.open() || !scratch.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner))
        return false;
    const auto scratchPath = scratch.fileName();
    scratch.close();
    KConfig config{scratchPath, KConfig::SimpleConfig};
    KConfigGroup general{&config, QStringLiteral("General")};
    general.writeEntry("Format", QStringLiteral("KwiLaunchPreset"));
    general.writeEntry("Version", 17);
    general.writeEntry("Name", name);
    KConfigGroup values{&config, QStringLiteral("Launch")};
    values.writeEntry("Command", launch.command);
    const QString mode{launch.directoryMode == LaunchSettings::DirectoryMode::Custom     ? QStringLiteral("Custom")
                           : launch.directoryMode == LaunchSettings::DirectoryMode::Home ? QStringLiteral("Home")
                                                                                         : QStringLiteral("Current")};
    values.writeEntry("DirectoryMode", mode);
    values.writeEntry("Directory", launch.directoryMode == LaunchSettings::DirectoryMode::Custom ? launch.directory : QString{});
    values.writeEntry("Environment", launch.environment);
    values.writeEntry("Container", launch.container);
    values.writeEntry("InheritContainerContext", launch.inheritContainerContext);
    KConfigGroup appearance{&config, QStringLiteral("Appearance")};
    appearance.writeEntry("ColorScheme", colorScheme);
    appearance.writeEntry("FontFamily", fontFamily);
    appearance.writeEntry("FontPointSize", fontPointSize);
    appearance.writeEntry("BackgroundOpacity", backgroundOpacity);
    appearance.writeEntry("LightColorScheme", lightColorScheme);
    appearance.writeEntry("DarkColorScheme", darkColorScheme);
    appearance.writeEntry("UnfocusedColorScheme", unfocusedColorScheme);
    appearance.writeEntry("UnfocusedLightColorScheme", unfocusedLightColorScheme);
    appearance.writeEntry("UnfocusedDarkColorScheme", unfocusedDarkColorScheme);
    appearance.writeEntry("FontWeight", fontWeight);
    appearance.writeEntry("FontFeatures", QJsonDocument(QJsonObject::fromVariantMap(fontFeatures)).toJson(QJsonDocument::Compact));
    appearance.writeEntry("FontAxes", QJsonDocument(QJsonObject::fromVariantMap(fontAxes)).toJson(QJsonDocument::Compact));
    appearance.writeEntry("UnfocusedBackgroundOpacity", unfocusedBackgroundOpacity);
    appearance.writeEntry("Padding", *normalizedPadding(padding));
    appearance.writeEntry("ScrollbarState", scrollbarState);
    appearance.writeEntry("BackgroundImageSource", backgroundImage.source);
    appearance.writeEntry("BackgroundImageOpacity", backgroundImage.opacity);
    appearance.writeEntry("BackgroundImageAlignment", backgroundImage.alignment);
    appearance.writeEntry("BackgroundImageStretchMode", backgroundImage.stretchMode);
    appearance.writeEntry("UnfocusedBackgroundImageOverride", unfocusedBackgroundImageOverride);
    appearance.writeEntry("UnfocusedBackgroundImageSource", unfocusedBackgroundImage.source);
    appearance.writeEntry("UnfocusedBackgroundImageOpacity", unfocusedBackgroundImage.opacity);
    appearance.writeEntry("UnfocusedBackgroundImageAlignment", unfocusedBackgroundImage.alignment);
    appearance.writeEntry("UnfocusedBackgroundImageStretchMode", unfocusedBackgroundImage.stretchMode);
    appearance.writeEntry("IntenseTextStyle", intenseTextStyle);
    appearance.writeEntry("CursorShape", cursorShape);
    appearance.writeEntry("CursorHeight", cursorHeight);
    appearance.writeEntry("UnfocusedCursorShape", unfocusedCursorShape);
    appearance.writeEntry("UnfocusedCursorHeight", unfocusedCursorHeight);
    appearance.writeEntry("TabColor", tabColor);
    appearance.writeEntry("TabTitle", tabTitle);
    appearance.writeEntry("SuppressApplicationTitle", suppressApplicationTitle);
    appearance.writeEntry("Hidden", hidden);
    appearance.writeEntry("Icon", icon);
    appearance.writeEntry("UseAcrylic", useAcrylic);
    appearance.writeEntry("UnfocusedUseAcrylic", unfocusedUseAcrylic);
    appearance.writeEntry("RetroTerminalEffect", retroTerminalEffect);
    appearance.writeEntry("UnfocusedRetroTerminalEffect", unfocusedRetroTerminalEffect);

    if (!syncConfig(config))
        return false;
    QFile source(scratchPath);
    if (!source.open(QIODevice::ReadOnly))
        return false;
    const auto bytes = source.read(1024 * 1024 + 1);
    if (bytes.isEmpty() || bytes.size() > 1024 * 1024 || source.error() != QFileDevice::NoError) return false;
    QSaveFile target(path);
    target.setDirectWriteFallback(false);
    return target.open(QIODevice::WriteOnly) && target.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner)
        && target.write(bytes) == bytes.size() && target.commit();
}

constexpr qsizetype MaxImportBytes = 1024 * 1024;
QString hash(const QByteArray &bytes)
{
    return QString::fromLatin1(QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex());
}
QByteArray readImport(const QUrl &url)
{
    const QFileInfo info(url.toLocalFile());
    QFile file(info.absoluteFilePath());
    if (!url.isLocalFile() || !url.host().isEmpty() || !info.isFile() || info.isSymLink() || info.size() > MaxImportBytes
        || !file.open(QIODevice::ReadOnly)) return {};
    const auto bytes = file.read(MaxImportBytes + 1);
    return bytes.size() <= MaxImportBytes && file.error() == QFileDevice::NoError ? bytes : QByteArray{};
}
std::optional<QJsonDocument> parseJsonc(const QByteArray &bytes)
{
    QByteArray withoutComments;
    withoutComments.reserve(bytes.size());
    bool inString = false;
    bool escaped = false;
    bool lineComment = false;
    bool blockComment = false;
    for (qsizetype index = 0; index < bytes.size(); ++index) {
        const char current = bytes.at(index);
        const char next = index + 1 < bytes.size() ? bytes.at(index + 1) : '\0';
        if (lineComment) {
            if (current == '\n' || current == '\r') {
                lineComment = false;
                withoutComments.append(current);
            } else {
                withoutComments.append(' ');
            }
            continue;
        }
        if (blockComment) {
            if (current == '*' && next == '/') {
                blockComment = false;
                withoutComments.append("  ");
                ++index;
            } else {
                withoutComments.append(current == '\n' || current == '\r' ? current : ' ');
            }
            continue;
        }
        if (inString) {
            withoutComments.append(current);
            if (escaped) escaped = false;
            else if (current == '\\') escaped = true;
            else if (current == '"') inString = false;
            continue;
        }
        if (current == '"') {
            inString = true;
            withoutComments.append(current);
        } else if (current == '/' && next == '/') {
            lineComment = true;
            withoutComments.append("  ");
            ++index;
        } else if (current == '/' && next == '*') {
            blockComment = true;
            withoutComments.append("  ");
            ++index;
        } else {
            withoutComments.append(current);
        }
    }
    if (blockComment || inString) return std::nullopt;

    QByteArray withoutTrailingCommas;
    withoutTrailingCommas.reserve(withoutComments.size());
    inString = false;
    escaped = false;
    for (qsizetype index = 0; index < withoutComments.size(); ++index) {
        const char current = withoutComments.at(index);
        if (inString) {
            withoutTrailingCommas.append(current);
            if (escaped) escaped = false;
            else if (current == '\\') escaped = true;
            else if (current == '"') inString = false;
            continue;
        }
        if (current == '"') {
            inString = true;
            withoutTrailingCommas.append(current);
        } else if (current == ',') {
            qsizetype next = index + 1;
            while (next < withoutComments.size() && std::isspace(static_cast<unsigned char>(withoutComments.at(next)))) ++next;
            if (next < withoutComments.size() && (withoutComments.at(next) == '}' || withoutComments.at(next) == ']')) continue;
            withoutTrailingCommas.append(current);
        } else {
            withoutTrailingCommas.append(current);
        }
    }
    QJsonParseError error;
    const auto document = QJsonDocument::fromJson(withoutTrailingCommas, &error);
    return error.error == QJsonParseError::NoError ? std::optional<QJsonDocument>{document} : std::nullopt;
}
struct Import {
    QString name;
    LaunchSettings launch;
    QString colorScheme;
    QString lightColorScheme;
    QString darkColorScheme;
    QString unfocusedColorScheme;
    QString unfocusedLightColorScheme;
    QString unfocusedDarkColorScheme;
    QString fontFamily;
    qreal fontPointSize{};
    int fontWeight{};
    QVariantMap fontFeatures;
    QVariantMap fontAxes;
    qreal backgroundOpacity{-1};
    qreal unfocusedBackgroundOpacity{-1};
    QString padding;
    QString scrollbarState;
    QString intenseTextStyle;
    QString cursorShape;
    int cursorHeight{};
    QString unfocusedCursorShape;
    int unfocusedCursorHeight{};
    QString tabColor;
    QString tabTitle;
    bool suppressApplicationTitle{false};
    bool hidden{false};
    QString icon;
    int useAcrylic{-1};
    int unfocusedUseAcrylic{-1};
    int retroTerminalEffect{-1};
    int unfocusedRetroTerminalEffect{-1};
    int profileBackgroundImageAcrossWindow{-1};
    int tabWidthMode{0};
    int newTabPosition{1};
    int showTabsInTitlebar{1};
    int showTabsFullscreen{0};
    int showTerminalTitleInTitlebar{1};
    int useAcrylicInTabRow{0};
    int alwaysShowTabs{1};
    int confirmCloseAllTabs{1};
    int alwaysOnTop{0};
    TerminalBackgroundImage backgroundImage;
    bool unfocusedBackgroundImageOverride{false};
    TerminalBackgroundImage unfocusedBackgroundImage;
    bool hasProfileKeyboardMappings{false};
    QJsonArray profileKeyboardMappings;
    bool hasKittyCustomModes{false};
    QJsonArray kittyCustomModes;
    int environmentCount{};
    QString sourceFormat{QStringLiteral("kwiNG")};
    QString profileId;
    QString sourceDirectory;
    QString menuFolder;
    QString hostDestination;
    QString hostGroup;
    QStringList hostTags;
    QString hostProtocol;
    int hostPort{};
    bool hostTagsOmitted{false};
    QStringList omittedFields;
    QVariantMap windowsTerminalPalettes;
    QVariantMap windowsTerminalSchemeNames;
    QVariantMap windowsTerminalPaletteOverrides;
    bool kittyPaletteAvailable{false};
    QVariantMap kittyPalette;
    QVariantMap portablePalettes;
};

bool uniqueYamlMap(const YAML::Node &node)
{
    if (!node.IsDefined() || !node.IsMap())
        return false;
    QSet<QString> keys;
    for (const auto &entry : node) {
        if (!entry.first.IsScalar())
            return false;
        const auto key = QString::fromStdString(entry.first.Scalar());
        if (key.isEmpty() || key.contains(QChar::Null) || keys.contains(key))
            return false;
        keys.insert(key);
    }
    return true;
}

YAML::Node yamlMember(const YAML::Node &node, const char *key)
{
    if (!node.IsDefined() || !node.IsMap())
        return {};
    return node[std::string(key)];
}

std::optional<YAML::Node> parseTabbyConfig(const QByteArray &bytes)
{
    if (bytes.isEmpty() || bytes.size() > MaxImportBytes)
        return std::nullopt;
    try {
        const auto documents = YAML::LoadAll(bytes.toStdString());
        if (documents.size() != 1 || !uniqueYamlMap(documents.front()))
            return std::nullopt;
        const auto profiles = yamlMember(documents.front(), "profiles");
        if (!profiles.IsDefined() || !profiles.IsSequence() || profiles.size() > 4096)
            return std::nullopt;
        return documents.front();
    } catch (const YAML::Exception &) {
        return std::nullopt;
    }
}

std::optional<QString> yamlText(const YAML::Node &node, qsizetype maximum = 4096)
{
    if (!node.IsDefined() || !node.IsScalar())
        return std::nullopt;
    const auto value = QString::fromStdString(node.Scalar());
    if (value.size() > maximum || value.contains(QChar::Null) || value.contains(QLatin1Char('\n')) || value.contains(QLatin1Char('\r')))
        return std::nullopt;
    return value;
}

std::optional<qint64> yamlInteger(const YAML::Node &node)
{
    const auto text = yamlText(node, 24);
    if (!text)
        return std::nullopt;
    bool valid = false;
    const qint64 value = text->toLongLong(&valid);
    return valid ? std::optional<qint64>{value} : std::nullopt;
}

std::optional<bool> yamlBoolean(const YAML::Node &node)
{
    const auto text = yamlText(node, 8);
    if (!text)
        return std::nullopt;
    if (text->compare(QLatin1String("true"), Qt::CaseInsensitive) == 0)
        return true;
    if (text->compare(QLatin1String("false"), Qt::CaseInsensitive) == 0)
        return false;
    return std::nullopt;
}

bool safeSshToken(const QString &value, qsizetype maximum = 1024)
{
    return !value.isEmpty() && value.size() <= maximum && !value.startsWith(QLatin1Char('-')) && std::none_of(value.cbegin(), value.cend(), [](QChar ch) {
        return ch.isSpace() || ch.category() == QChar::Other_Control || ch.isNull() || ch.isNonCharacter();
    });
}

QVariantList tabbyProfileChoices(const QByteArray &bytes)
{
    const auto root = parseTabbyConfig(bytes);
    if (!root)
        return {};
    const auto profiles = yamlMember(*root, "profiles");
    QVariantList choices;
    for (qsizetype index = 0; index < static_cast<qsizetype>(profiles.size()); ++index) {
        const auto profile = profiles[static_cast<std::size_t>(index)];
        if (!uniqueYamlMap(profile))
            continue;
        const auto type = yamlText(yamlMember(profile, "type"), 32);
        const auto name = yamlText(yamlMember(profile, "name"), 128);
        if (!type || *type != QLatin1String("ssh") || !name || name->trimmed().isEmpty())
            continue;
        const auto sourceId = yamlText(yamlMember(profile, "id"), 256);
        const QString id = sourceId && !sourceId->isEmpty() ? *sourceId : QStringLiteral("index:%1").arg(index);
        choices.append(QVariantMap{{QStringLiteral("id"), id}, {QStringLiteral("name"), *name}});
    }
    return choices;
}

struct TabbyProfileView {
    YAML::Node profile;
    QString id;
};

std::optional<TabbyProfileView> findTabbyProfile(const YAML::Node &root, const QString &profileId)
{
    const auto profiles = yamlMember(root, "profiles");
    std::optional<TabbyProfileView> result;
    for (qsizetype index = 0; index < static_cast<qsizetype>(profiles.size()); ++index) {
        const auto profile = profiles[static_cast<std::size_t>(index)];
        if (!uniqueYamlMap(profile))
            continue;
        const auto id = yamlText(yamlMember(profile, "id"), 256);
        const QString candidateId = id && !id->isEmpty() ? *id : QStringLiteral("index:%1").arg(index);
        if (candidateId != profileId)
            continue;
        if (result)
            return std::nullopt;
        result = TabbyProfileView{profile, candidateId};
    }
    return result;
}

std::optional<YAML::Node> effectiveTabbyOptions(const YAML::Node &root, const YAML::Node &profile)
{
    const auto defaults = yamlMember(root, "profileDefaults");
    if (defaults.IsDefined() && !defaults.IsNull() && !uniqueYamlMap(defaults))
        return std::nullopt;
    const auto defaultOptions = yamlMember(defaults, "options");
    if (defaultOptions.IsDefined() && !defaultOptions.IsNull() && !uniqueYamlMap(defaultOptions))
        return std::nullopt;
    const auto profileOptions = yamlMember(profile, "options");
    if (profileOptions.IsDefined() && !profileOptions.IsNull() && !uniqueYamlMap(profileOptions))
        return std::nullopt;

    YAML::Node merged(YAML::NodeType::Map);
    if (defaultOptions.IsDefined() && defaultOptions.IsMap()) {
        for (const auto &entry : defaultOptions)
            merged[entry.first.Scalar()] = entry.second;
    }
    if (profileOptions.IsDefined() && !profileOptions.IsNull()) {
        for (const auto &entry : profileOptions)
            merged[entry.first.Scalar()] = entry.second;
    }
    const auto inheritedAlgorithms = yamlMember(defaultOptions, "algorithms");
    const auto explicitAlgorithms = yamlMember(profileOptions, "algorithms");
    if ((inheritedAlgorithms.IsDefined() && !inheritedAlgorithms.IsNull() && !uniqueYamlMap(inheritedAlgorithms))
        || (explicitAlgorithms.IsDefined() && !explicitAlgorithms.IsNull() && !uniqueYamlMap(explicitAlgorithms)))
        return std::nullopt;
    const bool inheritedAlgorithmsMap = inheritedAlgorithms.IsDefined() && inheritedAlgorithms.IsMap();
    const bool explicitAlgorithmsMap = explicitAlgorithms.IsDefined() && explicitAlgorithms.IsMap();
    if (inheritedAlgorithmsMap || explicitAlgorithmsMap) {
        YAML::Node mergedAlgorithms(YAML::NodeType::Map);
        if (inheritedAlgorithmsMap) {
            for (const auto &entry : inheritedAlgorithms)
                mergedAlgorithms[entry.first.Scalar()] = entry.second;
        }
        if (explicitAlgorithmsMap) {
            for (const auto &entry : explicitAlgorithms)
                mergedAlgorithms[entry.first.Scalar()] = entry.second;
        }
        merged["algorithms"] = mergedAlgorithms;
    }
    return merged;
}

std::optional<QString> tabbySshDestination(const YAML::Node &options, bool *promptForUser = nullptr)
{
    const auto host = yamlText(yamlMember(options, "host"), 253);
    if (!host || !safeSshToken(*host, 253) || host->contains(QLatin1Char('@')))
        return std::nullopt;
    const auto userNode = yamlMember(options, "user");
    const auto user = !userNode.IsDefined() ? std::optional<QString>{QStringLiteral("root")}
        : userNode.IsNull()                 ? std::optional<QString>{QString{}}
                                            : yamlText(userNode, 128);
    if (!user || (!user->isEmpty() && !safeSshToken(*user, 128)))
        return std::nullopt;
    if (promptForUser)
        *promptForUser = user->isEmpty();
    const auto portNode = yamlMember(options, "port");
    const auto port = portNode.IsDefined() && !portNode.IsNull() ? yamlInteger(portNode) : std::optional<qint64>{22};
    if (!port || *port < 1 || *port > 65535)
        return std::nullopt;
    QString hostPart = *host;
    if (hostPart.contains(QLatin1Char(':')) && !hostPart.startsWith(QLatin1Char('[')))
        hostPart = QStringLiteral("[%1]").arg(hostPart);
    QString destination = user->isEmpty() ? hostPart : QStringLiteral("%1@%2").arg(*user, hostPart);
    if (*port != 22)
        destination += QStringLiteral(":%1").arg(*port);
    return destination;
}

bool collectTabbyJumpChain(const YAML::Node &root, const QString &profileId, QSet<QString> &visited, QStringList &chain, QStringList &omitted, int depth = 0)
{
    if (depth >= 8 || profileId.isEmpty() || visited.contains(profileId))
        return false;
    const auto profile = findTabbyProfile(root, profileId);
    if (!profile)
        return false;
    const auto type = yamlText(yamlMember(profile->profile, "type"), 32);
    const auto options = effectiveTabbyOptions(root, profile->profile);
    if (!type || *type != QLatin1String("ssh") || !options)
        return false;
    visited.insert(profileId);
    const auto next = yamlMember(*options, "jumpHost");
    if (next.IsDefined() && !next.IsNull()) {
        const auto nextId = yamlText(next, 256);
        if (!nextId || (!nextId->isEmpty() && !collectTabbyJumpChain(root, *nextId, visited, chain, omitted, depth + 1)))
            return false;
    }
    bool promptForUser = false;
    const auto destination = tabbySshDestination(*options, &promptForUser);
    if (!destination)
        return false;
    if (promptForUser)
        omitted.append(QStringLiteral("options.jumpHost profile username prompt (OpenSSH uses the local account when no username is specified)"));
    const auto keys = yamlMember(*options, "privateKeys");
    const auto auth = yamlMember(*options, "auth");
    const auto proxy = yamlMember(*options, "proxyCommand");
    const auto forwards = yamlMember(*options, "forwardedPorts");
    const auto keyOrAuth =
        (keys.IsDefined() && keys.IsSequence() && keys.size() > 0) || (auth.IsDefined() && !auth.IsNull() && !yamlText(auth, 32).value_or(QString{}).isEmpty());
    const auto extraTransport = (proxy.IsDefined() && !proxy.IsNull()) || (forwards.IsDefined() && forwards.IsSequence() && forwards.size() > 0)
        || yamlMember(*options, "socksProxyHost").IsDefined() || yamlMember(*options, "httpProxyHost").IsDefined();
    if (keyOrAuth || extraTransport)
        omitted.append(
            QStringLiteral("options.jumpHost profile-specific authentication, keys, and transport settings (configure the jump host in local SSH config)"));
    chain.append(*destination);
    return true;
}

QJsonArray profileKeyboardMappingsForPreset(const TerminalSettings &settings, const QString &presetName)
{
    QJsonParseError parseError;
    const auto document = QJsonDocument::fromJson(settings.profileKeyboardMappings().toUtf8(), &parseError);
    if (parseError.error != QJsonParseError::NoError || !document.isArray()) {
        return {};
    }

    QVariantList selected;
    for (const QJsonValue &value : document.array()) {
        if (!value.isObject()) {
            continue;
        }
        auto mapping = value.toObject().toVariantMap();
        if (mapping.value(QStringLiteral("presetName")).toString() != presetName) {
            continue;
        }
        mapping.remove(QStringLiteral("presetName"));
        selected.append(mapping);
    }

    QVariantList normalized;
    for (QVariant &mappingValue : selected) {
        auto mapping = mappingValue.toMap();
        mapping.insert(QStringLiteral("presetName"), presetName);
        mappingValue = mapping;
    }
    if (!TerminalSettings::normalizeProfileKeyboardMappings(selected, normalized).isEmpty()) {
        return {};
    }

    QJsonArray result;
    for (const QVariant &mappingValue : normalized) {
        auto mapping = mappingValue.toMap();
        mapping.remove(QStringLiteral("presetName"));
        result.append(QJsonObject::fromVariantMap(mapping));
    }
    return result;
}

std::optional<Import> decodeTabbyImport(const QByteArray &bytes, const QString &profileId)
{
    try {
        const auto root = parseTabbyConfig(bytes);
        if (!root || profileId.isEmpty())
            return std::nullopt;
        const auto selectedProfile = findTabbyProfile(*root, profileId);
        if (!selectedProfile)
            return std::nullopt;
        const auto profile = selectedProfile->profile;
        const auto type = yamlText(yamlMember(profile, "type"), 32);
        const auto profileName = yamlText(yamlMember(profile, "name"), 128);
        if (!type || *type != QLatin1String("ssh") || !profileName)
            return std::nullopt;
        const auto name = profileName->trimmed();
        if (!validName(name) || !WorkflowStore::validName(name) || name == TerminalPresets::builtinPresetName())
            return std::nullopt;
        const auto effectiveOptions = effectiveTabbyOptions(*root, profile);
        if (!effectiveOptions)
            return std::nullopt;
        const auto option = [&effectiveOptions](const char *key) {
            return yamlMember(*effectiveOptions, key);
        };
        const auto textOption = [&option](const char *key, qsizetype maximum = 4096) -> std::optional<QString> {
            const auto value = option(key);
            if (!value.IsDefined() || value.IsNull())
                return QString{};
            return yamlText(value, maximum);
        };

        const auto host = textOption("host", 253);
        if (!host || !safeSshToken(*host, 253) || host->contains(QLatin1Char('@')))
            return std::nullopt;
        Import result;
        result.name = name;
        result.sourceFormat = QStringLiteral("Tabby SSH");
        result.launch.command = {QStringLiteral("ssh")};
        const auto omit = [&result](const QString &field) {
            result.omittedFields.append(field);
        };
        const auto addOption = [&result](const QString &value) {
            result.launch.command.append(QStringLiteral("-o"));
            result.launch.command.append(value);
        };

        const auto userNode = option("user");
        const auto user = !userNode.IsDefined() ? std::optional<QString>{QStringLiteral("root")}
            : userNode.IsNull()                 ? std::optional<QString>{QString{}}
                                                : yamlText(userNode, 128);
        if (user && !user->isEmpty() && safeSshToken(*user, 128)) {
            result.launch.command << QStringLiteral("-l") << *user;
        } else if (user && user->isEmpty()) {
            omit(QStringLiteral("options.user (Tabby asks for a username at connect time)"));
        } else if (!user) {
            omit(QStringLiteral("options.user (unsafe value)"));
        }

        const auto portNode = option("port");
        const auto port = portNode.IsDefined() && !portNode.IsNull() ? yamlInteger(portNode) : std::optional<qint64>{22};
        if (!port || *port < 1 || *port > 65535)
            return std::nullopt;
        if (*port != 22)
            result.launch.command << QStringLiteral("-p") << QString::number(*port);

        const auto keyPaths = option("privateKeys");
        if (keyPaths.IsDefined() && !keyPaths.IsNull()) {
            if (!keyPaths.IsSequence() || keyPaths.size() > 32) {
                omit(QStringLiteral("options.privateKeys (expected at most 32 key paths)"));
            } else {
                for (const auto &keyNode : keyPaths) {
                    const auto key = yamlText(keyNode, 4096);
                    if (key && !key->isEmpty())
                        result.launch.command << QStringLiteral("-i") << *key;
                    else
                        omit(QStringLiteral("options.privateKeys (invalid path omitted)"));
                }
            }
        }

        const auto booleanOption = [&option, &omit](const char *key) -> std::optional<bool> {
            const auto value = option(key);
            if (!value.IsDefined() || value.IsNull())
                return false;
            const auto boolean = yamlBoolean(value);
            if (!boolean)
                omit(QStringLiteral("options.%1 (expected true or false)").arg(QLatin1String(key)));
            return boolean;
        };
        if (booleanOption("agentForward").value_or(false))
            result.launch.command.append(QStringLiteral("-A"));
        if (booleanOption("x11").value_or(false))
            result.launch.command.append(QStringLiteral("-X"));

        const auto jumpHost = textOption("jumpHost", 256);
        if (jumpHost && !jumpHost->isEmpty()) {
            QStringList jumpChain;
            QSet<QString> visitedProfiles{selectedProfile->id};
            if (collectTabbyJumpChain(*root, *jumpHost, visitedProfiles, jumpChain, result.omittedFields))
                result.launch.command << QStringLiteral("-J") << jumpChain.join(QLatin1Char(','));
            else
                omit(QStringLiteral("options.jumpHost (referenced SSH profile is unavailable or the jump chain is invalid)"));
        } else if (!jumpHost) {
            omit(QStringLiteral("options.jumpHost (invalid profile reference)"));
        }

        const auto positiveInt = [&option, &omit](const char *key, qint64 fallback, qint64 maximum) -> std::optional<qint64> {
            const auto value = option(key);
            if (!value.IsDefined() || value.IsNull())
                return fallback;
            const auto integer = yamlInteger(value);
            if (!integer || *integer < 0 || *integer > maximum) {
                omit(QStringLiteral("options.%1 (outside supported range)").arg(QLatin1String(key)));
                return std::nullopt;
            }
            return integer;
        };
        if (const auto interval = positiveInt("keepaliveInterval", 5000, 86400000)) {
            addOption(QStringLiteral("ServerAliveInterval=%1").arg((*interval + 999) / 1000));
        }
        if (const auto count = positiveInt("keepaliveCountMax", 10, 255)) {
            addOption(QStringLiteral("ServerAliveCountMax=%1").arg(*count));
        }
        const auto timeoutNode = option("readyTimeout");
        if (timeoutNode.IsDefined() && !timeoutNode.IsNull()) {
            if (const auto timeout = positiveInt("readyTimeout", 0, 300000))
                addOption(QStringLiteral("ConnectTimeout=%1").arg((*timeout + 999) / 1000));
        }

        const auto auth = textOption("auth", 32);
        if (auth && !auth->isEmpty()) {
            if (*auth == QLatin1String("publicKey") || *auth == QLatin1String("agent"))
                addOption(QStringLiteral("PreferredAuthentications=publickey"));
            else if (*auth == QLatin1String("password"))
                addOption(QStringLiteral("PreferredAuthentications=password,keyboard-interactive"));
            else if (*auth == QLatin1String("keyboardInteractive"))
                addOption(QStringLiteral("PreferredAuthentications=keyboard-interactive"));
            else
                omit(QStringLiteral("options.auth (unsupported authentication mode)"));
        } else if (!auth) {
            omit(QStringLiteral("options.auth (invalid value)"));
        }

        const auto algorithms = option("algorithms");
        bool hasMappedAlgorithmList = false;
        if (algorithms.IsDefined() && !algorithms.IsNull()) {
            if (!uniqueYamlMap(algorithms)) {
                omit(QStringLiteral("options.algorithms (invalid mapping)"));
            } else {
                const QList<QPair<const char *, const char *>> algorithmFields{{"kex", "KexAlgorithms"},
                                                                               {"cipher", "Ciphers"},
                                                                               {"hmac", "MACs"},
                                                                               {"serverHostKey", "HostKeyAlgorithms"}};
                for (const auto &[sourceKey, sshKey] : algorithmFields) {
                    const auto list = yamlMember(algorithms, sourceKey);
                    if (!list.IsDefined() || list.IsNull())
                        continue;
                    QStringList values;
                    bool valid = list.IsDefined() && list.IsSequence() && list.size() <= 128;
                    if (valid) {
                        for (const auto &item : list) {
                            const auto value = yamlText(item, 128);
                            if (!value || !QRegularExpression(QStringLiteral("^[A-Za-z0-9@._+-]+$")).match(*value).hasMatch()) {
                                valid = false;
                                break;
                            }
                            values.append(*value);
                        }
                    }
                    if (valid && !values.isEmpty()) {
                        addOption(QStringLiteral("%1=%2").arg(QLatin1String(sshKey), values.join(QLatin1Char(','))));
                        hasMappedAlgorithmList = true;
                    } else if (!valid)
                        omit(QStringLiteral("options.algorithms.%1 (unsupported list)").arg(QLatin1String(sourceKey)));
                }
                const auto compression = yamlMember(algorithms, "compression");
                if (compression.IsDefined() && !compression.IsNull() && (!compression.IsSequence() || compression.size() > 0))
                    omit(QStringLiteral("options.algorithms.compression (Tabby algorithm list differs from OpenSSH compression toggle)"));
                static const QSet<QString> knownAlgorithms{QStringLiteral("kex"),
                                                           QStringLiteral("cipher"),
                                                           QStringLiteral("hmac"),
                                                           QStringLiteral("serverHostKey"),
                                                           QStringLiteral("compression")};
                for (const auto &entry : algorithms) {
                    const auto key = QString::fromStdString(entry.first.Scalar());
                    if (!knownAlgorithms.contains(key))
                        omit(QStringLiteral("options.algorithms.%1 (unsupported category)").arg(key));
                }
            }
        }
        if (!hasMappedAlgorithmList)
            omit(QStringLiteral("options.algorithms (Tabby's provider defaults are not copied; OpenSSH applies its local policy)"));

        const auto forwarded = option("forwardedPorts");
        if (forwarded.IsDefined() && !forwarded.IsNull()) {
            if (!forwarded.IsSequence() || forwarded.size() > 64) {
                omit(QStringLiteral("options.forwardedPorts (expected at most 64 entries)"));
            } else {
                const auto hostPort = [](const QString &value) {
                    if (value.contains(QLatin1Char(':')) && !value.startsWith(QLatin1Char('[')))
                        return QStringLiteral("[%1]").arg(value);
                    return value;
                };
                const auto validForwardHost = [](const QString &value) {
                    return value.isEmpty() || (safeSshToken(value, 253) && !value.contains(QLatin1Char(',')));
                };
                for (qsizetype index = 0; index < static_cast<qsizetype>(forwarded.size()); ++index) {
                    const auto item = forwarded[static_cast<std::size_t>(index)];
                    if (!uniqueYamlMap(item)) {
                        omit(QStringLiteral("options.forwardedPorts[%1] (invalid mapping)").arg(index));
                        continue;
                    }
                    const auto typeValue = yamlText(yamlMember(item, "type"), 16);
                    const auto bindHost = yamlText(yamlMember(item, "host"), 253);
                    const auto bindPort = yamlInteger(yamlMember(item, "port"));
                    if (!typeValue || !bindHost || !bindPort || *bindPort < 1 || *bindPort > 65535 || !validForwardHost(*bindHost)) {
                        omit(QStringLiteral("options.forwardedPorts[%1] (invalid bind endpoint)").arg(index));
                        continue;
                    }
                    QString specification = bindHost->isEmpty() ? QString::number(*bindPort) : QStringLiteral("%1:%2").arg(hostPort(*bindHost)).arg(*bindPort);
                    if (*typeValue == QLatin1String("Dynamic")) {
                        result.launch.command << QStringLiteral("-D") << specification;
                        continue;
                    }
                    const auto targetHost = yamlText(yamlMember(item, "targetAddress"), 253);
                    const auto targetPort = yamlInteger(yamlMember(item, "targetPort"));
                    if (!targetHost || !safeSshToken(*targetHost, 253) || targetHost->contains(QLatin1Char(',')) || !targetPort || *targetPort < 1
                        || *targetPort > 65535 || (*typeValue != QLatin1String("Local") && *typeValue != QLatin1String("Remote"))) {
                        omit(QStringLiteral("options.forwardedPorts[%1] (invalid target or unsupported type)").arg(index));
                        continue;
                    }
                    specification += QStringLiteral(":%1:%2").arg(hostPort(*targetHost)).arg(*targetPort);
                    result.launch.command << (*typeValue == QLatin1String("Local") ? QStringLiteral("-L") : QStringLiteral("-R")) << specification;
                }
            }
        }

        result.launch.command.append(*host);
        static const QSet<QString> recognizedOptions{QStringLiteral("host"),
                                                     QStringLiteral("port"),
                                                     QStringLiteral("user"),
                                                     QStringLiteral("auth"),
                                                     QStringLiteral("password"),
                                                     QStringLiteral("privateKeys"),
                                                     QStringLiteral("keepaliveInterval"),
                                                     QStringLiteral("keepaliveCountMax"),
                                                     QStringLiteral("readyTimeout"),
                                                     QStringLiteral("x11"),
                                                     QStringLiteral("skipBanner"),
                                                     QStringLiteral("jumpHost"),
                                                     QStringLiteral("agentForward"),
                                                     QStringLiteral("warnOnClose"),
                                                     QStringLiteral("algorithms"),
                                                     QStringLiteral("proxyCommand"),
                                                     QStringLiteral("forwardedPorts"),
                                                     QStringLiteral("socksProxyHost"),
                                                     QStringLiteral("socksProxyPort"),
                                                     QStringLiteral("httpProxyHost"),
                                                     QStringLiteral("httpProxyPort"),
                                                     QStringLiteral("reuseSession"),
                                                     QStringLiteral("scripts"),
                                                     QStringLiteral("input"),
                                                     QStringLiteral("cwd"),
                                                     QStringLiteral("rememberCwd"),
                                                     QStringLiteral("term")};
        for (const auto &entry : *effectiveOptions) {
            const QString key = QString::fromStdString(entry.first.Scalar());
            if (key == QLatin1String("password"))
                omit(QStringLiteral("options.password (credential value is never imported)"));
            else if (key == QLatin1String("proxyCommand"))
                omit(QStringLiteral("options.proxyCommand (local command is never imported)"));
            else if (key == QLatin1String("socksProxyHost") || key == QLatin1String("socksProxyPort") || key == QLatin1String("httpProxyHost")
                     || key == QLatin1String("httpProxyPort"))
                omit(QStringLiteral("options.%1 (proxy transport is not representable by this SSH launch)").arg(key));
            else if (key == QLatin1String("scripts"))
                omit(QStringLiteral("options.scripts (local login scripts are never imported)"));
            else if (key == QLatin1String("reuseSession")) {
                const auto enabled = yamlBoolean(entry.second);
                if (!enabled)
                    omit(QStringLiteral("options.reuseSession (invalid value)"));
                else if (*enabled)
                    omit(QStringLiteral("options.reuseSession (Tabby session reuse needs a different connection manager)"));
            } else if (key == QLatin1String("cwd"))
                omit(QStringLiteral("options.cwd (remote working directory is not launched as a remote command)"));
            else if (key == QLatin1String("rememberCwd"))
                omit(QStringLiteral("options.rememberCwd (Tabby remote directory history)"));
            else if (key == QLatin1String("term"))
                omit(QStringLiteral("options.term (remote PTY type is controlled by OpenSSH)"));
            else if (key == QLatin1String("skipBanner"))
                omit(QStringLiteral("options.skipBanner (Tabby SSH banner behavior)"));
            else if (key == QLatin1String("warnOnClose"))
                omit(QStringLiteral("options.warnOnClose (Tabby confirmation behavior)"));
            else if (key == QLatin1String("input"))
                omit(QStringLiteral("options.input (Tabby key processing behavior)"));
            else if (!recognizedOptions.contains(key))
                omit(QStringLiteral("options.%1 (unsupported field)").arg(key));
        }
        for (const auto &entry : profile) {
            const QString key = QString::fromStdString(entry.first.Scalar());
            if (key != QLatin1String("id") && key != QLatin1String("type") && key != QLatin1String("name") && key != QLatin1String("options"))
                omit(QStringLiteral("profile.%1 (not imported)").arg(key));
        }
        const auto reuseSession = option("reuseSession");
        if (!reuseSession.IsDefined() || reuseSession.IsNull())
            omit(QStringLiteral("options.reuseSession (Tabby's default session reuse needs a different connection manager)"));
        result.omittedFields.removeDuplicates();
        std::sort(result.omittedFields.begin(), result.omittedFields.end());
        if (!validateLaunchSettings(result.launch))
            return std::nullopt;
        return result;
    } catch (const YAML::Exception &) {
        return std::nullopt;
    }
}

struct TermiusCsvDocument {
    QList<QStringList> rows;
    QMap<QString, qsizetype> columns;
};

std::optional<TermiusCsvDocument> parseTermiusCsv(const QByteArray &bytes)
{
    if (bytes.isEmpty() || bytes.size() > MaxImportBytes)
        return std::nullopt;
    QByteArray utf8 = bytes;
    if (utf8.startsWith("\xef\xbb\xbf"))
        utf8.remove(0, 3);
    const QString source = QString::fromUtf8(utf8);
    if (source.toUtf8() != utf8 || source.contains(QChar::Null))
        return std::nullopt;

    TermiusCsvDocument document;
    QStringList row;
    QString field;
    bool quoted = false;
    bool afterQuote = false;
    bool recordStarted = false;
    const auto appendField = [&]() {
        if (row.size() >= 64 || field.size() > 4096)
            return false;
        row.append(field);
        field.clear();
        afterQuote = false;
        return true;
    };
    const auto appendRow = [&]() {
        if (!appendField() || document.rows.size() >= 4097)
            return false;
        document.rows.append(row);
        row.clear();
        recordStarted = false;
        return true;
    };
    for (qsizetype index = 0; index < source.size(); ++index) {
        const QChar current = source.at(index);
        if (quoted) {
            if (current == QLatin1Char('"')) {
                if (index + 1 < source.size() && source.at(index + 1) == QLatin1Char('"')) {
                    field.append(QLatin1Char('"'));
                    ++index;
                } else {
                    quoted = false;
                    afterQuote = true;
                }
            } else {
                field.append(current);
            }
            recordStarted = true;
            continue;
        }
        if (afterQuote) {
            if (current == QLatin1Char(' ') || current == QLatin1Char('\t'))
                continue;
            if (current == QLatin1Char(',')) {
                if (!appendField())
                    return std::nullopt;
                recordStarted = true;
                continue;
            }
            if (current == QLatin1Char('\r') || current == QLatin1Char('\n')) {
                if (!appendRow())
                    return std::nullopt;
                if (current == QLatin1Char('\r') && index + 1 < source.size() && source.at(index + 1) == QLatin1Char('\n'))
                    ++index;
                continue;
            }
            return std::nullopt;
        }
        if (current == QLatin1Char('"')) {
            if (!field.isEmpty())
                return std::nullopt;
            quoted = true;
            recordStarted = true;
        } else if (current == QLatin1Char(',')) {
            if (!appendField())
                return std::nullopt;
            recordStarted = true;
        } else if (current == QLatin1Char('\r') || current == QLatin1Char('\n')) {
            if (!appendRow())
                return std::nullopt;
            if (current == QLatin1Char('\r') && index + 1 < source.size() && source.at(index + 1) == QLatin1Char('\n'))
                ++index;
        } else {
            field.append(current);
            recordStarted = true;
        }
    }
    if (quoted)
        return std::nullopt;
    if (recordStarted || !field.isEmpty() || !row.isEmpty()) {
        if (!appendRow())
            return std::nullopt;
    }
    while (!document.rows.isEmpty() && document.rows.constLast().size() == 1 && document.rows.constLast().first().trimmed().isEmpty())
        document.rows.removeLast();
    if (document.rows.size() < 2 || document.rows.constFirst().size() > 64)
        return std::nullopt;

    const QMap<QString, QStringList> aliases{
        {QStringLiteral("group"), {QStringLiteral("group"), QStringLiteral("groups")}},
        {QStringLiteral("label"), {QStringLiteral("label"), QStringLiteral("name")}},
        {QStringLiteral("tags"), {QStringLiteral("tag"), QStringLiteral("tags")}},
        {QStringLiteral("address"),
         {QStringLiteral("host"), QStringLiteral("hostname"), QStringLiteral("hostnameip"), QStringLiteral("address"), QStringLiteral("ip")}},
        {QStringLiteral("protocol"), {QStringLiteral("protocol"), QStringLiteral("type")}},
        {QStringLiteral("port"), {QStringLiteral("port")}},
        {QStringLiteral("user"), {QStringLiteral("username"), QStringLiteral("user")}},
        {QStringLiteral("password"), {QStringLiteral("password")}},
    };
    for (qsizetype index = 0; index < document.rows.constFirst().size(); ++index) {
        QString header = document.rows.constFirst().at(index).trimmed().toCaseFolded();
        header.remove(QRegularExpression(QStringLiteral("[^a-z0-9]")));
        if (header.isEmpty())
            continue;
        for (auto it = aliases.cbegin(); it != aliases.cend(); ++it) {
            if (!it.value().contains(header))
                continue;
            if (document.columns.contains(it.key()))
                return std::nullopt;
            document.columns.insert(it.key(), index);
            break;
        }
    }
    return document.columns.contains(QStringLiteral("address")) ? std::optional<TermiusCsvDocument>{document} : std::nullopt;
}

struct TermiusCsvHost {
    qsizetype rowIndex{};
    QString label;
    QString address;
    QString user;
    QString protocol;
    QString group;
    QString tags;
    QString password;
    qint64 port{};
};

struct TermiusTags {
    QStringList values;
    bool omitted{false};
};

TermiusTags parseTermiusTags(const QString &source)
{
    TermiusTags result;
    QSet<QString> seen;
    const auto values = source.split(QRegularExpression(QStringLiteral("[,;|]")), Qt::SkipEmptyParts);
    for (const auto &raw : values) {
        const auto tag = raw.trimmed();
        if (tag.isEmpty()) continue;
        const auto folded = tag.toCaseFolded();
        if (tag.size() > 32 || !WorkflowStore::validText(tag)
            || tag.contains(QLatin1Char('\n')) || tag.contains(QLatin1Char('\t'))
            || result.values.size() >= 8 || seen.contains(folded)) {
            result.omitted = true;
            continue;
        }
        seen.insert(folded);
        result.values.append(tag);
    }
    return result;
}

std::optional<TermiusCsvHost> termiusCsvHost(const TermiusCsvDocument &document, qsizetype rowIndex)
{
    if (rowIndex < 0 || rowIndex + 1 >= document.rows.size())
        return std::nullopt;
    const auto &row = document.rows.at(rowIndex + 1);
    const auto value = [&document, &row](const QString &column) {
        const auto it = document.columns.constFind(column);
        return it == document.columns.cend() || it.value() >= row.size() ? QString{} : row.at(it.value()).trimmed();
    };
    TermiusCsvHost host;
    host.rowIndex = rowIndex;
    host.address = value(QStringLiteral("address"));
    host.label = value(QStringLiteral("label"));
    if (host.label.isEmpty())
        host.label = host.address;
    host.user = value(QStringLiteral("user"));
    host.protocol = value(QStringLiteral("protocol")).toCaseFolded();
    if (host.protocol.isEmpty())
        host.protocol = QStringLiteral("ssh");
    host.group = value(QStringLiteral("group"));
    host.tags = value(QStringLiteral("tags"));
    host.password = value(QStringLiteral("password"));
    const auto portText = value(QStringLiteral("port"));
    host.port = host.protocol == QLatin1String("telnet") ? 23 : 22;
    if (!portText.isEmpty()) {
        bool valid = false;
        host.port = portText.toLongLong(&valid);
        if (!valid)
            return std::nullopt;
    }
    if (!validName(host.label) || !safeSshToken(host.address, 253) || host.address.contains(QLatin1Char('@'))
        || (host.protocol != QLatin1String("ssh") && host.protocol != QLatin1String("telnet")) || host.port < 1 || host.port > 65535
        || (!host.user.isEmpty() && !safeSshToken(host.user, 128)))
        return std::nullopt;
    return host;
}

QVariantList termiusHostChoices(const QByteArray &bytes)
{
    const auto document = parseTermiusCsv(bytes);
    if (!document)
        return {};
    QVariantList choices;
    for (qsizetype index = 0; index + 1 < document->rows.size(); ++index) {
        const auto host = termiusCsvHost(*document, index);
        if (!host)
            continue;
        const auto displayName = host->group.isEmpty() ? host->label : QStringLiteral("%1 / %2").arg(host->group, host->label);
        choices.append(QVariantMap{{QStringLiteral("id"), QStringLiteral("row:%1").arg(index)},
                                   {QStringLiteral("name"), displayName},
                                   {QStringLiteral("group"), host->group}});
    }
    return choices;
}

QVariantList openSshHostChoices(const QByteArray &bytes, const QString &sourcePath)
{
    const auto imports = parseOpenSshConfigImport(bytes, sourcePath);
    if (!imports)
        return {};
    QVariantList choices;
    choices.reserve(imports->size());
    for (const auto &host : *imports)
        choices.append(QVariantMap{{QStringLiteral("id"), host.alias}, {QStringLiteral("name"), host.alias}});
    return choices;
}

std::optional<OpenSshConfigImport> decodeOpenSshHostImport(const QByteArray &bytes, const QString &profileId, const QString &sourcePath)
{
    if (profileId.isEmpty())
        return std::nullopt;
    const auto imports = parseOpenSshConfigImport(bytes, sourcePath);
    if (!imports)
        return std::nullopt;
    const auto host = std::find_if(imports->cbegin(), imports->cend(), [&profileId](const OpenSshConfigImport &candidate) {
        return candidate.alias == profileId;
    });
    return host == imports->cend() ? std::nullopt : std::optional<OpenSshConfigImport>{*host};
}

QString openSshSourceRevision(const QByteArray &bytes, const QString &sourcePath)
{
    const auto imports = parseOpenSshConfigImport(bytes, sourcePath);
    return imports && !imports->isEmpty() ? imports->constFirst().sourceRevision : hash(bytes);
}

std::optional<Import> decodeTermiusCsvImport(const QByteArray &bytes, const QString &profileId)
{
    if (!profileId.startsWith(QStringLiteral("row:")))
        return std::nullopt;
    bool validIndex = false;
    const qsizetype rowIndex = profileId.sliced(4).toLongLong(&validIndex);
    if (!validIndex || rowIndex < 0)
        return std::nullopt;
    const auto document = parseTermiusCsv(bytes);
    if (!document)
        return std::nullopt;
    const auto host = termiusCsvHost(*document, rowIndex);
    if (!host)
        return std::nullopt;

    Import result;
    result.name = host->label;
    result.sourceFormat = QStringLiteral("Termius Host");
    result.hostDestination = host->user.isEmpty() ? host->address : host->user + QLatin1Char('@') + host->address;
    result.hostPort = static_cast<int>(host->port);
    result.hostProtocol = host->protocol;
    result.menuFolder = host->group;
    if (!result.menuFolder.isEmpty()) {
        while (result.menuFolder.startsWith(QLatin1Char('/')))
            result.menuFolder.remove(0, 1);
        while (result.menuFolder.endsWith(QLatin1Char('/')))
            result.menuFolder.chop(1);
        if (!validMenuFolderPath(result.menuFolder)) {
            result.menuFolder.clear();
            result.omittedFields.append(QStringLiteral("host group (folder path is not supported)"));
        }
    }
    result.hostGroup = result.menuFolder;
    const auto tags = parseTermiusTags(host->tags);
    result.hostTags = tags.values;
    result.hostTagsOmitted = tags.omitted;
    if (host->protocol == QLatin1String("ssh")) {
        result.launch.command = {QStringLiteral("ssh")};
        if (!host->user.isEmpty())
            result.launch.command << QStringLiteral("-l") << host->user;
        if (host->port != 22)
            result.launch.command << QStringLiteral("-p") << QString::number(host->port);
        result.launch.command.append(host->address);
    } else {
        result.launch.command = {QStringLiteral("telnet"), host->address};
        if (host->port != 23)
            result.launch.command.append(QString::number(host->port));
        if (!host->user.isEmpty())
            result.omittedFields.append(QStringLiteral("host username (Telnet username is negotiated after connection)"));
    }
    if (!host->tags.isEmpty())
        result.omittedFields.append(QStringLiteral("host tags (not represented by terminal presets; optionally preserved in a saved SSH connection)"));
    if (tags.omitted)
        result.omittedFields.append(QStringLiteral("some host tags (more than eight, duplicate, or unsupported labels)"));
    if (!host->password.isEmpty())
        result.omittedFields.append(QStringLiteral("password (credential values are never imported)"));
    if (document->columns.contains(QStringLiteral("password")) && host->password.isEmpty())
        result.omittedFields.append(QStringLiteral("password column (credential values are never imported)"));
    result.omittedFields.append(
        QStringLiteral("Termius keychain entries, known hosts, jump hosts, proxies, and reusable tunnels are not imported by this adapter"));
    if (document->columns.size() < document->rows.constFirst().size())
        result.omittedFields.append(QStringLiteral("additional CSV columns (not represented by terminal presets)"));
    result.omittedFields.removeDuplicates();
    if (!validateLaunchSettings(result.launch))
        return std::nullopt;
    return result;
}

std::optional<QVariantList> replaceProfileKeyboardMappings(const TerminalSettings &settings, const QString &presetName, const QJsonArray &replacement)
{
    QJsonParseError parseError;
    const auto document = QJsonDocument::fromJson(settings.profileKeyboardMappings().toUtf8(), &parseError);
    if (parseError.error != QJsonParseError::NoError || !document.isArray()) {
        return std::nullopt;
    }

    QVariantList mappings;
    const QString foldedName = presetName.toCaseFolded();
    for (const QJsonValue &value : document.array()) {
        if (!value.isObject()) {
            return std::nullopt;
        }
        const auto mapping = value.toObject().toVariantMap();
        if (mapping.value(QStringLiteral("presetName")).toString().toCaseFolded() != foldedName) {
            mappings.append(mapping);
        }
    }
    for (const QJsonValue &value : replacement) {
        if (!value.isObject()) {
            return std::nullopt;
        }
        auto mapping = value.toObject().toVariantMap();
        mapping.insert(QStringLiteral("presetName"), presetName);
        mappings.append(mapping);
    }

    QVariantList normalized;
    if (!TerminalSettings::normalizeProfileKeyboardMappings(mappings, normalized).isEmpty()) {
        return std::nullopt;
    }
    return normalized;
}

QByteArray portableWithProfileKeyboardMappings(const QByteArray &portableBytes, const QJsonArray &mappings)
{
    const auto document = QJsonDocument::fromJson(portableBytes);
    if (!document.isObject()) {
        return {};
    }
    auto object = document.object();
    object.insert(QStringLiteral("version"), 18);
    object.insert(QStringLiteral("profileKeyboardMappings"), mappings);
    return QJsonDocument(object).toJson(QJsonDocument::Indented);
}

QString windowsTerminalProfileId(const QJsonObject &profile, qsizetype index)
{
    const auto guid = profile.value(QStringLiteral("guid"));
    return guid.isString() && !guid.toString().trimmed().isEmpty()
        ? guid.toString().trimmed() : QStringLiteral("index:%1").arg(index);
}
QJsonObject windowsTerminalProfilesObject(const QByteArray &bytes)
{
    if (bytes.isEmpty() || bytes.size() > MaxImportBytes) return {};
    const auto document = parseJsonc(bytes);
    if (!document || !document->isObject()) return {};
    return document->object().value(QStringLiteral("profiles")).toObject();
}
QVariantList windowsTerminalProfileChoices(const QByteArray &bytes)
{
    const auto profiles = windowsTerminalProfilesObject(bytes);
    const auto list = profiles.value(QStringLiteral("list"));
    if (!list.isArray() || list.toArray().size() > 256) return {};
    QVariantList choices;
    const auto array = list.toArray();
    for (qsizetype index = 0; index < array.size(); ++index) {
        const auto profile = array.at(index).toObject();
        const auto name = profile.value(QStringLiteral("name"));
        if (!name.isString() || name.toString().trimmed().isEmpty()) continue;
        choices.append(QVariantMap{{QStringLiteral("id"), windowsTerminalProfileId(profile, index)},
                                   {QStringLiteral("name"), name.toString()},
                                   {QStringLiteral("source"), profile.value(QStringLiteral("source")).toString()}});
    }
    return choices;
}
QJsonObject mergedWindowsTerminalProfile(const QJsonObject &profiles, const QJsonObject &profile)
{
    auto merged = profiles.value(QStringLiteral("defaults")).toObject();
    for (auto it = profile.begin(); it != profile.end(); ++it) merged.insert(it.key(), it.value());
    const auto defaultFont = profiles.value(QStringLiteral("defaults")).toObject().value(QStringLiteral("font")).toObject();
    const auto profileFont = profile.value(QStringLiteral("font")).toObject();
    if (!defaultFont.isEmpty() && profile.value(QStringLiteral("font")).isObject()) {
        auto font = defaultFont;
        for (auto it = profileFont.begin(); it != profileFont.end(); ++it) font.insert(it.key(), it.value());
        merged.insert(QStringLiteral("font"), font);
    }
    const auto defaultUnfocused = profiles.value(QStringLiteral("defaults")).toObject().value(QStringLiteral("unfocusedAppearance")).toObject();
    const auto profileUnfocusedValue = profile.value(QStringLiteral("unfocusedAppearance"));
    const auto profileUnfocused = profile.value(QStringLiteral("unfocusedAppearance")).toObject();
    if (!defaultUnfocused.isEmpty() && (profileUnfocusedValue.isUndefined() || profileUnfocusedValue.isObject())) {
        auto unfocused = defaultUnfocused;
        for (auto it = profileUnfocused.begin(); it != profileUnfocused.end(); ++it)
            unfocused.insert(it.key(), it.value());
        merged.insert(QStringLiteral("unfocusedAppearance"), unfocused);
    }
    const auto defaultExperimental = profiles.value(QStringLiteral("defaults")).toObject().value(QStringLiteral("experimental")).toObject();
    const auto profileExperimentalValue = profile.value(QStringLiteral("experimental"));
    if (!defaultExperimental.isEmpty() && (profileExperimentalValue.isUndefined() || profileExperimentalValue.isObject())) {
        auto experimental = defaultExperimental;
        const auto profileExperimental = profileExperimentalValue.toObject();
        for (auto it = profileExperimental.begin(); it != profileExperimental.end(); ++it)
            experimental.insert(it.key(), it.value());
        merged.insert(QStringLiteral("experimental"), experimental);
    }
    return merged;
}
std::optional<QString> windowsTerminalHexColor(const QJsonValue &value)
{
    if (!value.isString())
        return std::nullopt;
    const auto text = value.toString();
    if ((text.size() != 4 && text.size() != 7) || !text.startsWith(QLatin1Char('#')))
        return std::nullopt;
    const QColor color{text};
    if (!color.isValid() || color.alpha() != 255)
        return std::nullopt;
    return text;
}
QVariantMap windowsTerminalScheme(const QByteArray &bytes, const QString &name, bool *defined = nullptr)
{
    const auto document = parseJsonc(bytes);
    if (!document || !document->isObject())
        return {};
    const auto schemes = document->object().value(QStringLiteral("schemes"));
    if (!schemes.isArray() || schemes.toArray().size() > 512)
        return {};
    QJsonObject match;
    qsizetype matches = 0;
    for (const auto &value : schemes.toArray()) {
        const auto scheme = value.toObject();
        if (scheme.value(QStringLiteral("name")).toString() != name)
            continue;
        match = scheme;
        ++matches;
    }
    if (defined)
        *defined = matches > 0;
    if (matches != 1)
        return {};
    const auto foreground = windowsTerminalHexColor(match.value(QStringLiteral("foreground")));
    const auto background = windowsTerminalHexColor(match.value(QStringLiteral("background")));
    if (!foreground || !background)
        return {};
    QStringList ansi;
    for (const auto &key : {QStringLiteral("black"),
                            QStringLiteral("red"),
                            QStringLiteral("green"),
                            QStringLiteral("yellow"),
                            QStringLiteral("blue"),
                            QStringLiteral("purple"),
                            QStringLiteral("cyan"),
                            QStringLiteral("white"),
                            QStringLiteral("brightBlack"),
                            QStringLiteral("brightRed"),
                            QStringLiteral("brightGreen"),
                            QStringLiteral("brightYellow"),
                            QStringLiteral("brightBlue"),
                            QStringLiteral("brightPurple"),
                            QStringLiteral("brightCyan"),
                            QStringLiteral("brightWhite")}) {
        const auto color = windowsTerminalHexColor(match.value(key));
        if (!color)
            return {};
        ansi.append(*color);
    }
    const auto selectionBackground = match.value(QStringLiteral("selectionBackground"));
    const auto cursorColor = match.value(QStringLiteral("cursorColor"));
    QVariantMap result{{QStringLiteral("name"), name},
                       {QStringLiteral("foreground"), *foreground},
                       {QStringLiteral("background"), *background},
                       {QStringLiteral("ansi"), ansi}};
    if (!selectionBackground.isUndefined()) {
        const auto color = windowsTerminalHexColor(selectionBackground);
        if (!color)
            return {};
        result.insert(QStringLiteral("selectionBackground"), *color);
    }
    if (!cursorColor.isUndefined()) {
        const auto color = windowsTerminalHexColor(cursorColor);
        if (!color)
            return {};
        result.insert(QStringLiteral("cursorColor"), *color);
    }
    return result;
}
std::optional<QStringList> splitWindowsCommandLine(QStringView commandLine)
{
    if (commandLine.size() > 65536)
        return std::nullopt;
    QStringList arguments;
    qsizetype position = 0;
    while (position < commandLine.size()) {
        while (position < commandLine.size() && commandLine.at(position).isSpace())
            ++position;
        if (position >= commandLine.size())
            break;
        QString argument;
        bool quoted = false;
        while (position < commandLine.size()) {
            if (!quoted && commandLine.at(position).isSpace())
                break;
            qsizetype backslashes = 0;
            while (position < commandLine.size() && commandLine.at(position) == QLatin1Char('\\')) {
                ++backslashes;
                ++position;
            }
            if (position < commandLine.size() && commandLine.at(position) == QLatin1Char('"')) {
                argument.append(QString(backslashes / 2, QLatin1Char('\\')));
                if (backslashes % 2) {
                    argument += QLatin1Char('"');
                    ++position;
                } else if (quoted && position + 1 < commandLine.size() && commandLine.at(position + 1) == QLatin1Char('"')) {
                    argument += QLatin1Char('"');
                    position += 2;
                } else {
                    quoted = !quoted;
                    ++position;
                }
            } else {
                argument.append(QString(backslashes, QLatin1Char('\\')));
                if (position < commandLine.size())
                    argument += commandLine.at(position++);
            }
        }
        if (quoted)
            return std::nullopt;
        arguments.append(argument);
        if (arguments.size() > 4096)
            return std::nullopt;
    }
    return arguments;
}
std::optional<Import> decodeWindowsTerminalProfile(const QByteArray &bytes, const QString &profileId, const QString &settingsPath = {})
{
    const auto profiles = windowsTerminalProfilesObject(bytes);
    const auto defaults = profiles.value(QStringLiteral("defaults"));
    const auto list = profiles.value(QStringLiteral("list"));
    if ((!defaults.isUndefined() && !defaults.isObject()) || !list.isArray() || list.toArray().size() > 256 || profileId.isEmpty())
        return std::nullopt;
    const auto array = list.toArray();
    QJsonObject raw;
    qsizetype matches = 0;
    for (qsizetype index = 0; index < array.size(); ++index) {
        const auto candidate = array.at(index).toObject();
        if (windowsTerminalProfileId(candidate, index) != profileId)
            continue;
        raw = candidate;
        ++matches;
    }
    if (matches != 1)
        return std::nullopt;
    {
        const auto profile = mergedWindowsTerminalProfile(profiles, raw);
        Import result;
        result.sourceFormat = QStringLiteral("Windows Terminal");
        result.profileId = profileId;
        result.intenseTextStyle = QStringLiteral("bright");
        result.cursorShape = QStringLiteral("bar");
        result.cursorHeight = 25;
        const auto document = parseJsonc(bytes);
        if (!document || !document->isObject())
            return std::nullopt;
        const auto rootExperimentalValue = document->object().value(QStringLiteral("experimental"));
        if (!rootExperimentalValue.isUndefined() && !rootExperimentalValue.isNull() && !rootExperimentalValue.isObject()) {
            result.omittedFields.append(QStringLiteral("experimental (unsupported root value)"));
        } else {
            const auto rootExperimental = rootExperimentalValue.toObject();
            const auto windowImageValue = rootExperimental.value(QStringLiteral("useBackgroundImageForWindow"));
            if (windowImageValue.isBool())
                result.profileBackgroundImageAcrossWindow = windowImageValue.toBool() ? 1 : 0;
            else if (!windowImageValue.isUndefined())
                result.omittedFields.append(QStringLiteral("experimental.useBackgroundImageForWindow (expected true or false)"));
            for (auto it = rootExperimental.begin(); it != rootExperimental.end(); ++it) {
                if (it.key() != QLatin1String("useBackgroundImageForWindow"))
                    result.omittedFields.append(QStringLiteral("experimental.%1").arg(it.key()));
            }
        }
        const auto tabWidthModeValue = document->object().value(QStringLiteral("tabWidthMode"));
        if (tabWidthModeValue.isString()) {
            const auto mode = tabWidthModeValue.toString();
            if (mode == QLatin1String("equal"))
                result.tabWidthMode = 0;
            else if (mode == QLatin1String("titleLength"))
                result.tabWidthMode = 1;
            else if (mode == QLatin1String("compact"))
                result.tabWidthMode = 2;
            else {
                result.tabWidthMode = -1;
                result.omittedFields.append(QStringLiteral("tabWidthMode (expected equal, titleLength, or compact)"));
            }
        } else if (!tabWidthModeValue.isUndefined()) {
            result.tabWidthMode = -1;
            result.omittedFields.append(QStringLiteral("tabWidthMode (expected equal, titleLength, or compact)"));
        }
        const auto newTabPositionValue = document->object().value(QStringLiteral("newTabPosition"));
        if (newTabPositionValue.isString()) {
            const auto position = newTabPositionValue.toString();
            if (position == QLatin1String("afterCurrentTab"))
                result.newTabPosition = 0;
            else if (position == QLatin1String("afterLastTab"))
                result.newTabPosition = 1;
            else {
                result.newTabPosition = -1;
                result.omittedFields.append(QStringLiteral("newTabPosition (expected afterCurrentTab or afterLastTab)"));
            }
        } else if (!newTabPositionValue.isUndefined()) {
            result.newTabPosition = -1;
            result.omittedFields.append(QStringLiteral("newTabPosition (expected afterCurrentTab or afterLastTab)"));
        }
        const auto showTabsInTitlebarValue = document->object().value(QStringLiteral("showTabsInTitlebar"));
        if (showTabsInTitlebarValue.isBool())
            result.showTabsInTitlebar = showTabsInTitlebarValue.toBool() ? 1 : 0;
        else if (!showTabsInTitlebarValue.isUndefined()) {
            result.showTabsInTitlebar = -1;
            result.omittedFields.append(QStringLiteral("showTabsInTitlebar (expected true or false)"));
        }
        const auto showTabsFullscreenValue = document->object().value(QStringLiteral("showTabsFullscreen"));
        if (showTabsFullscreenValue.isBool())
            result.showTabsFullscreen = showTabsFullscreenValue.toBool() ? 1 : 0;
        else if (!showTabsFullscreenValue.isUndefined()) {
            result.showTabsFullscreen = -1;
            result.omittedFields.append(QStringLiteral("showTabsFullscreen (expected true or false)"));
        }
        const auto showTerminalTitleInTitlebarValue = document->object().value(QStringLiteral("showTerminalTitleInTitlebar"));
        if (showTerminalTitleInTitlebarValue.isBool())
            result.showTerminalTitleInTitlebar = showTerminalTitleInTitlebarValue.toBool() ? 1 : 0;
        else if (!showTerminalTitleInTitlebarValue.isUndefined()) {
            result.showTerminalTitleInTitlebar = -1;
            result.omittedFields.append(QStringLiteral("showTerminalTitleInTitlebar (expected true or false)"));
        }
        const auto useAcrylicInTabRowValue = document->object().value(QStringLiteral("useAcrylicInTabRow"));
        if (useAcrylicInTabRowValue.isBool())
            result.useAcrylicInTabRow = useAcrylicInTabRowValue.toBool() ? 1 : 0;
        else if (!useAcrylicInTabRowValue.isUndefined()) {
            result.useAcrylicInTabRow = -1;
            result.omittedFields.append(QStringLiteral("useAcrylicInTabRow (expected true or false)"));
        }
        const auto alwaysShowTabsValue = document->object().value(QStringLiteral("alwaysShowTabs"));
        if (alwaysShowTabsValue.isBool())
            result.alwaysShowTabs = alwaysShowTabsValue.toBool() ? 1 : 0;
        else if (!alwaysShowTabsValue.isUndefined()) {
            result.alwaysShowTabs = -1;
            result.omittedFields.append(QStringLiteral("alwaysShowTabs (expected true or false)"));
        }
        const auto confirmCloseAllTabsValue = document->object().value(QStringLiteral("confirmCloseAllTabs"));
        if (confirmCloseAllTabsValue.isBool())
            result.confirmCloseAllTabs = confirmCloseAllTabsValue.toBool() ? 1 : 0;
        else if (!confirmCloseAllTabsValue.isUndefined()) {
            result.confirmCloseAllTabs = -1;
            result.omittedFields.append(QStringLiteral("confirmCloseAllTabs (expected true or false)"));
        }
        const auto alwaysOnTopValue = document->object().value(QStringLiteral("alwaysOnTop"));
        if (alwaysOnTopValue.isBool())
            result.alwaysOnTop = alwaysOnTopValue.toBool() ? 1 : 0;
        else if (!alwaysOnTopValue.isUndefined()) {
            result.alwaysOnTop = -1;
            result.omittedFields.append(QStringLiteral("alwaysOnTop (expected true or false)"));
        }
        const auto name = raw.value(QStringLiteral("name"));
        if (!name.isString())
            return std::nullopt;
        result.name = name.toString();
        if (!validName(result.name) || !WorkflowStore::validName(result.name) || result.name == TerminalPresets::builtinPresetName())
            return std::nullopt;
        const auto source = raw.value(QStringLiteral("source"));
        if (!source.isUndefined() && !source.isString())
            return std::nullopt;
        const auto commandLine = profile.value(QStringLiteral("commandline"));
        if (!commandLine.isUndefined() && !commandLine.isString())
            return std::nullopt;
        if (commandLine.isString()) {
            const auto parsed = splitWindowsCommandLine(commandLine.toString());
            if (!parsed)
                return std::nullopt;
            result.launch.command = *parsed;
        } else if (source.toString().isEmpty()) {
            // Windows Terminal's documented default for a profile without a command is cmd.exe.
            result.launch.command = {QStringLiteral("cmd.exe")};
        } else {
            result.omittedFields.append(QStringLiteral("source-managed command line"));
        }
        if (!source.toString().isEmpty())
            result.omittedFields.append(QStringLiteral("source"));

        const auto directory = profile.value(QStringLiteral("startingDirectory"));
        if (!directory.isUndefined() && !directory.isString() && !directory.isNull())
            return std::nullopt;
        result.sourceDirectory = directory.isString() ? directory.toString() : QString{};
        if (directory.isUndefined())
            result.omittedFields.append(QStringLiteral("startingDirectory (launch-context default)"));
        if (directory.isNull())
            result.omittedFields.append(QStringLiteral("startingDirectory (launch-dependent null)"));
        if (!result.sourceDirectory.isEmpty()) {
            QString portableDirectory = result.sourceDirectory;
#ifdef Q_OS_WIN
            if (portableDirectory.startsWith(QStringLiteral("%USERPROFILE%"), Qt::CaseInsensitive))
                portableDirectory.replace(0, QStringLiteral("%USERPROFILE%").size(), QDir::homePath());
#endif
            if (QDir::isAbsolutePath(portableDirectory)) {
                result.launch.directoryMode = LaunchSettings::DirectoryMode::Custom;
                result.launch.directory = QDir::cleanPath(portableDirectory);
            } else {
                result.omittedFields.append(QStringLiteral("startingDirectory (not a local absolute path)"));
            }
        }

        const auto environment = profile.value(QStringLiteral("environment"));
        if (!environment.isUndefined() && !environment.isObject())
            return std::nullopt;
        result.environmentCount = environment.toObject().size();
        if (result.environmentCount)
            result.omittedFields.append(QStringLiteral("environment (values are never imported)"));

        const auto defaultFontValue = defaults.toObject().value(QStringLiteral("font"));
        const auto profileFontValue = raw.value(QStringLiteral("font"));
        if ((!defaultFontValue.isUndefined() && !defaultFontValue.isObject() && !defaultFontValue.isNull())
            || (!profileFontValue.isUndefined() && !profileFontValue.isObject() && !profileFontValue.isNull()))
            return std::nullopt;
        const auto font = profile.value(QStringLiteral("font")).toObject();
        const auto fontFamily = font.value(QStringLiteral("face"));
        const auto fontSize = font.value(QStringLiteral("size"));
        const auto fontWeight = font.value(QStringLiteral("weight"));
        const auto legacyWeight = profile.value(QStringLiteral("fontWeight"));
        const auto legacyFamily = profile.value(QStringLiteral("fontFace"));
        const auto legacySize = profile.value(QStringLiteral("fontSize"));
        if ((!fontFamily.isUndefined() && !fontFamily.isString()) || (!fontSize.isUndefined() && !fontSize.isDouble())
            || (!legacyFamily.isUndefined() && !legacyFamily.isString()) || (!legacySize.isUndefined() && !legacySize.isDouble())
            || (!legacyWeight.isUndefined() && !legacyWeight.isString() && !legacyWeight.isDouble()))
            return std::nullopt;
        result.fontFamily = fontFamily.isString() ? fontFamily.toString() : legacyFamily.toString();
        result.fontPointSize = fontSize.isDouble() ? fontSize.toDouble() : legacySize.toDouble();
        const auto decodeFontWeight = [](const QJsonValue &value) -> std::optional<int> {
            if (value.isUndefined())
                return 0;
            if (value.isDouble()) {
                const double weight = value.toDouble();
                if (weight >= 1 && weight <= 1000 && std::floor(weight) == weight)
                    return static_cast<int>(weight);
                return {};
            }
            if (!value.isString())
                return {};
            const QMap<QString, int> weights{{QStringLiteral("thin"), 100}, {QStringLiteral("extra-light"), 200},
                                              {QStringLiteral("light"), 300}, {QStringLiteral("semi-light"), 350},
                                              {QStringLiteral("normal"), 400}, {QStringLiteral("medium"), 500},
                                              {QStringLiteral("semi-bold"), 600}, {QStringLiteral("bold"), 700},
                                              {QStringLiteral("extra-bold"), 800}, {QStringLiteral("black"), 900},
                                              {QStringLiteral("extra-black"), 950}};
            const auto it = weights.constFind(value.toString());
            return it == weights.cend() ? std::optional<int>{} : std::optional<int>{it.value()};
        };
        const auto decodedWeight = decodeFontWeight(fontWeight.isUndefined() ? legacyWeight : fontWeight);
        if (decodedWeight)
            result.fontWeight = *decodedWeight;
        else
            result.omittedFields.append(QStringLiteral("font.weight (unsupported value)"));
        const auto readOpenTypeMap = [&](const QJsonValue &value, const QString &field, bool integerValues) {
            QVariantMap map;
            if (value.isUndefined())
                return map;
            if (!value.isObject()) {
                result.omittedFields.append(field + QStringLiteral(" (unsupported value)"));
                return map;
            }
            const auto object = value.toObject();
            for (auto it = object.begin(); it != object.end(); ++it) {
                if (!it.value().isDouble()) {
                    result.omittedFields.append(field + QStringLiteral(" (unsupported value)"));
                    return QVariantMap{};
                }
                const double coordinate = it.value().toDouble();
                if (!std::isfinite(coordinate) || std::abs(coordinate) > 1000000
                    || (integerValues && (coordinate < 0 || coordinate > 4294967295.0 || std::floor(coordinate) != coordinate))) {
                    result.omittedFields.append(field + QStringLiteral(" (unsupported value)"));
                    return QVariantMap{};
                }
                map.insert(it.key(), coordinate);
            }
            if (!validOpenTypeMap(map, integerValues)) {
                result.omittedFields.append(field + QStringLiteral(" (unsupported value)"));
                return QVariantMap{};
            }
            return map;
        };
        result.fontFeatures = readOpenTypeMap(font.value(QStringLiteral("features")), QStringLiteral("font.features"), true);
        result.fontAxes = readOpenTypeMap(font.value(QStringLiteral("axes")), QStringLiteral("font.axes"), false);
        const auto opacity = profile.value(QStringLiteral("opacity"));
        const auto legacyOpacity = profile.value(QStringLiteral("acrylicOpacity"));
        if (!opacity.isUndefined()) {
            if (opacity.isDouble() && opacity.toDouble() >= 0 && opacity.toDouble() <= 100 && std::floor(opacity.toDouble()) == opacity.toDouble()) {
                result.backgroundOpacity = opacity.toDouble() / 100;
            } else {
                result.omittedFields.append(QStringLiteral("opacity (unsupported value)"));
            }
        } else if (!legacyOpacity.isUndefined()) {
            if (legacyOpacity.isDouble() && legacyOpacity.toDouble() >= 0 && legacyOpacity.toDouble() <= 1) {
                result.backgroundOpacity = legacyOpacity.toDouble();
            } else {
                result.omittedFields.append(QStringLiteral("acrylicOpacity (unsupported value)"));
            }
        }
        const auto acrylic = profile.value(QStringLiteral("useAcrylic"));
        if (!acrylic.isUndefined()) {
            if (acrylic.isBool())
                result.useAcrylic = acrylic.toBool() ? 1 : 0;
            else
                result.omittedFields.append(QStringLiteral("useAcrylic (unsupported value)"));
        }
        const auto experimentalValue = profile.value(QStringLiteral("experimental"));
        if (!experimentalValue.isUndefined() && !experimentalValue.isNull() && !experimentalValue.isObject())
            result.omittedFields.append(QStringLiteral("experimental (unsupported value)"));
        const auto experimental = experimentalValue.toObject();
        const auto retroEffect = experimental.value(QStringLiteral("retroTerminalEffect"));
        if (!retroEffect.isUndefined()) {
            if (retroEffect.isBool())
                result.retroTerminalEffect = retroEffect.toBool() ? 1 : 0;
            else
                result.omittedFields.append(QStringLiteral("experimental.retroTerminalEffect (expected true or false)"));
        }
        if (result.retroTerminalEffect == 1
            && (experimental.contains(QStringLiteral("pixelShaderPath")) || experimental.contains(QStringLiteral("pixelShaderImagePath")))) {
            result.retroTerminalEffect = -1;
            result.omittedFields.append(QStringLiteral("experimental.retroTerminalEffect (overridden by an unsupported pixel shader)"));
        }
        for (auto it = experimental.begin(); it != experimental.end(); ++it) {
            if (it.key() != QLatin1String("retroTerminalEffect"))
                result.omittedFields.append(QStringLiteral("experimental.%1").arg(it.key()));
        }
        const auto paddingValue = profile.value(QStringLiteral("padding"));
        if (!paddingValue.isUndefined()) {
            QString sourcePadding;
            if (paddingValue.isString())
                sourcePadding = paddingValue.toString();
            else if (paddingValue.isDouble() && std::floor(paddingValue.toDouble()) == paddingValue.toDouble())
                sourcePadding = QString::number(paddingValue.toInt());
            const auto normalized = normalizedPadding(sourcePadding);
            if (normalized)
                result.padding = *normalized;
            else
                result.omittedFields.append(QStringLiteral("padding (unsupported value)"));
        }
        const auto scrollbarState = profile.value(QStringLiteral("scrollbarState"));
        if (!scrollbarState.isUndefined()) {
            if (scrollbarState.isString() && (scrollbarState.toString() == QLatin1String("visible")
                                              || scrollbarState.toString() == QLatin1String("hidden")
                                              || scrollbarState.toString() == QLatin1String("always")))
                result.scrollbarState = scrollbarState.toString();
            else
                result.omittedFields.append(QStringLiteral("scrollbarState (unsupported value)"));
        }
        const auto intenseTextStyle = profile.value(QStringLiteral("intenseTextStyle"));
        if (!intenseTextStyle.isUndefined()) {
            const QString style{intenseTextStyle.toString()};
            if (intenseTextStyle.isString() && (style == QLatin1String("none") || style == QLatin1String("bold")
                                                || style == QLatin1String("bright") || style == QLatin1String("all")))
                result.intenseTextStyle = style;
            else
                result.omittedFields.append(QStringLiteral("intenseTextStyle (unsupported value; Windows Terminal default bright used)"));
        }
        const auto cursorShape = profile.value(QStringLiteral("cursorShape"));
        if (!cursorShape.isUndefined()) {
            const QString shape{cursorShape.toString()};
            if (cursorShape.isString() && validWindowsTerminalCursorShape(shape) && !shape.isEmpty())
                result.cursorShape = shape;
            else
                result.omittedFields.append(QStringLiteral("cursorShape (unsupported value; Windows Terminal default bar used)"));
        }
        const auto cursorHeight = profile.value(QStringLiteral("cursorHeight"));
        if (!cursorHeight.isUndefined()) {
            const double height = cursorHeight.toDouble();
            if (cursorHeight.isDouble() && height >= 1 && height <= 100 && std::floor(height) == height)
                result.cursorHeight = static_cast<int>(height);
            else
                result.omittedFields.append(QStringLiteral("cursorHeight (unsupported value; Windows Terminal default used)"));
        }
        const auto tabColor = profile.value(QStringLiteral("tabColor"));
        if (!tabColor.isUndefined()) {
            const QString color = tabColor.toString();
            if (tabColor.isString() && validWindowsTerminalTabColor(color))
                result.tabColor = color;
            else
                result.omittedFields.append(QStringLiteral("tabColor (expected a #rgb or #rrggbb color)"));
        }
        const auto tabTitle = profile.value(QStringLiteral("tabTitle"));
        if (!tabTitle.isUndefined()) {
            if (tabTitle.isString() && validWindowsTerminalTabTitle(tabTitle.toString()))
                result.tabTitle = tabTitle.toString();
            else
                result.omittedFields.append(QStringLiteral("tabTitle (expected a title of at most 128 characters)"));
        }
        const auto suppressApplicationTitle = profile.value(QStringLiteral("suppressApplicationTitle"));
        if (!suppressApplicationTitle.isUndefined()) {
            if (suppressApplicationTitle.isBool())
                result.suppressApplicationTitle = suppressApplicationTitle.toBool();
            else
                result.omittedFields.append(QStringLiteral("suppressApplicationTitle (expected true or false)"));
        }
        const auto hidden = profile.value(QStringLiteral("hidden"));
        if (!hidden.isUndefined()) {
            if (hidden.isBool())
                result.hidden = hidden.toBool();
            else
                result.omittedFields.append(QStringLiteral("hidden (expected true or false)"));
        }
        const auto icon = profile.value(QStringLiteral("icon"));
        if (!icon.isUndefined()) {
            if (!icon.isString() || !validWindowsTerminalIcon(icon.toString())) {
                result.omittedFields.append(QStringLiteral("icon (expected an emoji or a local image path)"));
            } else if (!windowsTerminalIconUsesImage(icon.toString())) {
                result.icon = icon.toString();
            } else {
                const QString source{icon.toString()};
                const QUrl iconUrl{source};
                const bool windowsAbsolute{source.size() > 2 && source.at(1) == QLatin1Char(':')
                                           && (source.at(2) == QLatin1Char('\\') || source.at(2) == QLatin1Char('/'))};
                if (iconUrl.scheme() == QLatin1String("ms-appdata")) {
                    if (const auto resolved = resolveWindowsTerminalAppDataImage(source, settingsPath))
                        result.icon = *resolved;
                    else
                        result.omittedFields.append(QStringLiteral("icon (ms-appdata image is missing beside settings.json)"));
                } else if (iconUrl.isLocalFile()) {
                    result.icon = iconUrl.toLocalFile();
                } else if (windowsAbsolute || QDir::isAbsolutePath(source)) {
                    result.icon = source;
                } else if (!iconUrl.scheme().isEmpty()) {
                    result.omittedFields.append(QStringLiteral("icon (only local images and emoji are supported)"));
                } else if (!settingsPath.isEmpty()) {
                    result.icon = QFileInfo(QDir(QFileInfo(settingsPath).absolutePath()).filePath(source)).absoluteFilePath();
                } else {
                    result.omittedFields.append(QStringLiteral("icon (relative image path has no settings file base)"));
                }
            }
        }
        const auto backgroundImage = profile.value(QStringLiteral("backgroundImage"));
        if (!backgroundImage.isUndefined()) {
            if (!backgroundImage.isString()) {
                result.omittedFields.append(QStringLiteral("backgroundImage (unsupported value)"));
            } else {
                QString source{backgroundImage.toString()};
                const QUrl imageUrl{source};
                const bool windowsAbsolute{source.size() > 2 && source.at(1) == QLatin1Char(':')
                                           && (source.at(2) == QLatin1Char('\\') || source.at(2) == QLatin1Char('/'))};
                if (source == QLatin1String("desktopWallpaper")) {
                    result.backgroundImage.source = source;
                } else if (imageUrl.scheme() == QLatin1String("ms-appdata")) {
                    if (const auto resolved = resolveWindowsTerminalAppDataImage(source, settingsPath))
                        result.backgroundImage.source = *resolved;
                    else
                        result.omittedFields.append(QStringLiteral("backgroundImage (ms-appdata image is missing beside settings.json)"));
                } else if (imageUrl.isLocalFile()) {
                    result.backgroundImage.source = imageUrl.toLocalFile();
                } else if (windowsAbsolute || QDir::isAbsolutePath(source)) {
                    result.backgroundImage.source = source;
                } else if (!imageUrl.scheme().isEmpty()) {
                    result.omittedFields.append(QStringLiteral("backgroundImage (only local image paths are supported)"));
                } else if (!settingsPath.isEmpty()) {
                    result.backgroundImage.source = QFileInfo(QDir(QFileInfo(settingsPath).absolutePath()).filePath(source)).absoluteFilePath();
                } else {
                    result.omittedFields.append(QStringLiteral("backgroundImage (relative source path has no settings file base)"));
                }
            }
        }
        const auto backgroundImageOpacity = profile.value(QStringLiteral("backgroundImageOpacity"));
        if (!backgroundImageOpacity.isUndefined()) {
            if (backgroundImageOpacity.isDouble() && backgroundImageOpacity.toDouble() >= 0 && backgroundImageOpacity.toDouble() <= 1)
                result.backgroundImage.opacity = backgroundImageOpacity.toDouble();
            else
                result.omittedFields.append(QStringLiteral("backgroundImageOpacity (unsupported value)"));
        }
        const auto backgroundImageAlignment = profile.value(QStringLiteral("backgroundImageAlignment"));
        if (!backgroundImageAlignment.isUndefined()) {
            const QString alignment{backgroundImageAlignment.toString()};
            if (backgroundImageAlignment.isString() && validBackgroundImage(TerminalBackgroundImage{QString{}, 1, alignment, QStringLiteral("uniformToFill")}))
                result.backgroundImage.alignment = alignment;
            else
                result.omittedFields.append(QStringLiteral("backgroundImageAlignment (unsupported value)"));
        }
        const auto backgroundImageStretchMode = profile.value(QStringLiteral("backgroundImageStretchMode"));
        if (!backgroundImageStretchMode.isUndefined()) {
            const QString mode{backgroundImageStretchMode.toString()};
            if (backgroundImageStretchMode.isString() && validBackgroundImage(TerminalBackgroundImage{QString{}, 1, QStringLiteral("center"), mode}))
                result.backgroundImage.stretchMode = mode;
            else
                result.omittedFields.append(QStringLiteral("backgroundImageStretchMode (unsupported value)"));
        }
        if (!validAppearance({}, result.fontFamily, result.fontPointSize, -1, {}, {}, {}, {}, {}, result.fontWeight, result.fontFeatures, result.fontAxes)) {
            result.fontFamily.clear();
            result.fontPointSize = 0;
            result.fontWeight = 0;
            result.fontFeatures.clear();
            result.fontAxes.clear();
            result.omittedFields.append(QStringLiteral("font settings (unsupported values)"));
        }

        const auto readScheme = [&](const QJsonValue &value, const QString &baseRole, const QString &field) {
            const auto save = [&](const QString &role, const QString &sourceName, const QString &sourceField) {
                bool defined = false;
                const auto palette = windowsTerminalScheme(bytes, sourceName, &defined);
                if (palette.isEmpty()) {
                    if (!defined && !sourceName.trimmed().isEmpty())
                        result.windowsTerminalSchemeNames.insert(role, sourceName);
                    result.omittedFields.append(
                        QStringLiteral("%1 (%2 is not defined as a complete scheme in this settings file)").arg(sourceField, sourceName));
                } else {
                    result.windowsTerminalPalettes.insert(role, palette);
                }
            };
            if (value.isString()) {
                save(baseRole.isEmpty() ? QStringLiteral("default") : baseRole, value.toString(), field);
                return true;
            }
            if (!value.isObject())
                return false;
            const auto schemes = value.toObject();
            for (const auto &mode : {QStringLiteral("light"), QStringLiteral("dark")}) {
                const auto entry = schemes.value(mode);
                if (entry.isUndefined())
                    continue;
                if (!entry.isString())
                    return false;
                const auto suffix = mode == QLatin1String("light") ? QStringLiteral("Light") : QStringLiteral("Dark");
                const auto role = baseRole.isEmpty() ? mode : baseRole + suffix;
                save(role, entry.toString(), field + QLatin1Char('.') + mode);
            }
            return !schemes.isEmpty();
        };
        const auto colorScheme = profile.value(QStringLiteral("colorScheme"));
        if (!colorScheme.isUndefined() && !readScheme(colorScheme, {}, QStringLiteral("colorScheme")))
            return std::nullopt;
        if (colorScheme.isUndefined())
            result.windowsTerminalSchemeNames.insert(QStringLiteral("default"), QStringLiteral("Campbell"));

        const auto readColorOverrides = [&](const QJsonObject &object, const QString &prefix) {
            QVariantMap values;
            for (const auto &key :
                 {QStringLiteral("foreground"), QStringLiteral("background"), QStringLiteral("selectionBackground"), QStringLiteral("cursorColor")}) {
                if (!object.contains(key))
                    continue;
                const auto color = windowsTerminalHexColor(object.value(key));
                if (color)
                    values.insert(key, *color);
                else
                    result.omittedFields.append(prefix + key + QStringLiteral(" (unsupported color value)"));
            }
            return values;
        };
        const auto mergeColors = [](QVariantMap base, const QVariantMap &overrides) {
            for (auto it = overrides.cbegin(); it != overrides.cend(); ++it)
                base.insert(it.key(), it.value());
            return base;
        };
        const auto decoratePalette = [&](const QString &role, const QVariantMap &overrides, const QString &suffix) {
            if (overrides.isEmpty())
                return;
            if (result.windowsTerminalPalettes.contains(role)) {
                auto palette = result.windowsTerminalPalettes.value(role).toMap();
                palette = mergeColors(std::move(palette), overrides);
                if (!suffix.isEmpty())
                    palette.insert(QStringLiteral("name"), QStringLiteral("%1%2").arg(palette.value(QStringLiteral("name")).toString(), suffix));
                result.windowsTerminalPalettes.insert(role, palette);
                result.windowsTerminalPaletteOverrides.insert(role, overrides);
            } else if (result.windowsTerminalSchemeNames.contains(role)) {
                result.windowsTerminalPaletteOverrides.insert(role, overrides);
            }
        };
        const auto directColors = readColorOverrides(profile, {});
        for (const auto &role : {QStringLiteral("default"), QStringLiteral("light"), QStringLiteral("dark")}) {
            if (result.windowsTerminalPalettes.contains(role) || result.windowsTerminalSchemeNames.contains(role))
                decoratePalette(role, directColors, QStringLiteral(" · %1 overrides").arg(result.name));
        }
        const bool hasFocusedPalette = result.windowsTerminalPalettes.contains(QStringLiteral("default"))
            || result.windowsTerminalPalettes.contains(QStringLiteral("light")) || result.windowsTerminalPalettes.contains(QStringLiteral("dark"))
            || result.windowsTerminalSchemeNames.contains(QStringLiteral("default")) || result.windowsTerminalSchemeNames.contains(QStringLiteral("light"))
            || result.windowsTerminalSchemeNames.contains(QStringLiteral("dark"));
        if (!directColors.isEmpty() && !hasFocusedPalette) {
            for (auto it = directColors.cbegin(); it != directColors.cend(); ++it)
                result.omittedFields.append(it.key() + QStringLiteral(" (no complete source palette to override)"));
        }

        const auto unfocusedValue = profile.value(QStringLiteral("unfocusedAppearance"));
        if (!unfocusedValue.isUndefined() && !unfocusedValue.isNull() && !unfocusedValue.isObject())
            result.omittedFields.append(QStringLiteral("unfocusedAppearance (unsupported value)"));
        const auto unfocused = unfocusedValue.toObject();
        if (!unfocused.isEmpty()) {
            const auto unfocusedAcrylic = unfocused.value(QStringLiteral("useAcrylic"));
            if (!unfocusedAcrylic.isUndefined()) {
                if (unfocusedAcrylic.isBool())
                    result.unfocusedUseAcrylic = unfocusedAcrylic.toBool() ? 1 : 0;
                else
                    result.omittedFields.append(QStringLiteral("unfocusedAppearance.useAcrylic (unsupported value)"));
            }
            const auto unfocusedExperimentalValue = unfocused.value(QStringLiteral("experimental"));
            if (!unfocusedExperimentalValue.isUndefined() && !unfocusedExperimentalValue.isNull() && !unfocusedExperimentalValue.isObject())
                result.omittedFields.append(QStringLiteral("unfocusedAppearance.experimental (unsupported value)"));
            const auto unfocusedExperimental = unfocusedExperimentalValue.toObject();
            const auto unfocusedRetroEffect = unfocusedExperimental.value(QStringLiteral("retroTerminalEffect"));
            if (!unfocusedRetroEffect.isUndefined()) {
                if (unfocusedRetroEffect.isBool())
                    result.unfocusedRetroTerminalEffect = unfocusedRetroEffect.toBool() ? 1 : 0;
                else
                    result.omittedFields.append(QStringLiteral("unfocusedAppearance.experimental.retroTerminalEffect (expected true or false)"));
            }
            if (result.unfocusedRetroTerminalEffect == 1
                && (unfocusedExperimental.contains(QStringLiteral("pixelShaderPath"))
                    || unfocusedExperimental.contains(QStringLiteral("pixelShaderImagePath")))) {
                result.unfocusedRetroTerminalEffect = -1;
                result.omittedFields.append(QStringLiteral("unfocusedAppearance.experimental.retroTerminalEffect (overridden by an unsupported pixel shader)"));
            }
            for (auto it = unfocusedExperimental.begin(); it != unfocusedExperimental.end(); ++it) {
                if (it.key() != QLatin1String("retroTerminalEffect"))
                    result.omittedFields.append(QStringLiteral("unfocusedAppearance.experimental.%1").arg(it.key()));
            }
            const auto unfocusedCursorShape = unfocused.value(QStringLiteral("cursorShape"));
            if (!unfocusedCursorShape.isUndefined()) {
                const QString shape{unfocusedCursorShape.toString()};
                if (unfocusedCursorShape.isString() && validWindowsTerminalCursorShape(shape) && !shape.isEmpty())
                    result.unfocusedCursorShape = shape;
                else
                    result.omittedFields.append(QStringLiteral("unfocusedAppearance.cursorShape (unsupported value)"));
            }
            const auto unfocusedCursorHeight = unfocused.value(QStringLiteral("cursorHeight"));
            if (!unfocusedCursorHeight.isUndefined()) {
                const double height = unfocusedCursorHeight.toDouble();
                if (unfocusedCursorHeight.isDouble() && height >= 1 && height <= 100 && std::floor(height) == height)
                    result.unfocusedCursorHeight = static_cast<int>(height);
                else
                    result.omittedFields.append(QStringLiteral("unfocusedAppearance.cursorHeight (unsupported value)"));
            }
            const auto unfocusedOpacity = unfocused.value(QStringLiteral("opacity"));
            if (!unfocusedOpacity.isUndefined()) {
                if (unfocusedOpacity.isDouble() && unfocusedOpacity.toDouble() >= 0 && unfocusedOpacity.toDouble() <= 100
                    && std::floor(unfocusedOpacity.toDouble()) == unfocusedOpacity.toDouble())
                    result.unfocusedBackgroundOpacity = unfocusedOpacity.toDouble() / 100;
                else
                    result.omittedFields.append(QStringLiteral("unfocusedAppearance.opacity (unsupported value)"));
            }
            [&]() {
                TerminalBackgroundImage image{result.backgroundImage};
                bool hasOverride = false;
                const auto sourceValue = unfocused.value(QStringLiteral("backgroundImage"));
                if (!sourceValue.isUndefined()) {
                    hasOverride = true;
                    if (!sourceValue.isString()) {
                        result.omittedFields.append(QStringLiteral("unfocusedAppearance.backgroundImage (unsupported value)"));
                    } else {
                        const QString source{sourceValue.toString()};
                        const QUrl sourceUrl{source};
                        const bool windowsAbsolute = source.size() > 2 && source.at(1) == QLatin1Char(':')
                            && (source.at(2) == QLatin1Char('/') || source.at(2) == QLatin1Char('\\'));
                        if (source == QLatin1String("desktopWallpaper")) {
                            image.source = source;
                        } else if (sourceUrl.scheme() == QLatin1String("ms-appdata")) {
                            if (const auto resolved = resolveWindowsTerminalAppDataImage(source, settingsPath))
                                image.source = *resolved;
                            else {
                                hasOverride = false;
                                result.omittedFields.append(QStringLiteral("unfocusedAppearance.backgroundImage (ms-appdata image is missing beside settings.json)"));
                            }
                        } else if (sourceUrl.isLocalFile()) {
                            image.source = sourceUrl.toLocalFile();
                        } else if (windowsAbsolute || QDir::isAbsolutePath(source)) {
                            image.source = source;
                        } else if (!sourceUrl.scheme().isEmpty()) {
                            hasOverride = false;
                            result.omittedFields.append(QStringLiteral("unfocusedAppearance.backgroundImage (only local image paths are supported)"));
                        } else if (!settingsPath.isEmpty()) {
                            image.source = QFileInfo(QDir(QFileInfo(settingsPath).absolutePath()).filePath(source)).absoluteFilePath();
                        } else {
                            hasOverride = false;
                            result.omittedFields.append(QStringLiteral("unfocusedAppearance.backgroundImage (relative source path has no settings file base)"));
                        }
                    }
                }
                const auto opacity = unfocused.value(QStringLiteral("backgroundImageOpacity"));
                if (!opacity.isUndefined()) {
                    if (opacity.isDouble() && opacity.toDouble() >= 0 && opacity.toDouble() <= 1) {
                        image.opacity = opacity.toDouble();
                        hasOverride = true;
                    } else {
                        result.omittedFields.append(QStringLiteral("unfocusedAppearance.backgroundImageOpacity (unsupported value)"));
                    }
                }
                const auto alignment = unfocused.value(QStringLiteral("backgroundImageAlignment"));
                if (!alignment.isUndefined()) {
                    const QString value{alignment.toString()};
                    if (alignment.isString() && validBackgroundImage(TerminalBackgroundImage{QString{}, 1, value, QStringLiteral("uniformToFill")})) {
                        image.alignment = value;
                        hasOverride = true;
                    } else {
                        result.omittedFields.append(QStringLiteral("unfocusedAppearance.backgroundImageAlignment (unsupported value)"));
                    }
                }
                const auto stretchMode = unfocused.value(QStringLiteral("backgroundImageStretchMode"));
                if (!stretchMode.isUndefined()) {
                    const QString value{stretchMode.toString()};
                    if (stretchMode.isString() && validBackgroundImage(TerminalBackgroundImage{QString{}, 1, QStringLiteral("center"), value})) {
                        image.stretchMode = value;
                        hasOverride = true;
                    } else {
                        result.omittedFields.append(QStringLiteral("unfocusedAppearance.backgroundImageStretchMode (unsupported value)"));
                    }
                }
                result.unfocusedBackgroundImageOverride = hasOverride;
                result.unfocusedBackgroundImage = image;
            }();
            const auto unfocusedScheme = unfocused.value(QStringLiteral("colorScheme"));
            const auto unfocusedColors = readColorOverrides(unfocused, QStringLiteral("unfocusedAppearance."));
            const bool needsUnfocusedPalette = !unfocusedScheme.isUndefined() || !unfocusedColors.isEmpty();
            if (needsUnfocusedPalette) {
                if (!unfocusedScheme.isUndefined()) {
                    if (!readScheme(unfocusedScheme, QStringLiteral("unfocused"), QStringLiteral("unfocusedAppearance.colorScheme")))
                        return std::nullopt;
                } else {
                    for (const auto &[focused, target] : {std::pair{QStringLiteral("default"), QStringLiteral("unfocused")},
                                                          std::pair{QStringLiteral("light"), QStringLiteral("unfocusedLight")},
                                                          std::pair{QStringLiteral("dark"), QStringLiteral("unfocusedDark")}}) {
                        if (result.windowsTerminalPalettes.contains(focused)) {
                            auto palette = result.windowsTerminalPalettes.value(focused).toMap();
                            palette.insert(QStringLiteral("name"), QStringLiteral("%1 · unfocused").arg(palette.value(QStringLiteral("name")).toString()));
                            result.windowsTerminalPalettes.insert(target, palette);
                        } else if (result.windowsTerminalSchemeNames.contains(focused)) {
                            result.windowsTerminalSchemeNames.insert(target, result.windowsTerminalSchemeNames.value(focused));
                        }
                    }
                    const bool hasBase = result.windowsTerminalPalettes.contains(QStringLiteral("unfocused"))
                        || result.windowsTerminalPalettes.contains(QStringLiteral("unfocusedLight"))
                        || result.windowsTerminalPalettes.contains(QStringLiteral("unfocusedDark"))
                        || result.windowsTerminalSchemeNames.contains(QStringLiteral("unfocused"))
                        || result.windowsTerminalSchemeNames.contains(QStringLiteral("unfocusedLight"))
                        || result.windowsTerminalSchemeNames.contains(QStringLiteral("unfocusedDark"));
                    if (!hasBase)
                        result.windowsTerminalSchemeNames.insert(QStringLiteral("unfocused"), QStringLiteral("Campbell"));
                }
                const auto combined = mergeColors(directColors, unfocusedColors);
                for (const auto &role : {QStringLiteral("unfocused"), QStringLiteral("unfocusedLight"), QStringLiteral("unfocusedDark")})
                    decoratePalette(role, combined, QStringLiteral(" · unfocused overrides"));
                const bool hasUnfocusedPalette = result.windowsTerminalPalettes.contains(QStringLiteral("unfocused"))
                    || result.windowsTerminalPalettes.contains(QStringLiteral("unfocusedLight"))
                    || result.windowsTerminalPalettes.contains(QStringLiteral("unfocusedDark"))
                    || result.windowsTerminalSchemeNames.contains(QStringLiteral("unfocused"))
                    || result.windowsTerminalSchemeNames.contains(QStringLiteral("unfocusedLight"))
                    || result.windowsTerminalSchemeNames.contains(QStringLiteral("unfocusedDark"));
                if (!combined.isEmpty() && !hasUnfocusedPalette) {
                    for (auto it = combined.cbegin(); it != combined.cend(); ++it)
                        result.omittedFields.append(QStringLiteral("unfocusedAppearance.%1 (no complete source palette to override)").arg(it.key()));
                }
            }
            for (auto it = unfocused.begin(); it != unfocused.end(); ++it) {
                if (it.key() != QLatin1String("colorScheme") && it.key() != QLatin1String("foreground") && it.key() != QLatin1String("background")
                    && it.key() != QLatin1String("selectionBackground") && it.key() != QLatin1String("cursorColor"))
                    if (it.key() != QLatin1String("opacity") && it.key() != QLatin1String("useAcrylic") && it.key() != QLatin1String("experimental")
                        && it.key() != QLatin1String("cursorShape")
                        && it.key() != QLatin1String("cursorHeight") && it.key() != QLatin1String("backgroundImage")
                        && it.key() != QLatin1String("backgroundImageOpacity") && it.key() != QLatin1String("backgroundImageAlignment")
                        && it.key() != QLatin1String("backgroundImageStretchMode"))
                        result.omittedFields.append(QStringLiteral("unfocusedAppearance.%1").arg(it.key()));
            }
        }
        const auto nestedFont = profile.value(QStringLiteral("font")).toObject();
        for (auto it = nestedFont.begin(); it != nestedFont.end(); ++it) {
            if (it.key() != QLatin1String("face") && it.key() != QLatin1String("size") && it.key() != QLatin1String("weight")
                && it.key() != QLatin1String("features") && it.key() != QLatin1String("axes"))
                result.omittedFields.append(QStringLiteral("font.%1").arg(it.key()));
        }
        const QSet<QString> recognized{QStringLiteral("guid"),
                                       QStringLiteral("name"),
                                       QStringLiteral("source"),
                                       QStringLiteral("commandline"),
                                       QStringLiteral("startingDirectory"),
                                       QStringLiteral("font"),
                                       QStringLiteral("fontFace"),
                                       QStringLiteral("fontSize"),
                                       QStringLiteral("fontWeight"),
                                       QStringLiteral("intenseTextStyle"),
                                       QStringLiteral("cursorShape"),
                                       QStringLiteral("cursorHeight"),
                                       QStringLiteral("tabColor"),
                                       QStringLiteral("padding"),
                                       QStringLiteral("scrollbarState"),
                                       QStringLiteral("backgroundImage"),
                                       QStringLiteral("backgroundImageOpacity"),
                                       QStringLiteral("backgroundImageAlignment"),
                                       QStringLiteral("backgroundImageStretchMode"),
                                       QStringLiteral("colorScheme"),
                                       QStringLiteral("foreground"),
                                       QStringLiteral("background"),
                                       QStringLiteral("selectionBackground"),
                                       QStringLiteral("cursorColor"),
                                       QStringLiteral("unfocusedAppearance"),
                                       QStringLiteral("opacity"),
                                       QStringLiteral("acrylicOpacity"),
                                       QStringLiteral("useAcrylic"),
                                       QStringLiteral("experimental"),
                                       QStringLiteral("environment"),
                                       QStringLiteral("icon"),
                                       QStringLiteral("tabTitle"),
                                       QStringLiteral("suppressApplicationTitle"),
                                       QStringLiteral("hidden")};
        for (auto it = profile.begin(); it != profile.end(); ++it) {
            if (!recognized.contains(it.key()))
                result.omittedFields.append(it.key());
        }
        result.omittedFields.removeDuplicates();
        std::sort(result.omittedFields.begin(), result.omittedFields.end());
        if (!validateLaunchSettings(result.launch))
            return std::nullopt;
        return result;
    }
}
std::optional<Import> decodeKittyImport(const QByteArray &bytes, const QString &sourcePath)
{
    if (bytes.isEmpty() || bytes.size() > MaxImportBytes)
        return std::nullopt;
    const QString text{QString::fromUtf8(bytes)};
    if (text.toUtf8() != bytes)
        return std::nullopt;

    QStringList lines;
    QString continuedLine;
    bool hasContinuedLine = false;
    qsizetype physicalLineCount = 0;
    for (const QString &rawLine : text.split(QLatin1Char('\n'))) {
        const QString trimmed{rawLine.trimmed()};
        if (trimmed.isEmpty() || trimmed.startsWith(QLatin1Char('#')))
            continue;
        qsizetype firstNonWhitespace = 0;
        while (firstNonWhitespace < rawLine.size() && rawLine.at(firstNonWhitespace).isSpace())
            ++firstNonWhitespace;
        if (hasContinuedLine && firstNonWhitespace < rawLine.size() && rawLine.at(firstNonWhitespace) == QLatin1Char('\\')) {
            continuedLine.append(rawLine.sliced(firstNonWhitespace + 1));
        } else {
            if (hasContinuedLine)
                lines.append(continuedLine);
            continuedLine = rawLine.sliced(firstNonWhitespace);
            hasContinuedLine = true;
        }
        if (++physicalLineCount > 8192)
            return std::nullopt;
    }
    if (hasContinuedLine)
        lines.append(continuedLine);

    QMap<QString, QString> options;
    QStringList mapDirectives;
    int environmentCount = 0;
    for (const QString &line : std::as_const(lines)) {
        qsizetype separator = 0;
        while (separator < line.size() && !line.at(separator).isSpace())
            ++separator;
        const QString key{line.first(separator).toLower()};
        const QString value{separator < line.size() ? line.sliced(separator).trimmed() : QString{}};
        if (key == QLatin1String("map")) {
            if (!value.isEmpty())
                mapDirectives.append(value);
            continue;
        }
        if (!key.isEmpty()) {
            options.insert(key, value);
            if (key == QLatin1String("env"))
                ++environmentCount;
        }
    }

    static const QSet<QString> supported{
        QStringLiteral("shell"), QStringLiteral("font_family"), QStringLiteral("font_size"),
        QStringLiteral("background_opacity"), QStringLiteral("window_padding_width"), QStringLiteral("cursor_shape"), QStringLiteral("scrollbar"),
        QStringLiteral("foreground"), QStringLiteral("background"), QStringLiteral("selection_foreground"),
        QStringLiteral("selection_background"), QStringLiteral("cursor"), QStringLiteral("cursor_text_color"),
    };
    static const QSet<QString> recognizedKittyOnly{
        QStringLiteral("include"), QStringLiteral("globinclude"), QStringLiteral("envinclude"),
        QStringLiteral("geninclude"), QStringLiteral("env"), QStringLiteral("map_timeout"),
        QStringLiteral("clear_all_shortcuts"),
    };
    bool hasKittySetting = !mapDirectives.isEmpty();
    for (auto it = options.cbegin(); it != options.cend(); ++it) {
        if (supported.contains(it.key()) || recognizedKittyOnly.contains(it.key())
            || QRegularExpression(QStringLiteral("^color[0-9]{1,3}$")).match(it.key()).hasMatch()) {
            hasKittySetting = true;
            break;
        }
    }
    const QFileInfo sourceInfo{sourcePath};
    if (!hasKittySetting && sourceInfo.fileName().compare(QLatin1String("kitty.conf"), Qt::CaseInsensitive) != 0)
        return std::nullopt;

    Import result;
    result.sourceFormat = QStringLiteral("kitty");
    result.environmentCount = environmentCount;
    const QString baseName{sourceInfo.completeBaseName()};
    result.name = (baseName.isEmpty() || baseName.compare(QLatin1String("kitty"), Qt::CaseInsensitive) == 0)
        ? QStringLiteral("Kitty Profile")
        : QStringLiteral("Kitty: %1").arg(baseName).left(80).trimmed();
    if (!validName(result.name) || !WorkflowStore::validName(result.name) || result.name == TerminalPresets::builtinPresetName())
        return std::nullopt;

    const auto omit = [&result](const QString &field) { result.omittedFields.append(field); };
    const auto kittyKeySequence = [](const QString &value) -> QString {
        if (value.isEmpty())
            return {};
        const QStringList strokes = value.split(QLatin1Char('>'), Qt::KeepEmptyParts);
        if (strokes.isEmpty() || strokes.size() > 4)
            return {};
        QStringList normalizedStrokes;
        for (QString stroke : strokes) {
            stroke = stroke.trimmed().toLower();
            const QStringList parts = stroke.split(QLatin1Char('+'), Qt::KeepEmptyParts);
            if (parts.isEmpty() || std::any_of(parts.cbegin(), parts.cend(), [](const QString &part) { return part.isEmpty(); }))
                return {};
            QStringList qtParts;
            QSet<QString> seenModifiers;
            for (qsizetype index = 0; index + 1 < parts.size(); ++index) {
                QString modifier;
                const QString sourceModifier = parts.at(index);
                if (sourceModifier == QLatin1String("ctrl") || sourceModifier == QLatin1String("control"))
                    modifier = QStringLiteral("Ctrl");
                else if (sourceModifier == QLatin1String("shift"))
                    modifier = QStringLiteral("Shift");
                else if (sourceModifier == QLatin1String("alt") || sourceModifier == QLatin1String("opt")
                         || sourceModifier == QLatin1String("option"))
                    modifier = QStringLiteral("Alt");
                else if (sourceModifier == QLatin1String("super") || sourceModifier == QLatin1String("cmd")
                         || sourceModifier == QLatin1String("command"))
                    modifier = QStringLiteral("Meta");
                if (modifier.isEmpty() || seenModifiers.contains(modifier))
                    return {};
                seenModifiers.insert(modifier);
                qtParts.append(modifier);
            }
            QString key = parts.constLast();
            static const QMap<QString, QString> keyAliases{
                {QStringLiteral("enter"), QStringLiteral("Return")},
                {QStringLiteral("escape"), QStringLiteral("Esc")},
                {QStringLiteral("esc"), QStringLiteral("Esc")},
                {QStringLiteral("page_up"), QStringLiteral("PgUp")},
                {QStringLiteral("page_down"), QStringLiteral("PgDown")},
                {QStringLiteral("delete"), QStringLiteral("Del")},
            };
            key = keyAliases.value(key, key);
            if (key.size() == 1)
                key = key.toUpper();
            else if (QRegularExpression(QStringLiteral("^f[0-9]{1,2}$")).match(key).hasMatch())
                key = key.toUpper();
            else if (key.contains(QLatin1Char('_')))
                key.remove(QLatin1Char('_'));
            if (key.isEmpty())
                return {};
            qtParts.append(key);
            const QKeySequence parsed = QKeySequence::fromString(qtParts.join(QLatin1Char('+')), QKeySequence::PortableText);
            if (parsed.isEmpty() || parsed.count() != 1)
                return {};
            normalizedStrokes.append(parsed.toString(QKeySequence::PortableText));
        }
        const QKeySequence sequence = QKeySequence::fromString(normalizedStrokes.join(QStringLiteral(", ")),
                                                               QKeySequence::PortableText);
        return sequence.count() == normalizedStrokes.size() ? sequence.toString(QKeySequence::PortableText) : QString{};
    };

    int globalModeTimeoutMs = 0;
    if (options.contains(QStringLiteral("map_timeout"))) {
        bool ok = false;
        const double seconds = options.value(QStringLiteral("map_timeout")).toDouble(&ok);
        if (!ok || !std::isfinite(seconds) || seconds < 0) {
            omit(QStringLiteral("map_timeout (expected a non-negative number of seconds)"));
        } else {
            const double milliseconds = seconds * 1000.0;
            globalModeTimeoutMs = milliseconds >= std::numeric_limits<int>::max()
                ? std::numeric_limits<int>::max() : qRound(milliseconds);
            if (milliseconds > std::numeric_limits<int>::max())
                omit(QStringLiteral("map_timeout (mode timeout capped at kwiNG's timer limit)"));
        }
    }

    struct KittyModeImport {
        QString name;
        QString entryShortcut;
        int timeoutMs{};
        bool exitAfterAction{false};
        QString unknownKeyPolicy{QStringLiteral("beep")};
        QMap<QString, QJsonObject> bindings;
        QSet<QString> conflictingShortcuts;
    };
    QMap<QString, KittyModeImport> declaredModes;
    QSet<QString> conflictingModeNames;
    const auto modeKey = [](const QString &name) { return name.toCaseFolded(); };
    for (const QString &directive : std::as_const(mapDirectives)) {
        const QStringList parts = directive.split(QRegularExpression(QStringLiteral("\\s+")), Qt::SkipEmptyParts);
        if (parts.isEmpty() || parts.first().toLower() != QLatin1String("--new-mode"))
            continue;
        if (parts.size() < 3) {
            omit(QStringLiteral("map --new-mode (incomplete mode declaration)"));
            continue;
        }
        KittyModeImport mode;
        mode.name = parts.at(1);
        mode.timeoutMs = globalModeTimeoutMs;
        if (mode.name.size() > 64 || mode.name.contains(QRegularExpression(QStringLiteral("[\\x00-\\x1f\\x7f]")))) {
            omit(QStringLiteral("map --new-mode (invalid or overlong mode name)"));
            continue;
        }
        bool valid = true;
        qsizetype cursor = 2;
        while (cursor < parts.size() && parts.at(cursor).startsWith(QLatin1Char('-'))) {
            const QString option = parts.at(cursor++).toLower();
            QString value;
            const qsizetype equals = option.indexOf(QLatin1Char('='));
            const QString optionName = equals >= 0 ? option.first(equals) : option;
            if (equals >= 0)
                value = option.sliced(equals + 1);
            else if (cursor < parts.size())
                value = parts.at(cursor++);
            else {
                valid = false;
                break;
            }
            if (optionName == QLatin1String("--timeout")) {
                bool ok = false;
                const double seconds = value.toDouble(&ok);
                if (!ok || !std::isfinite(seconds) || seconds < 0) {
                    valid = false;
                    break;
                }
                const double milliseconds = seconds * 1000.0;
                mode.timeoutMs = milliseconds >= std::numeric_limits<int>::max()
                    ? std::numeric_limits<int>::max() : qRound(milliseconds);
                if (milliseconds > std::numeric_limits<int>::max())
                    omit(QStringLiteral("map --new-mode %1 (timeout capped at kwiNG's timer limit)").arg(mode.name));
            } else if (optionName == QLatin1String("--on-action")) {
                if (value == QLatin1String("end"))
                    mode.exitAfterAction = true;
                else if (value == QLatin1String("stay"))
                    mode.exitAfterAction = false;
                else {
                    valid = false;
                    break;
                }
            } else if (optionName == QLatin1String("--on-unknown")) {
                static const QSet<QString> policies{QStringLiteral("beep"), QStringLiteral("ignore"), QStringLiteral("end"),
                                                     QStringLiteral("passthrough"), QStringLiteral("passthrough_and_end")};
                mode.unknownKeyPolicy = value.toLower();
                if (!policies.contains(mode.unknownKeyPolicy)) {
                    valid = false;
                    break;
                }
            } else {
                valid = false;
                break;
            }
        }
        if (!valid || cursor + 1 != parts.size()) {
            omit(QStringLiteral("map --new-mode %1 (unsupported declaration options or entry sequence)").arg(mode.name));
            continue;
        }
        mode.entryShortcut = kittyKeySequence(parts.constLast());
        if (mode.entryShortcut.isEmpty()) {
            omit(QStringLiteral("map --new-mode %1 (unsupported entry sequence)").arg(mode.name));
            continue;
        }
        const QString key = modeKey(mode.name);
        if (conflictingModeNames.contains(key))
            continue;
        if (declaredModes.contains(key)) {
            declaredModes.remove(key);
            conflictingModeNames.insert(key);
            omit(QStringLiteral("map --new-mode %1 (duplicate mode declaration) ").arg(mode.name).trimmed());
            continue;
        }
        declaredModes.insert(key, mode);
    }

    const auto parseModeAction = [&kittyKeySequence](const QStringList &parts, qsizetype actionIndex) -> std::optional<QJsonObject> {
        if (actionIndex >= parts.size())
            return std::nullopt;
        const QString action = parts.at(actionIndex).toLower();
        if (action == QLatin1String("send_key")) {
            if (parts.size() <= actionIndex + 1 || parts.size() > actionIndex + 5)
                return std::nullopt;
            QStringList keys;
            for (qsizetype index = actionIndex + 1; index < parts.size(); ++index) {
                const QString key = kittyKeySequence(parts.at(index));
                if (key.isEmpty() || key.contains(QLatin1Char(',')))
                    return std::nullopt;
                keys.append(key);
            }
            return QJsonObject{{QStringLiteral("actionId"), QStringLiteral("terminal_send_key")},
                               {QStringLiteral("forwardKey"), keys.join(QStringLiteral(", "))}};
        }
        if (action == QLatin1String("send_text")) {
            if (parts.size() <= actionIndex + 2)
                return std::nullopt;
            const QString mode = parts.at(actionIndex + 1).toLower();
            const QString text = parts.mid(actionIndex + 2).join(QLatin1Char(' '));
            const bool supportedMode = mode == QLatin1String("normal") || mode == QLatin1String("application")
                || mode == QLatin1String("normal,application") || mode == QLatin1String("application,normal");
            const bool safeText = !text.isEmpty() && text.size() <= 512 && !text.contains(QLatin1Char('\\'))
                && std::none_of(text.cbegin(), text.cend(), [](QChar character) {
                       return character.isNull() || character.category() == QChar::Other_Control || character.isNonCharacter();
                   });
            if (!supportedMode || !safeText)
                return std::nullopt;
            return QJsonObject{{QStringLiteral("actionId"), QStringLiteral("terminal_send_text")},
                               {QStringLiteral("text"), text}};
        }
        if (action == QLatin1String("discard_event") && parts.size() == actionIndex + 1)
            return QJsonObject{{QStringLiteral("actionId"), QStringLiteral("terminal_ignore")}};

        const QStringList arguments = parts.mid(actionIndex + 1);
        QString actionId;
        if (action == QLatin1String("neighboring_window") && arguments.size() == 1) {
            static const QMap<QString, QString> directions{{QStringLiteral("left"), QStringLiteral("pane_focus_left")},
                                                           {QStringLiteral("right"), QStringLiteral("pane_focus_right")},
                                                           {QStringLiteral("up"), QStringLiteral("pane_focus_up")},
                                                           {QStringLiteral("down"), QStringLiteral("pane_focus_down")}};
            actionId = directions.value(arguments.constFirst().toLower());
        } else if (action == QLatin1String("resize_window") && arguments.size() == 1) {
            static const QMap<QString, QString> directions{{QStringLiteral("narrower"), QStringLiteral("pane_resize_left")},
                                                           {QStringLiteral("wider"), QStringLiteral("pane_resize_right")},
                                                           {QStringLiteral("shorter"), QStringLiteral("pane_resize_up")},
                                                           {QStringLiteral("taller"), QStringLiteral("pane_resize_down")}};
            actionId = directions.value(arguments.constFirst().toLower());
        } else if (arguments.isEmpty()) {
            static const QMap<QString, QString> actions{{QStringLiteral("toggle_maximized"), QStringLiteral("pane_maximize")},
                                                        {QStringLiteral("next_tab"), QStringLiteral("tab_next")},
                                                        {QStringLiteral("previous_tab"), QStringLiteral("tab_previous")},
                                                        {QStringLiteral("new_tab"), QStringLiteral("tab_new")},
                                                        {QStringLiteral("close_tab"), QStringLiteral("tab_close")},
                                                        {QStringLiteral("move_tab_forward"), QStringLiteral("tab_move_right")},
                                                        {QStringLiteral("move_tab_backward"), QStringLiteral("tab_move_left")},
                                                        {QStringLiteral("pop_keyboard_mode"), QStringLiteral("keyboard_mode_exit")}};
            actionId = actions.value(action);
        }
        return actionId.isEmpty() ? std::nullopt
                                  : std::optional<QJsonObject>{QJsonObject{{QStringLiteral("actionId"), actionId}}};
    };

    for (const QString &directive : std::as_const(mapDirectives)) {
        const QStringList parts = directive.split(QRegularExpression(QStringLiteral("\\s+")), Qt::SkipEmptyParts);
        if (parts.isEmpty())
            continue;
        const QString first = parts.first().toLower();
        QString modeName;
        qsizetype shortcutIndex = 0;
        if (first == QLatin1String("--mode")) {
            if (parts.size() < 4) {
                omit(QStringLiteral("map --mode (incomplete mode mapping)"));
                continue;
            }
            modeName = parts.at(1);
            shortcutIndex = 2;
        } else if (first.startsWith(QLatin1String("--mode="))) {
            if (parts.size() < 3) {
                omit(QStringLiteral("map --mode (incomplete mode mapping)"));
                continue;
            }
            modeName = parts.first().sliced(7);
            shortcutIndex = 1;
        } else {
            continue;
        }
        const QString key = modeKey(modeName);
        if (!declaredModes.contains(key)) {
            omit(QStringLiteral("map --mode %1 (mode was not imported) ").arg(modeName).trimmed());
            continue;
        }
        const QString shortcut = kittyKeySequence(parts.at(shortcutIndex));
        const auto action = shortcut.isEmpty() ? std::nullopt : parseModeAction(parts, shortcutIndex + 1);
        if (!action) {
            omit(QStringLiteral("map --mode %1 (unsupported key or action) ").arg(modeName).trimmed());
            continue;
        }
        KittyModeImport mode = declaredModes.value(key);
        if (mode.conflictingShortcuts.contains(shortcut)) {
            omit(QStringLiteral("map --mode %1 (duplicate shortcut conflict) ").arg(modeName).trimmed());
            continue;
        }
        if (mode.bindings.contains(shortcut)) {
            mode.bindings.remove(shortcut);
            mode.conflictingShortcuts.insert(shortcut);
            omit(QStringLiteral("map --mode %1 (duplicate shortcut conflict) ").arg(modeName).trimmed());
            declaredModes.insert(key, mode);
            continue;
        }
        if (mode.bindings.size() >= 32) {
            omit(QStringLiteral("map --mode %1 (more than 32 mode bindings; excess entries not imported) ").arg(modeName).trimmed());
            continue;
        }
        mode.bindings.insert(shortcut, QJsonObject{{QStringLiteral("shortcut"), shortcut},
                                                   {QStringLiteral("actions"), QJsonArray{*action}},
                                                   {QStringLiteral("matchMode"), QStringLiteral("logical")},
                                                   {QStringLiteral("triggerOnRelease"), false},
                                                   {QStringLiteral("shared"), false},
                                                   {QStringLiteral("sharingPolicy"), QStringLiteral("none")},
                                                   {QStringLiteral("sharedModeIds"), QJsonArray{}}});
        declaredModes.insert(key, mode);
    }

    int importableModeCount = 0;
    for (auto it = declaredModes.cbegin(); it != declaredModes.cend(); ++it) {
        if (it->bindings.isEmpty()) {
            omit(QStringLiteral("map --new-mode %1 (no supported bindings) ").arg(it->name).trimmed());
            continue;
        }
        ++importableModeCount;
        if (result.kittyCustomModes.size() >= 16)
            continue;
        QJsonArray bindings;
        for (auto binding = it->bindings.cbegin(); binding != it->bindings.cend(); ++binding)
            bindings.append(binding.value());
        result.kittyCustomModes.append(QJsonObject{{QStringLiteral("name"), it->name},
                                                   {QStringLiteral("entryShortcut"), it->entryShortcut},
                                                   {QStringLiteral("timeoutMs"), it->timeoutMs},
                                                   {QStringLiteral("exitAfterAction"), it->exitAfterAction},
                                                   {QStringLiteral("unknownKeyPolicy"), it->unknownKeyPolicy},
                                                   {QStringLiteral("bindings"), bindings}});
    }
    if (importableModeCount > result.kittyCustomModes.size())
        omit(QStringLiteral("map --new-mode (only the first 16 custom modes can be imported)"));
    result.hasKittyCustomModes = !result.kittyCustomModes.isEmpty();

    QMap<QString, QJsonObject> importedMaps;
    QSet<QString> conflictingMaps;
    const QRegularExpression sendTextMapping{QStringLiteral("^(\\S+)\\s+send_text\\s+(\\S+)\\s+(.+)$"),
                                             QRegularExpression::CaseInsensitiveOption};
    for (const QString &directive : std::as_const(mapDirectives)) {
        const QStringList parts = directive.split(QRegularExpression(QStringLiteral("\\s+")), Qt::SkipEmptyParts);
        if (!parts.isEmpty() && (parts.first().compare(QLatin1String("--new-mode"), Qt::CaseInsensitive) == 0
                                 || parts.first().compare(QLatin1String("--mode"), Qt::CaseInsensitive) == 0
                                 || parts.first().startsWith(QLatin1String("--mode="), Qt::CaseInsensitive)))
            continue;
        const QString omissionPrefix = QStringLiteral("map (not imported");
        if (parts.size() < 2 || parts.first().startsWith(QLatin1String("--"))) {
            omit(omissionPrefix + QStringLiteral(": optioned or incomplete mapping)"));
            continue;
        }
        const QString sourceKey = parts.at(0);
        const QString shortcut = kittyKeySequence(sourceKey);
        if (shortcut.isEmpty()) {
            omit(omissionPrefix + QStringLiteral(": unsupported key or sequence)"));
            continue;
        }
        const QString action = parts.at(1).toLower();
        QJsonObject mapping{{QStringLiteral("shortcut"), shortcut}, {QStringLiteral("actionId"), QStringLiteral("terminal_ignore")}};
        mapping.insert(QStringLiteral("timeoutMs"), globalModeTimeoutMs);
        if (action == QLatin1String("send_key")) {
            QStringList forwardedKeys;
            bool valid = parts.size() >= 3 && parts.size() <= 6;
            for (qsizetype index = 2; valid && index < parts.size(); ++index) {
                const QString forward = kittyKeySequence(parts.at(index));
                if (forward.isEmpty() || forward.contains(QLatin1Char(','))) {
                    valid = false;
                    break;
                }
                forwardedKeys.append(forward);
            }
            if (valid) {
                mapping.insert(QStringLiteral("actionId"), QStringLiteral("terminal_send_key"));
                mapping.insert(QStringLiteral("forwardKey"), forwardedKeys.join(QStringLiteral(", ")));
            } else {
                omit(omissionPrefix + QStringLiteral(": send_key requires one to four supported keys)"));
                continue;
            }
        } else if (action == QLatin1String("send_text")) {
            const auto match = sendTextMapping.match(directive);
            if (!match.hasMatch()) {
                omit(omissionPrefix + QStringLiteral(": invalid send_text syntax)"));
                continue;
            }
            const QString mode = match.captured(2).toLower();
            const QString text = match.captured(3);
            const bool supportedMode = mode == QLatin1String("normal") || mode == QLatin1String("application")
                || mode == QLatin1String("normal,application") || mode == QLatin1String("application,normal");
            const bool safeText = !text.isEmpty() && text.size() <= 512 && !text.contains(QLatin1Char('\\'))
                && std::none_of(text.cbegin(), text.cend(), [](QChar character) {
                       return character.isNull() || character.category() == QChar::Other_Control || character.isNonCharacter();
                   });
            if (!supportedMode || !safeText) {
                omit(omissionPrefix + QStringLiteral(": send_text needs plain text in normal/application mode)"));
                continue;
            }
            mapping.insert(QStringLiteral("actionId"), QStringLiteral("terminal_send_text"));
            mapping.insert(QStringLiteral("text"), text);
        } else if (action == QLatin1String("discard_event") && parts.size() == 2) {
            // kwiNG's terminal_ignore consumes the event without forwarding it, matching discard_event.
        } else {
            omit(omissionPrefix + QStringLiteral(": unsupported action or pass-through semantics)"));
            continue;
        }
        if (conflictingMaps.contains(shortcut)) {
            omit(omissionPrefix + QStringLiteral(": duplicate shortcut conflict)"));
            continue;
        }
        if (importedMaps.contains(shortcut)) {
            importedMaps.remove(shortcut);
            conflictingMaps.insert(shortcut);
            omit(omissionPrefix + QStringLiteral(": duplicate shortcut conflict)"));
            continue;
        }
        importedMaps.insert(shortcut, mapping);
    }
    for (auto it = importedMaps.cbegin(); it != importedMaps.cend() && result.profileKeyboardMappings.size() < 32; ++it)
        result.profileKeyboardMappings.append(it.value());
    if (importedMaps.size() > 32)
        omit(QStringLiteral("map (more than 32 profile mappings; excess entries not imported)"));
    result.hasProfileKeyboardMappings = !result.profileKeyboardMappings.isEmpty();
    if (options.contains(QStringLiteral("shell"))) {
        const QString shell = options.value(QStringLiteral("shell"));
        if (shell == QLatin1String(".")) {
            omit(QStringLiteral("shell (uses the host default)"));
        } else if (shell.isEmpty() || shell.contains(QLatin1Char('$')) || shell.contains(QLatin1Char('`'))) {
            omit(QStringLiteral("shell (environment or command expansion is not evaluated)"));
        } else {
            result.launch.command = QProcess::splitCommand(shell);
            if (result.launch.command.isEmpty())
                omit(QStringLiteral("shell (empty command)"));
        }
    }

    QString family = options.value(QStringLiteral("font_family"));
    if (family.size() >= 2 && ((family.startsWith(QLatin1Char('"')) && family.endsWith(QLatin1Char('"')))
                               || (family.startsWith(QLatin1Char('\'')) && family.endsWith(QLatin1Char('\'')))))
        family = family.sliced(1, family.size() - 2).trimmed();
    if (options.contains(QStringLiteral("font_family"))) {
        if (!family.isEmpty() && family == family.trimmed() && family.size() <= 80 && validName(family))
            result.fontFamily = family;
        else
            omit(QStringLiteral("font_family (unsupported value)"));
    }
    if (options.contains(QStringLiteral("font_size"))) {
        bool ok = false;
        const double size = options.value(QStringLiteral("font_size")).toDouble(&ok);
        if (ok && std::isfinite(size) && size >= 1 && size <= 200)
            result.fontPointSize = size;
        else
            omit(QStringLiteral("font_size (expected 1 to 200 points)"));
    }
    if (options.contains(QStringLiteral("background_opacity"))) {
        bool ok = false;
        const double opacity = options.value(QStringLiteral("background_opacity")).toDouble(&ok);
        if (ok && std::isfinite(opacity) && opacity >= 0 && opacity <= 1)
            result.backgroundOpacity = opacity;
        else
            omit(QStringLiteral("background_opacity (expected 0 to 1)"));
    }
    if (options.contains(QStringLiteral("window_padding_width"))) {
        QString padding = options.value(QStringLiteral("window_padding_width"));
        const auto parts = padding.split(QLatin1Char(','), Qt::KeepEmptyParts);
        if (parts.size() == 3)
            padding = QStringLiteral("%1, %2, %3, %2").arg(parts.at(0).trimmed(), parts.at(1).trimmed(), parts.at(2).trimmed());
        const auto normalized = normalizedPadding(padding);
        if (normalized)
            result.padding = *normalized;
        else
            omit(QStringLiteral("window_padding_width (expected one to four whole-point values from 0 to 64)"));
    }
    if (options.contains(QStringLiteral("cursor_shape"))) {
        const QString shape = options.value(QStringLiteral("cursor_shape")).toLower();
        if (shape == QLatin1String("block"))
            result.cursorShape = QStringLiteral("filledBox");
        else if (shape == QLatin1String("beam"))
            result.cursorShape = QStringLiteral("bar");
        else if (shape == QLatin1String("underline"))
            result.cursorShape = QStringLiteral("underscore");
        else
            omit(QStringLiteral("cursor_shape (unsupported value)"));
    }
    if (options.contains(QStringLiteral("scrollbar"))) {
        const QString mode = options.value(QStringLiteral("scrollbar")).toLower();
        if (mode == QLatin1String("never"))
            result.scrollbarState = QStringLiteral("hidden");
        else if (mode == QLatin1String("always"))
            result.scrollbarState = QStringLiteral("always");
        else if (mode == QLatin1String("scrolled") || mode == QLatin1String("hovered")
                 || mode == QLatin1String("scrolled-and-hovered") || mode == QLatin1String("scrolled-or-hovered"))
            result.scrollbarState = QStringLiteral("visible");
        else
            omit(QStringLiteral("scrollbar (unsupported value)"));
    }

    const auto validColor = [&options](const QString &key) {
        if (!options.contains(key))
            return false;
        const auto indexMatch = QRegularExpression(QStringLiteral("^color([0-9]{1,3})$")).match(key);
        if (indexMatch.hasMatch() && indexMatch.captured(1).toInt() > 255)
            return false;
        const QString value{options.value(key)};
        if (!QRegularExpression(QStringLiteral("^(#[0-9A-Fa-f]{6}|[A-Za-z]+)$")).match(value).hasMatch())
            return false;
        const QColor color{value};
        return color.isValid() && color.alpha() == 255;
    };
    bool completePalette = validColor(QStringLiteral("foreground")) && validColor(QStringLiteral("background"));
    for (int index = 0; index < 8; ++index)
        completePalette = completePalette && validColor(QStringLiteral("color%1").arg(index));
    result.kittyPaletteAvailable = completePalette;
    for (auto it = options.cbegin(); it != options.cend(); ++it) {
        const bool colorKey = it.key() == QLatin1String("foreground") || it.key() == QLatin1String("background")
            || it.key() == QLatin1String("selection_foreground") || it.key() == QLatin1String("selection_background")
            || it.key() == QLatin1String("cursor") || it.key() == QLatin1String("cursor_text_color")
            || QRegularExpression(QStringLiteral("^color[0-9]{1,3}$")).match(it.key()).hasMatch();
        if (colorKey && validColor(it.key()))
            result.kittyPalette.insert(it.key(), it.value());
    }
    bool anyColor = options.contains(QStringLiteral("foreground")) || options.contains(QStringLiteral("background"))
        || options.contains(QStringLiteral("selection_foreground")) || options.contains(QStringLiteral("selection_background"))
        || options.contains(QStringLiteral("cursor")) || options.contains(QStringLiteral("cursor_text_color"));
    for (auto it = options.cbegin(); !anyColor && it != options.cend(); ++it)
        anyColor = QRegularExpression(QStringLiteral("^color[0-9]{1,3}$")).match(it.key()).hasMatch();
    if (anyColor && !completePalette)
        omit(QStringLiteral("inline palette (requires foreground, background, and color0–color7)"));
    for (auto it = options.cbegin(); it != options.cend(); ++it) {
        const QString &key = it.key();
        if (supported.contains(key)) {
            if (key == QLatin1String("foreground") || key == QLatin1String("background") || key == QLatin1String("selection_foreground")
                || key == QLatin1String("selection_background") || key == QLatin1String("cursor") || key == QLatin1String("cursor_text_color")) {
                if (!validColor(key))
                    omit(QStringLiteral("%1 (unsupported color format or value)").arg(key));
            }
            continue;
        }
        if (QRegularExpression(QStringLiteral("^color[0-9]{1,3}$")).match(key).hasMatch()) {
            if (!validColor(key))
                omit(QStringLiteral("%1 (unsupported color format or value)").arg(key));
            continue;
        }
        if (key == QLatin1String("env")) {
            omit(QStringLiteral("env (values are never imported)"));
            continue;
        }
        if (recognizedKittyOnly.contains(key)) {
            omit(key + (key == QLatin1String("include") || key == QLatin1String("globinclude") || key == QLatin1String("envinclude")
                           || key == QLatin1String("geninclude")
                       ? QStringLiteral(" (not resolved or evaluated)")
                       : QStringLiteral(" (not imported)")));
            continue;
        }
        const bool safeKey = key.size() <= 80 && std::all_of(key.cbegin(), key.cend(), [](QChar ch) {
            return ch.isLetterOrNumber() || ch == QLatin1Char('_') || ch == QLatin1Char('-');
        });
        omit(safeKey ? key : QStringLiteral("unrecognized directive"));
    }
    result.omittedFields.removeDuplicates();
    std::sort(result.omittedFields.begin(), result.omittedFields.end());
    if (!validateLaunchSettings(result.launch))
        return std::nullopt;
    return result;
}

std::optional<Import> decodeImport(const QByteArray &bytes)
{
    if (bytes.isEmpty()) return std::nullopt;
    const auto object = QJsonDocument::fromJson(bytes).object();
    if (object.value(QStringLiteral("format")).toString() == QLatin1String("kwiNG-launch-preset")) {
        const int version{object.value(QStringLiteral("version")).toInt()};
        if (version < 1 || version > 19) return std::nullopt;
        Import result;
        result.name = object.value(QStringLiteral("name")).toString();
        const auto launch = object.value(QStringLiteral("launch")).toObject();
        if (!validName(result.name) || !WorkflowStore::validName(result.name) || result.name == TerminalPresets::builtinPresetName()) return std::nullopt;
        const auto args = launch.value(QStringLiteral("command"));
        if (!args.isUndefined() && !args.isArray()) return std::nullopt;
        for (const auto &arg : args.toArray()) {
            if (!arg.isString()) return std::nullopt;
            result.launch.command.append(arg.toString());
        }
        const auto mode = launch.value(QStringLiteral("directoryMode")).toInt(-1);
        if (mode < 0 || mode > 2) return std::nullopt;
        result.launch.directoryMode = static_cast<LaunchSettings::DirectoryMode>(mode);
        result.launch.directory = launch.value(QStringLiteral("directory")).toString();
        result.launch.container = launch.value(QStringLiteral("container")).toString();
        result.launch.inheritContainerContext = launch.value(QStringLiteral("inheritContainerContext")).toBool();
        if (version >= 2) {
            const auto appearanceValue = object.value(QStringLiteral("appearance"));
            if (!appearanceValue.isUndefined() && !appearanceValue.isObject()) return std::nullopt;
            const auto appearance = appearanceValue.toObject();
            const auto schemeValue = appearance.value(QStringLiteral("colorScheme"));
            const auto familyValue = appearance.value(QStringLiteral("fontFamily"));
            const auto sizeValue = appearance.value(QStringLiteral("fontPointSize"));
            if ((!schemeValue.isUndefined() && !schemeValue.isString()) || (!familyValue.isUndefined() && !familyValue.isString())
                || (!sizeValue.isUndefined() && !sizeValue.isDouble()))
                return std::nullopt;
            result.colorScheme = schemeValue.toString();
            result.fontFamily = familyValue.toString();
            result.fontPointSize = sizeValue.toDouble();
            if (version >= 3) {
                const auto opacityValue = appearance.value(QStringLiteral("backgroundOpacity"));
                if (!opacityValue.isDouble())
                    return std::nullopt;
                result.backgroundOpacity = opacityValue.toDouble();
            }
            if (version >= 4) {
                const auto lightValue = appearance.value(QStringLiteral("lightColorScheme"));
                const auto darkValue = appearance.value(QStringLiteral("darkColorScheme"));
                if (!lightValue.isString() || !darkValue.isString())
                    return std::nullopt;
                result.lightColorScheme = lightValue.toString();
                result.darkColorScheme = darkValue.toString();
            }
            if (version >= 5) {
                const auto unfocusedValue = appearance.value(QStringLiteral("unfocusedColorScheme"));
                const auto unfocusedLightValue = appearance.value(QStringLiteral("unfocusedLightColorScheme"));
                const auto unfocusedDarkValue = appearance.value(QStringLiteral("unfocusedDarkColorScheme"));
                if (!unfocusedValue.isString() || !unfocusedLightValue.isString() || !unfocusedDarkValue.isString())
                    return std::nullopt;
                result.unfocusedColorScheme = unfocusedValue.toString();
                result.unfocusedLightColorScheme = unfocusedLightValue.toString();
                result.unfocusedDarkColorScheme = unfocusedDarkValue.toString();
            }
            if (version >= 6) {
                const auto weightValue = appearance.value(QStringLiteral("fontWeight"));
                const auto featuresValue = appearance.value(QStringLiteral("fontFeatures"));
                const auto axesValue = appearance.value(QStringLiteral("fontAxes"));
                const auto unfocusedOpacityValue = appearance.value(QStringLiteral("unfocusedBackgroundOpacity"));
                if (!weightValue.isDouble() || !featuresValue.isObject() || !axesValue.isObject() || !unfocusedOpacityValue.isDouble())
                    return std::nullopt;
                const double weight = weightValue.toDouble();
                if (weight < 0 || weight > 1000 || std::floor(weight) != weight)
                    return std::nullopt;
                result.fontWeight = static_cast<int>(weight);
                result.fontFeatures = featuresValue.toObject().toVariantMap();
                result.fontAxes = axesValue.toObject().toVariantMap();
                result.unfocusedBackgroundOpacity = unfocusedOpacityValue.toDouble();
            }
            if (version >= 7) {
                const auto paddingValue = appearance.value(QStringLiteral("padding"));
                const auto scrollbarValue = appearance.value(QStringLiteral("scrollbarState"));
                if (!paddingValue.isString() || !scrollbarValue.isString())
                    return std::nullopt;
                const auto normalized = normalizedPadding(paddingValue.toString());
                if (!normalized)
                    return std::nullopt;
                result.padding = *normalized;
                result.scrollbarState = scrollbarValue.toString();
            }
            if (version >= 8) {
                const auto sourceValue = appearance.value(QStringLiteral("backgroundImageSource"));
                const auto opacityValue = appearance.value(QStringLiteral("backgroundImageOpacity"));
                const auto alignmentValue = appearance.value(QStringLiteral("backgroundImageAlignment"));
                const auto stretchValue = appearance.value(QStringLiteral("backgroundImageStretchMode"));
                if (!sourceValue.isString() || !opacityValue.isDouble() || !alignmentValue.isString() || !stretchValue.isString())
                    return std::nullopt;
                result.backgroundImage = {sourceValue.toString(), opacityValue.toDouble(), alignmentValue.toString(), stretchValue.toString()};
            }
            if (version >= 9) {
                const auto overrideValue = appearance.value(QStringLiteral("unfocusedBackgroundImageOverride"));
                const auto sourceValue = appearance.value(QStringLiteral("unfocusedBackgroundImageSource"));
                const auto opacityValue = appearance.value(QStringLiteral("unfocusedBackgroundImageOpacity"));
                const auto alignmentValue = appearance.value(QStringLiteral("unfocusedBackgroundImageAlignment"));
                const auto stretchValue = appearance.value(QStringLiteral("unfocusedBackgroundImageStretchMode"));
                if (!overrideValue.isBool() || !sourceValue.isString() || !opacityValue.isDouble() || !alignmentValue.isString() || !stretchValue.isString())
                    return std::nullopt;
                result.unfocusedBackgroundImageOverride = overrideValue.toBool();
                result.unfocusedBackgroundImage = {sourceValue.toString(), opacityValue.toDouble(), alignmentValue.toString(), stretchValue.toString()};
            }
            if (version >= 10) {
                const auto intenseTextStyleValue = appearance.value(QStringLiteral("intenseTextStyle"));
                if (!intenseTextStyleValue.isString())
                    return std::nullopt;
                result.intenseTextStyle = intenseTextStyleValue.toString();
            }
            if (version >= 11) {
                const auto cursorShapeValue = appearance.value(QStringLiteral("cursorShape"));
                const auto cursorHeightValue = appearance.value(QStringLiteral("cursorHeight"));
                const auto unfocusedCursorShapeValue = appearance.value(QStringLiteral("unfocusedCursorShape"));
                const auto unfocusedCursorHeightValue = appearance.value(QStringLiteral("unfocusedCursorHeight"));
                if (!cursorShapeValue.isString() || !cursorHeightValue.isDouble() || !unfocusedCursorShapeValue.isString()
                    || !unfocusedCursorHeightValue.isDouble())
                    return std::nullopt;
                const double cursorHeight = cursorHeightValue.toDouble();
                const double unfocusedCursorHeight = unfocusedCursorHeightValue.toDouble();
                if (cursorHeight < 0 || cursorHeight > 100 || std::floor(cursorHeight) != cursorHeight || unfocusedCursorHeight < 0
                    || unfocusedCursorHeight > 100 || std::floor(unfocusedCursorHeight) != unfocusedCursorHeight)
                    return std::nullopt;
                result.cursorShape = cursorShapeValue.toString();
                result.cursorHeight = static_cast<int>(cursorHeight);
                result.unfocusedCursorShape = unfocusedCursorShapeValue.toString();
                result.unfocusedCursorHeight = static_cast<int>(unfocusedCursorHeight);
            }
            if (version >= 12) {
                const auto tabColorValue = appearance.value(QStringLiteral("tabColor"));
                if (!tabColorValue.isString() || !validWindowsTerminalTabColor(tabColorValue.toString()))
                    return std::nullopt;
                result.tabColor = tabColorValue.toString();
            }
            if (version >= 13) {
                const auto tabTitleValue = appearance.value(QStringLiteral("tabTitle"));
                const auto suppressApplicationTitleValue = appearance.value(QStringLiteral("suppressApplicationTitle"));
                if (!tabTitleValue.isString() || !validWindowsTerminalTabTitle(tabTitleValue.toString())
                    || !suppressApplicationTitleValue.isBool())
                    return std::nullopt;
                result.tabTitle = tabTitleValue.toString();
                result.suppressApplicationTitle = suppressApplicationTitleValue.toBool();
            }
            if (version >= 14) {
                const auto hiddenValue = appearance.value(QStringLiteral("hidden"));
                if (!hiddenValue.isBool())
                    return std::nullopt;
                result.hidden = hiddenValue.toBool();
            }
            if (version >= 15) {
                const auto iconValue = appearance.value(QStringLiteral("icon"));
                if (!iconValue.isString() || !validWindowsTerminalIcon(iconValue.toString()))
                    return std::nullopt;
                result.icon = iconValue.toString();
            }
            if (version >= 16) {
                const auto acrylicValue = appearance.value(QStringLiteral("useAcrylic"));
                const auto unfocusedAcrylicValue = appearance.value(QStringLiteral("unfocusedUseAcrylic"));
                if (!acrylicValue.isDouble() || std::floor(acrylicValue.toDouble()) != acrylicValue.toDouble()
                    || acrylicValue.toInt() < -1 || acrylicValue.toInt() > 1 || !unfocusedAcrylicValue.isDouble()
                    || std::floor(unfocusedAcrylicValue.toDouble()) != unfocusedAcrylicValue.toDouble()
                    || unfocusedAcrylicValue.toInt() < -1 || unfocusedAcrylicValue.toInt() > 1)
                    return std::nullopt;
                result.useAcrylic = acrylicValue.toInt();
                result.unfocusedUseAcrylic = unfocusedAcrylicValue.toInt();
            }
            if (version >= 17) {
                const auto retroValue = appearance.value(QStringLiteral("retroTerminalEffect"));
                const auto unfocusedRetroValue = appearance.value(QStringLiteral("unfocusedRetroTerminalEffect"));
                if (!retroValue.isDouble() || std::floor(retroValue.toDouble()) != retroValue.toDouble()
                    || retroValue.toInt() < -1 || retroValue.toInt() > 1 || !unfocusedRetroValue.isDouble()
                    || std::floor(unfocusedRetroValue.toDouble()) != unfocusedRetroValue.toDouble()
                    || unfocusedRetroValue.toInt() < -1 || unfocusedRetroValue.toInt() > 1)
                    return std::nullopt;
                result.retroTerminalEffect = retroValue.toInt();
                result.unfocusedRetroTerminalEffect = unfocusedRetroValue.toInt();
            }
            if (version >= 18 && object.contains(QStringLiteral("profileKeyboardMappings"))) {
                const auto mappingsValue = object.value(QStringLiteral("profileKeyboardMappings"));
                if (!mappingsValue.isArray() || mappingsValue.toArray().size() > 32) {
                    return std::nullopt;
                }
                QVariantList mappings;
                for (const QJsonValue &mappingValue : mappingsValue.toArray()) {
                    if (!mappingValue.isObject()) {
                        return std::nullopt;
                    }
                    const QJsonObject mappingObject = mappingValue.toObject();
                    static const QSet<QString> allowedFields{QStringLiteral("shortcut"), QStringLiteral("matchMode"),
                                                             QStringLiteral("actionId"), QStringLiteral("nativeScanCode"),
                                                             QStringLiteral("modifiers"), QStringLiteral("text"),
                                                             QStringLiteral("forwardKey")};
                    for (auto field = mappingObject.begin(); field != mappingObject.end(); ++field) {
                        if (!allowedFields.contains(field.key())) {
                            return std::nullopt;
                        }
                    }
                    if (!mappingObject.value(QStringLiteral("shortcut")).isString()
                        || !mappingObject.value(QStringLiteral("actionId")).isString()
                        || (mappingObject.contains(QStringLiteral("matchMode"))
                            && !mappingObject.value(QStringLiteral("matchMode")).isString())) {
                        return std::nullopt;
                    }
                    const QString matchMode = mappingObject.value(QStringLiteral("matchMode")).isString()
                        ? mappingObject.value(QStringLiteral("matchMode")).toString() : QStringLiteral("logical");
                    const QString actionId = mappingObject.value(QStringLiteral("actionId")).toString();
                    if (matchMode == QLatin1String("physical")) {
                        const auto scanCode = mappingObject.value(QStringLiteral("nativeScanCode"));
                        const auto modifiers = mappingObject.value(QStringLiteral("modifiers"));
                        if (!scanCode.isDouble() || std::floor(scanCode.toDouble()) != scanCode.toDouble() || !modifiers.isDouble()
                            || std::floor(modifiers.toDouble()) != modifiers.toDouble()) {
                            return std::nullopt;
                        }
                    } else if (mappingObject.contains(QStringLiteral("nativeScanCode")) || mappingObject.contains(QStringLiteral("modifiers"))) {
                        return std::nullopt;
                    }
                    if ((actionId == QLatin1String("terminal_send_text")
                         && (!mappingObject.value(QStringLiteral("text")).isString() || mappingObject.contains(QStringLiteral("forwardKey"))))
                        || (actionId == QLatin1String("terminal_send_key")
                            && (!mappingObject.value(QStringLiteral("forwardKey")).isString() || mappingObject.contains(QStringLiteral("text"))))
                        || (actionId == QLatin1String("terminal_ignore")
                            && (mappingObject.contains(QStringLiteral("text")) || mappingObject.contains(QStringLiteral("forwardKey"))))) {
                        return std::nullopt;
                    }
                    auto mapping = mappingObject.toVariantMap();
                    mapping.insert(QStringLiteral("presetName"), result.name);
                    mappings.append(mapping);
                }
                QVariantList normalizedMappings;
                if (!TerminalSettings::normalizeProfileKeyboardMappings(mappings, normalizedMappings).isEmpty()) {
                    return std::nullopt;
                }
                for (const QVariant &mappingValue : normalizedMappings) {
                    auto mapping = mappingValue.toMap();
                    mapping.remove(QStringLiteral("presetName"));
                    result.profileKeyboardMappings.append(QJsonObject::fromVariantMap(mapping));
                }
                result.hasProfileKeyboardMappings = true;
            } else if (version == 18) {
                return std::nullopt;
            }
            if (version >= 19) {
                const auto palettesValue = object.value(QStringLiteral("portablePalettes"));
                if (!palettesValue.isObject() || palettesValue.toObject().size() > 6)
                    return std::nullopt;
                const QSet<QString> references{result.colorScheme, result.lightColorScheme, result.darkColorScheme,
                                               result.unfocusedColorScheme, result.unfocusedLightColorScheme,
                                               result.unfocusedDarkColorScheme};
                static const QSet<QString> paletteFields{QStringLiteral("name"), QStringLiteral("foreground"),
                                                          QStringLiteral("background"), QStringLiteral("selectionForeground"),
                                                          QStringLiteral("selectionBackground"), QStringLiteral("boldForeground"),
                                                          QStringLiteral("cursor"), QStringLiteral("cursorText"),
                                                          QStringLiteral("ansi"), QStringLiteral("faintColors")};
                const QRegularExpression customPaletteId{QStringLiteral("^(user|imported):[A-Za-z0-9_-]+\\.colorscheme$")};
                const QRegularExpression colorValue{QStringLiteral("^#[0-9A-Fa-f]{6}$")};
                const QJsonObject palettes = palettesValue.toObject();
                for (auto it = palettes.begin(); it != palettes.end(); ++it) {
                    if (!customPaletteId.match(it.key()).hasMatch() || !references.contains(it.key()) || !it.value().isObject())
                        return std::nullopt;
                    const QJsonObject palette = it.value().toObject();
                    for (auto field = palette.begin(); field != palette.end(); ++field) {
                        if (!paletteFields.contains(field.key()))
                            return std::nullopt;
                    }
                    const auto requiredString = [&palette](const QString &key) {
                        return palette.value(key).isString() && !palette.value(key).toString().isEmpty();
                    };
                    if (!requiredString(QStringLiteral("name")) || palette.value(QStringLiteral("name")).toString().size() > 80
                        || !requiredString(QStringLiteral("foreground")) || !requiredString(QStringLiteral("background"))
                        || !requiredString(QStringLiteral("selectionForeground")) || !requiredString(QStringLiteral("selectionBackground")))
                        return std::nullopt;
                    for (const QString &key : {QStringLiteral("foreground"), QStringLiteral("background"),
                                               QStringLiteral("selectionForeground"), QStringLiteral("selectionBackground"),
                                               QStringLiteral("boldForeground"), QStringLiteral("cursor"), QStringLiteral("cursorText")}) {
                        if (palette.contains(key) && (!palette.value(key).isString() || !colorValue.match(palette.value(key).toString()).hasMatch()))
                            return std::nullopt;
                    }
                    const auto ansiValue = palette.value(QStringLiteral("ansi"));
                    if (!ansiValue.isArray() || ansiValue.toArray().size() != 256)
                        return std::nullopt;
                    for (const QJsonValue &color : ansiValue.toArray()) {
                        if (!color.isString() || !colorValue.match(color.toString()).hasMatch())
                            return std::nullopt;
                    }
                    const auto faintValue = palette.value(QStringLiteral("faintColors"));
                    if (!faintValue.isUndefined() && !faintValue.isObject())
                        return std::nullopt;
                    if (faintValue.isObject()) {
                        const QJsonObject faintColors = faintValue.toObject();
                        const QSet<QString> faintFields{QStringLiteral("Foreground"), QStringLiteral("Background"),
                                                        QStringLiteral("Color0"), QStringLiteral("Color1"), QStringLiteral("Color2"),
                                                        QStringLiteral("Color3"), QStringLiteral("Color4"), QStringLiteral("Color5"),
                                                        QStringLiteral("Color6"), QStringLiteral("Color7")};
                        for (auto faint = faintColors.begin(); faint != faintColors.end(); ++faint) {
                            if (!faintFields.contains(faint.key()) || !faint.value().isString() || !colorValue.match(faint.value().toString()).hasMatch())
                                return std::nullopt;
                        }
                    }
                    result.portablePalettes.insert(it.key(), palette.toVariantMap());
                }
            }
            if (!validAppearance(result.colorScheme,
                                 result.fontFamily,
                                 result.fontPointSize,
                                 result.backgroundOpacity,
                                 result.lightColorScheme,
                                 result.darkColorScheme,
                                 result.unfocusedColorScheme,
                                 result.unfocusedLightColorScheme,
                                 result.unfocusedDarkColorScheme,
                                 result.fontWeight,
                                 result.fontFeatures,
                                 result.fontAxes,
                                 result.unfocusedBackgroundOpacity,
                                 result.padding,
                                 result.scrollbarState,
                                 result.backgroundImage,
                                 result.unfocusedBackgroundImageOverride,
                                 result.unfocusedBackgroundImage,
                                 result.intenseTextStyle,
                                 result.cursorShape,
                                 result.cursorHeight,
                                 result.unfocusedCursorShape,
                                 result.unfocusedCursorHeight,
                                 result.useAcrylic,
                                 result.unfocusedUseAcrylic,
                                 result.retroTerminalEffect,
                                 result.unfocusedRetroTerminalEffect)
                || !validWindowsTerminalTabColor(result.tabColor) || !validWindowsTerminalTabTitle(result.tabTitle))
                return std::nullopt;
        }
        // Portable documents never accept environment data, even when an untrusted source includes it.
        result.environmentCount = launch.value(QStringLiteral("environment")).toArray().size();
        return validateLaunchSettings(result.launch) ? std::optional<Import>{result} : std::nullopt;
    }
    // Parse a private snapshot of legacy KConfig, never a second read of the source path.
    QTemporaryFile snapshot;
    if (!snapshot.open() || snapshot.write(bytes) != bytes.size() || !snapshot.flush())
        return std::nullopt;
    const auto path = snapshot.fileName();
    snapshot.close();
    const auto preset = readPreset(path);
    if (!preset || !WorkflowStore::validName(preset->name))
        return std::nullopt;
    Import result;
    result.name = preset->name;
    result.launch = preset->launch;
    result.colorScheme = preset->colorScheme;
    result.lightColorScheme = preset->lightColorScheme;
    result.darkColorScheme = preset->darkColorScheme;
    result.unfocusedColorScheme = preset->unfocusedColorScheme;
    result.unfocusedLightColorScheme = preset->unfocusedLightColorScheme;
    result.unfocusedDarkColorScheme = preset->unfocusedDarkColorScheme;
    result.fontFamily = preset->fontFamily;
    result.fontPointSize = preset->fontPointSize;
    result.fontWeight = preset->fontWeight;
    result.fontFeatures = preset->fontFeatures;
    result.fontAxes = preset->fontAxes;
    result.backgroundOpacity = preset->backgroundOpacity;
    result.unfocusedBackgroundOpacity = preset->unfocusedBackgroundOpacity;
    result.padding = preset->padding;
    result.scrollbarState = preset->scrollbarState;
    result.intenseTextStyle = preset->intenseTextStyle;
    result.cursorShape = preset->cursorShape;
    result.cursorHeight = preset->cursorHeight;
    result.unfocusedCursorShape = preset->unfocusedCursorShape;
    result.unfocusedCursorHeight = preset->unfocusedCursorHeight;
    result.tabColor = preset->tabColor;
    result.tabTitle = preset->tabTitle;
    result.suppressApplicationTitle = preset->suppressApplicationTitle;
    result.hidden = preset->hidden;
    result.icon = preset->icon;
    result.useAcrylic = preset->useAcrylic;
    result.unfocusedUseAcrylic = preset->unfocusedUseAcrylic;
    result.retroTerminalEffect = preset->retroTerminalEffect;
    result.unfocusedRetroTerminalEffect = preset->unfocusedRetroTerminalEffect;
    result.backgroundImage = preset->backgroundImage;
    result.unfocusedBackgroundImageOverride = preset->unfocusedBackgroundImageOverride;
    result.unfocusedBackgroundImage = preset->unfocusedBackgroundImage;
    result.environmentCount = static_cast<int>(preset->launch.environment.size());
    result.launch.environment.clear();
    return result;
}
LaunchSettings selectedLaunch(const LaunchSettings &source, bool command, bool directory, bool container)
{
    LaunchSettings result;
    if (command)
        result.command = source.command;
    if (directory) {
        result.directoryMode = source.directoryMode;
        result.directory = source.directory;
    }
    if (container) {
        result.container = source.container;
        result.inheritContainerContext = source.inheritContainerContext;
    }
    return result;
}
QVariantMap summary(const QString &name,
                    const LaunchSettings &launch,
                    int ignoredEnvironment,
                    const QString &colorScheme = {},
                    const QString &fontFamily = {},
                    qreal fontPointSize = 0,
                    qreal backgroundOpacity = -1,
                    const QString &lightColorScheme = {},
                    const QString &darkColorScheme = {},
                    const QString &sourceFormat = QStringLiteral("kwiNG"),
                    const QString &sourceDirectory = {},
                    const QStringList &omittedFields = {},
                    const QVariantMap &windowsTerminalPalettes = {},
                    const QVariantMap &windowsTerminalPaletteOverrides = {},
                    const QString &unfocusedColorScheme = {},
                    const QString &unfocusedLightColorScheme = {},
                    const QString &unfocusedDarkColorScheme = {},
                    int fontWeight = 0,
                    const QVariantMap &fontFeatures = {},
                    const QVariantMap &fontAxes = {},
                    qreal unfocusedBackgroundOpacity = -1,
                    const QString &padding = {},
                    const QString &scrollbarState = {},
                    const TerminalBackgroundImage &backgroundImage = {},
                    bool unfocusedBackgroundImageOverride = false,
                    const TerminalBackgroundImage &unfocusedBackgroundImage = {},
                    const QString &intenseTextStyle = {},
                    const QString &cursorShape = {},
                    int cursorHeight = 0,
                    const QString &unfocusedCursorShape = {},
                    int unfocusedCursorHeight = 0,
                    const QString &tabColor = {},
                    const QString &tabTitle = {},
                    bool suppressApplicationTitle = false,
                    bool hidden = false,
                    int useAcrylic = -1,
                    int unfocusedUseAcrylic = -1,
                    int retroTerminalEffect = -1,
                    int unfocusedRetroTerminalEffect = -1)
{
    // Arguments are separate rows in a plain-text preview; no shell quoting is inferred.
    return {{QStringLiteral("valid"), true},
            {QStringLiteral("name"), name},
            {QStringLiteral("command"), launch.command},
            {QStringLiteral("directoryMode"), static_cast<int>(launch.directoryMode)},
            {QStringLiteral("directory"), launch.directory},
            {QStringLiteral("container"), launch.container},
            {QStringLiteral("inheritContainer"), launch.inheritContainerContext},
            {QStringLiteral("colorScheme"), colorScheme},
            {QStringLiteral("fontFamily"), fontFamily},
            {QStringLiteral("fontPointSize"), fontPointSize},
            {QStringLiteral("backgroundOpacity"), backgroundOpacity},
            {QStringLiteral("lightColorScheme"), lightColorScheme},
            {QStringLiteral("darkColorScheme"), darkColorScheme},
            {QStringLiteral("unfocusedColorScheme"), unfocusedColorScheme},
            {QStringLiteral("unfocusedLightColorScheme"), unfocusedLightColorScheme},
            {QStringLiteral("unfocusedDarkColorScheme"), unfocusedDarkColorScheme},
            {QStringLiteral("fontWeight"), fontWeight},
            {QStringLiteral("fontFeatures"), fontFeatures},
            {QStringLiteral("fontAxes"), fontAxes},
            {QStringLiteral("unfocusedBackgroundOpacity"), unfocusedBackgroundOpacity},
            {QStringLiteral("padding"), padding},
            {QStringLiteral("scrollbarState"), scrollbarState},
            {QStringLiteral("backgroundImageSource"), backgroundImage.source},
            {QStringLiteral("backgroundImageOpacity"), backgroundImage.opacity},
            {QStringLiteral("backgroundImageAlignment"), backgroundImage.alignment},
            {QStringLiteral("backgroundImageStretchMode"), backgroundImage.stretchMode},
            {QStringLiteral("unfocusedBackgroundImageOverride"), unfocusedBackgroundImageOverride},
            {QStringLiteral("unfocusedBackgroundImageSource"), unfocusedBackgroundImage.source},
            {QStringLiteral("unfocusedBackgroundImageOpacity"), unfocusedBackgroundImage.opacity},
            {QStringLiteral("unfocusedBackgroundImageAlignment"), unfocusedBackgroundImage.alignment},
            {QStringLiteral("unfocusedBackgroundImageStretchMode"), unfocusedBackgroundImage.stretchMode},
            {QStringLiteral("intenseTextStyle"), intenseTextStyle},
            {QStringLiteral("cursorShape"), cursorShape},
            {QStringLiteral("cursorHeight"), cursorHeight},
            {QStringLiteral("unfocusedCursorShape"), unfocusedCursorShape},
            {QStringLiteral("unfocusedCursorHeight"), unfocusedCursorHeight},
            {QStringLiteral("tabColor"), tabColor},
            {QStringLiteral("tabTitle"), tabTitle},
            {QStringLiteral("suppressApplicationTitle"), suppressApplicationTitle},
            {QStringLiteral("hidden"), hidden},
            {QStringLiteral("useAcrylic"), useAcrylic},
            {QStringLiteral("unfocusedUseAcrylic"), unfocusedUseAcrylic},
            {QStringLiteral("retroTerminalEffect"), retroTerminalEffect},
            {QStringLiteral("unfocusedRetroTerminalEffect"), unfocusedRetroTerminalEffect},
            {QStringLiteral("hasAppearance"),
             !colorScheme.isEmpty() || !fontFamily.isEmpty() || fontPointSize > 0 || backgroundOpacity >= 0 || !lightColorScheme.isEmpty()
                 || !darkColorScheme.isEmpty() || !unfocusedColorScheme.isEmpty() || !unfocusedLightColorScheme.isEmpty() || !unfocusedDarkColorScheme.isEmpty()
                 || fontWeight != 0 || !fontFeatures.isEmpty() || !fontAxes.isEmpty() || unfocusedBackgroundOpacity >= 0
                 || !padding.isEmpty() || !scrollbarState.isEmpty()
                 || !backgroundImage.source.isEmpty()
                 || unfocusedBackgroundImageOverride
                 || !intenseTextStyle.isEmpty()
                 || !cursorShape.isEmpty() || cursorHeight > 0 || !unfocusedCursorShape.isEmpty() || unfocusedCursorHeight > 0
                 || !tabColor.isEmpty()
                 || !tabTitle.isEmpty() || suppressApplicationTitle || hidden || useAcrylic >= 0 || unfocusedUseAcrylic >= 0
                 || retroTerminalEffect >= 0 || unfocusedRetroTerminalEffect >= 0
                 || !windowsTerminalPalettes.isEmpty() || !windowsTerminalPaletteOverrides.isEmpty()},
            {QStringLiteral("omittedEnvironment"), ignoredEnvironment},
            {QStringLiteral("sourceFormat"), sourceFormat},
            {QStringLiteral("sourceDirectory"), sourceDirectory},
            {QStringLiteral("omittedFields"), omittedFields},
            {QStringLiteral("windowsTerminalPalettes"), windowsTerminalPalettes},
            {QStringLiteral("windowsTerminalPaletteOverrides"), windowsTerminalPaletteOverrides}};
}

struct AppearanceSettings {
    QString colorScheme;
    QString fontFamily;
    qreal fontPointSize{};
    qreal backgroundOpacity{-1};
    QString lightColorScheme;
    QString darkColorScheme;
    QString unfocusedColorScheme;
    QString unfocusedLightColorScheme;
    QString unfocusedDarkColorScheme;
    int fontWeight{};
    QVariantMap fontFeatures;
    QVariantMap fontAxes;
    qreal unfocusedBackgroundOpacity{-1};
    QString padding;
    QString scrollbarState;
    QString intenseTextStyle;
    QString cursorShape;
    int cursorHeight{};
    QString unfocusedCursorShape;
    int unfocusedCursorHeight{};
    QString tabColor;
    QString tabTitle;
    bool suppressApplicationTitle{false};
    bool hidden{false};
    QString icon;
    int useAcrylic{-1};
    int unfocusedUseAcrylic{-1};
    int retroTerminalEffect{-1};
    int unfocusedRetroTerminalEffect{-1};
    TerminalBackgroundImage backgroundImage;
    bool unfocusedBackgroundImageOverride{false};
    TerminalBackgroundImage unfocusedBackgroundImage;
};
AppearanceSettings selectedAppearance(const TerminalPreset &source, bool include)
{
    return include ? AppearanceSettings{source.colorScheme,
                                        source.fontFamily,
                                        source.fontPointSize,
                                        source.backgroundOpacity,
                                        source.lightColorScheme,
                                        source.darkColorScheme,
                                        source.unfocusedColorScheme,
                                        source.unfocusedLightColorScheme,
                                        source.unfocusedDarkColorScheme,
                                        source.fontWeight,
                                        source.fontFeatures,
                                        source.fontAxes,
                                        source.unfocusedBackgroundOpacity,
                                        source.padding,
                                        source.scrollbarState,
                                        source.intenseTextStyle,
                                        source.cursorShape,
                                        source.cursorHeight,
                                        source.unfocusedCursorShape,
                                        source.unfocusedCursorHeight,
                                        source.tabColor,
                                        source.tabTitle,
                                        source.suppressApplicationTitle,
                                        source.hidden,
                                        source.icon,
                                        source.useAcrylic,
                                        source.unfocusedUseAcrylic,
                                        source.retroTerminalEffect,
                                        source.unfocusedRetroTerminalEffect,
                                        source.backgroundImage,
                                        source.unfocusedBackgroundImageOverride,
                                        source.unfocusedBackgroundImage}
                   : AppearanceSettings{};
}
QByteArray portable(const QString &name,
                    const LaunchSettings &launch,
                    const QString &colorScheme,
                    const QString &fontFamily,
                    qreal fontPointSize,
                    qreal backgroundOpacity,
                    const QString &lightColorScheme = {},
                    const QString &darkColorScheme = {},
                    const QString &unfocusedColorScheme = {},
                    const QString &unfocusedLightColorScheme = {},
                    const QString &unfocusedDarkColorScheme = {},
                    int fontWeight = 0,
                    const QVariantMap &fontFeatures = {},
                    const QVariantMap &fontAxes = {},
                    qreal unfocusedBackgroundOpacity = -1,
                    const QString &padding = {},
                    const QString &scrollbarState = {},
                    const TerminalBackgroundImage &backgroundImage = {},
                    bool unfocusedBackgroundImageOverride = false,
                    const TerminalBackgroundImage &unfocusedBackgroundImage = {},
                    const QString &intenseTextStyle = {},
                    const QString &cursorShape = {},
                    int cursorHeight = 0,
                    const QString &unfocusedCursorShape = {},
                    int unfocusedCursorHeight = 0,
                    const QString &tabColor = {},
                    const QString &tabTitle = {},
                    bool suppressApplicationTitle = false,
                    bool hidden = false,
                    const QString &icon = {},
                    int useAcrylic = -1,
                    int unfocusedUseAcrylic = -1,
                    int retroTerminalEffect = -1,
                    int unfocusedRetroTerminalEffect = -1)
{
    const QJsonObject launchObject{{QStringLiteral("command"), QJsonArray::fromStringList(launch.command)},
                                   {QStringLiteral("directoryMode"), static_cast<int>(launch.directoryMode)},
                                   {QStringLiteral("directory"), launch.directory},
                                   {QStringLiteral("container"), launch.container},
                                   {QStringLiteral("inheritContainerContext"), launch.inheritContainerContext}};
    const QJsonObject appearanceObject{{QStringLiteral("colorScheme"), colorScheme},
                                       {QStringLiteral("fontFamily"), fontFamily},
                                       {QStringLiteral("fontPointSize"), fontPointSize},
                                       {QStringLiteral("backgroundOpacity"), backgroundOpacity},
                                       {QStringLiteral("lightColorScheme"), lightColorScheme},
                                       {QStringLiteral("darkColorScheme"), darkColorScheme},
                                       {QStringLiteral("unfocusedColorScheme"), unfocusedColorScheme},
                                       {QStringLiteral("unfocusedLightColorScheme"), unfocusedLightColorScheme},
                                       {QStringLiteral("unfocusedDarkColorScheme"), unfocusedDarkColorScheme},
                                       {QStringLiteral("fontWeight"), fontWeight},
                                       {QStringLiteral("fontFeatures"), QJsonObject::fromVariantMap(fontFeatures)},
                                       {QStringLiteral("fontAxes"), QJsonObject::fromVariantMap(fontAxes)},
                                       {QStringLiteral("unfocusedBackgroundOpacity"), unfocusedBackgroundOpacity},
                                       {QStringLiteral("padding"), padding},
                                       {QStringLiteral("scrollbarState"), scrollbarState},
                                       {QStringLiteral("backgroundImageSource"), backgroundImage.source},
                                       {QStringLiteral("backgroundImageOpacity"), backgroundImage.opacity},
                                       {QStringLiteral("backgroundImageAlignment"), backgroundImage.alignment},
                                       {QStringLiteral("backgroundImageStretchMode"), backgroundImage.stretchMode},
                                       {QStringLiteral("unfocusedBackgroundImageOverride"), unfocusedBackgroundImageOverride},
                                       {QStringLiteral("unfocusedBackgroundImageSource"), unfocusedBackgroundImage.source},
                                       {QStringLiteral("unfocusedBackgroundImageOpacity"), unfocusedBackgroundImage.opacity},
                                       {QStringLiteral("unfocusedBackgroundImageAlignment"), unfocusedBackgroundImage.alignment},
                                       {QStringLiteral("unfocusedBackgroundImageStretchMode"), unfocusedBackgroundImage.stretchMode},
                                       {QStringLiteral("intenseTextStyle"), intenseTextStyle},
                                       {QStringLiteral("cursorShape"), cursorShape},
                                       {QStringLiteral("cursorHeight"), cursorHeight},
                                       {QStringLiteral("unfocusedCursorShape"), unfocusedCursorShape},
                                       {QStringLiteral("unfocusedCursorHeight"), unfocusedCursorHeight},
                                       {QStringLiteral("tabColor"), tabColor},
                                       {QStringLiteral("tabTitle"), tabTitle},
                                       {QStringLiteral("suppressApplicationTitle"), suppressApplicationTitle},
                                       {QStringLiteral("hidden"), hidden},
                                       {QStringLiteral("icon"), icon},
                                       {QStringLiteral("useAcrylic"), useAcrylic},
                                       {QStringLiteral("unfocusedUseAcrylic"), unfocusedUseAcrylic},
                                       {QStringLiteral("retroTerminalEffect"), retroTerminalEffect},
                                       {QStringLiteral("unfocusedRetroTerminalEffect"), unfocusedRetroTerminalEffect}};
    return QJsonDocument(QJsonObject{{QStringLiteral("format"), QStringLiteral("kwiNG-launch-preset")}, {QStringLiteral("version"), 17},
                                     {QStringLiteral("name"), name}, {QStringLiteral("launch"), launchObject},
                                     {QStringLiteral("appearance"), appearanceObject}})
        .toJson(QJsonDocument::Indented);
}
}

TerminalPresets::TerminalPresets(TerminalSettings *settings, QObject *parent)
    : QObject{parent}
    , m_settings{settings}
{
    Q_ASSERT(settings);

    auto *watcher = new KDirWatch(this);
    const QStringList directories{QStandardPaths::standardLocations(QStandardPaths::GenericDataLocation)};

    for (const QString &directory : directories) {
        watcher->addDir(directory + QStringLiteral("/kwi/presets"), KDirWatch::WatchFiles);
    }

    connect(watcher, &KDirWatch::dirty, this, &TerminalPresets::refresh);
    connect(watcher, &KDirWatch::created, this, &TerminalPresets::refresh);
    connect(watcher, &KDirWatch::deleted, this, &TerminalPresets::refresh);
    connect(settings, &TerminalSettings::defaultPresetChanged, this, &TerminalPresets::defaultPresetNameChanged);

    refresh();
}

void TerminalPresets::setPaletteModel(TerminalPaletteModel *palettes)
{
    m_paletteModel = palettes;
}

QString TerminalPresets::builtinPresetName()
{
    return QStringLiteral("System Shell");
}

QString TerminalPresets::defaultPresetName() const
{
    const auto selected = presetById(m_settings->defaultPreset());

    return selected ? selected->name : builtinPresetName();
}

bool TerminalPresets::setDefaultPreset(const QString &name)
{
    const auto selected = preset(name);

    if (!selected) {
        return setError(i18n("The terminal preset is not available."));
    }

    if (m_settings->isDefaultPresetImmutable()) {
        return setError(i18n("The default terminal preset is managed by the system."));
    }

    m_settings->setDefaultPreset(selected->id);

    if (!m_settings->save()) {
        return setError(i18n("The default terminal preset could not be saved."));
    }

    setError({});

    return true;
}

QStringList TerminalPresets::names() const
{
    QStringList result{};
    result.reserve(m_presets.size());

    std::ranges::transform(m_presets, std::back_inserter(result), &TerminalPreset::name);

    return result;
}

QVariantList TerminalPresets::entries() const
{
    QVariantList result{};
    result.reserve(m_presets.size());
    const auto config = KSharedConfig::openConfig(QStringLiteral("kwingterminalrc"), KConfig::NoGlobals);
    const KConfigGroup menuFolders{config, QStringLiteral("PresetMenuFolders")};
    const KConfigGroup menuFolderIcons{config, QStringLiteral("PresetMenuFolderIcons")};
    const KConfigGroup menuFolderSettings{config, QStringLiteral("PresetMenuFolderSettings")};
    const KConfigGroup menuIcons{config, QStringLiteral("PresetMenuIcons")};
    const KConfigGroup menuSeparators{config, QStringLiteral("PresetMenuSeparators")};
    const KConfigGroup menuOrder{config, QStringLiteral("PresetMenuOrder")};

    for (const auto &entry : m_presets) {
        const auto menuFolder = menuFolders.readEntry(entry.id, QString{});
        const auto menuFolderIcon = menuFolder.isEmpty() ? QString{} : menuFolderIcons.readEntry(hash(menuFolder.toUtf8()), QString{});
        const KConfigGroup folderSettings{&menuFolderSettings, hash(menuFolder.toUtf8())};
        const auto menuIcon = menuIcons.readEntry(entry.id, QString{});
        result.append(QVariantMap{{QStringLiteral("id"), entry.id},
                                  {QStringLiteral("name"), entry.name},
                                  {QStringLiteral("label"),
                                   entry.id == m_settings->defaultDefaultPresetValue() ? i18nc("@item:inlistbox terminal preset", "System Shell") : entry.name},
                                  {QStringLiteral("path"), entry.path},
                                  {QStringLiteral("icon"), entry.icon},
                                  {QStringLiteral("iconIsImage"), windowsTerminalIconUsesImage(entry.icon)},
                                  {QStringLiteral("menuFolder"), menuFolder},
                                  {QStringLiteral("menuFolderIcon"), menuFolderIcon},
                                  {QStringLiteral("menuFolderIconIsImage"), windowsTerminalIconUsesImage(menuFolderIcon)},
                                  {QStringLiteral("menuFolderAllowEmpty"), menuFolder.isEmpty() ? true : folderSettings.readEntry("AllowEmpty", true)},
                                  {QStringLiteral("menuFolderInline"), menuFolder.isEmpty() ? false : folderSettings.readEntry("InlineSingleEntry", false)},
                                  {QStringLiteral("menuIcon"), menuIcon},
                                  {QStringLiteral("menuIconIsImage"), windowsTerminalIconUsesImage(menuIcon)},
                                  {QStringLiteral("menuSeparatorBefore"), menuSeparators.readEntry(entry.id, false)},
                                  {QStringLiteral("menuOrder"), menuOrder.readEntry(entry.id, -1)},
                                  {QStringLiteral("hidden"), entry.hidden},
                                  {QStringLiteral("editable"), entry.editable}});
    }

    return result;
}

QVariantList TerminalPresets::menuFolderEntries() const
{
    const auto config = KSharedConfig::openConfig(QStringLiteral("kwingterminalrc"), KConfig::NoGlobals);
    const KConfigGroup catalog{config, QStringLiteral("PresetMenuFolderCatalog")};
    const KConfigGroup icons{config, QStringLiteral("PresetMenuFolderIcons")};
    const KConfigGroup settings{config, QStringLiteral("PresetMenuFolderSettings")};
    QStringList paths;
    for (const auto &path : catalog.readEntry("Paths", QStringList{})) {
        if (validMenuFolderPath(path))
            appendUnique(paths, menuFolderPrefixes(path));
    }
    for (const auto &entry : entries()) {
        const auto path = entry.toMap().value(QStringLiteral("menuFolder")).toString();
        if (validMenuFolderPath(path))
            appendUnique(paths, menuFolderPrefixes(path));
    }

    QVariantList result;
    result.reserve(paths.size());
    for (const auto &path : paths) {
        const auto key = hash(path.toUtf8());
        const auto icon = icons.readEntry(key, QString{});
        const KConfigGroup folderSettings{&settings, key};
        result.append(QVariantMap{{QStringLiteral("path"), path},
                                  {QStringLiteral("name"), path.section(QLatin1Char('/'), -1)},
                                  {QStringLiteral("icon"), icon},
                                  {QStringLiteral("iconIsImage"), windowsTerminalIconUsesImage(icon)},
                                  {QStringLiteral("allowEmpty"), folderSettings.readEntry("AllowEmpty", true)},
                                  {QStringLiteral("inlineSingleEntry"), folderSettings.readEntry("InlineSingleEntry", false)}});
    }
    return result;
}

QStringList TerminalPresets::menuFolders() const
{
    QStringList result;
    for (const auto &entry : menuFolderEntries())
        result.append(entry.toMap().value(QStringLiteral("path")).toString());
    return result;
}

bool TerminalPresets::hasImportedWindowsTerminalMenu() const
{
    const auto config = KSharedConfig::openConfig(QStringLiteral("kwingterminalrc"), KConfig::NoGlobals);
    return KConfigGroup{config, QStringLiteral("ImportedWindowsTerminalMenu")}.hasKey("Tree");
}

QVariantList TerminalPresets::importedWindowsTerminalMenu() const
{
    const auto config = KSharedConfig::openConfig(QStringLiteral("kwingterminalrc"), KConfig::NoGlobals);
    const KConfigGroup group{config, QStringLiteral("ImportedWindowsTerminalMenu")};
    const auto document = QJsonDocument::fromJson(group.readEntry("Tree", QByteArray{}));
    return document.isArray() ? document.array().toVariantList() : QVariantList{};
}

bool TerminalPresets::addMenuFolder(const QString &folder)
{
    const auto normalized = folder.trimmed();
    if (!validMenuFolderPath(normalized))
        return setError(i18n("Enter a folder path of at most 64 characters with non-empty names separated by slashes."));

    const auto config = KSharedConfig::openConfig(QStringLiteral("kwingterminalrc"), KConfig::NoGlobals);
    KConfigGroup catalog{config, QStringLiteral("PresetMenuFolderCatalog")};
    const auto previous = catalog.readEntry("Paths", QStringList{});
    auto paths = previous;
    appendUnique(paths, menuFolderPrefixes(normalized));
    if (paths == previous) {
        setError({});
        return true;
    }
    catalog.writeEntry("Paths", paths);
    if (!syncConfig(*config)) {
        catalog.writeEntry("Paths", previous);
        (void)syncConfig(*config);
        return setError(i18n("The new tab menu folder could not be saved."));
    }

    Q_EMIT changed();
    setError({});
    return true;
}

bool TerminalPresets::removeMenuFolder(const QString &folder)
{
    const auto normalized = folder.trimmed();
    if (!validMenuFolderPath(normalized))
        return setError(i18n("Choose a valid folder path to remove."));
    if (!menuFolders().contains(normalized))
        return setError(i18n("The selected new tab menu folder is no longer available."));

    const auto childPrefix = normalized + QLatin1Char('/');
    for (const auto &entry : entries()) {
        const auto assigned = entry.toMap().value(QStringLiteral("menuFolder")).toString();
        if (assigned == normalized || assigned.startsWith(childPrefix))
            return setError(i18n("Move the presets out of this folder before removing it."));
    }
    for (const auto &path : menuFolders()) {
        if (path.startsWith(childPrefix))
            return setError(i18n("Remove nested folders before removing their parent folder."));
    }

    const auto config = KSharedConfig::openConfig(QStringLiteral("kwingterminalrc"), KConfig::NoGlobals);
    KConfigGroup catalog{config, QStringLiteral("PresetMenuFolderCatalog")};
    auto paths = catalog.readEntry("Paths", QStringList{});
    const auto previousPaths = paths;
    paths.removeAll(normalized);
    if (paths == previousPaths)
        return setError(i18n("The selected new tab menu folder is no longer available."));

    KConfigGroup icons{config, QStringLiteral("PresetMenuFolderIcons")};
    KConfigGroup settings{config, QStringLiteral("PresetMenuFolderSettings")};
    const auto key = hash(normalized.toUtf8());
    const auto previousIcon = icons.readEntry(key, QString{});
    KConfigGroup folderSettings{&settings, key};
    const auto hadAllowEmpty = folderSettings.hasKey("AllowEmpty");
    const auto previousAllowEmpty = folderSettings.readEntry("AllowEmpty", true);
    const auto hadInline = folderSettings.hasKey("InlineSingleEntry");
    const auto previousInline = folderSettings.readEntry("InlineSingleEntry", false);

    catalog.writeEntry("Paths", paths);
    icons.deleteEntry(key);
    folderSettings.deleteGroup();
    if (!syncConfig(*config)) {
        catalog.writeEntry("Paths", previousPaths);
        if (!previousIcon.isEmpty())
            icons.writeEntry(key, previousIcon);
        if (hadAllowEmpty)
            folderSettings.writeEntry("AllowEmpty", previousAllowEmpty);
        if (hadInline)
            folderSettings.writeEntry("InlineSingleEntry", previousInline);
        (void)syncConfig(*config);
        return setError(i18n("The new tab menu folder could not be removed."));
    }

    Q_EMIT changed();
    setError({});
    return true;
}

bool TerminalPresets::setMenuFolderForPreset(const QString &name, const QString &folder)
{
    const auto selected = preset(name);
    if (!selected)
        return setError(i18n("Choose an existing preset before assigning a menu folder."));

    const auto normalized = folder.trimmed();
    if (!normalized.isEmpty() && !validMenuFolderPath(normalized)) {
        return setError(i18n("Enter a folder path of at most 64 characters with non-empty names separated by slashes."));
    }

    const auto config = KSharedConfig::openConfig(QStringLiteral("kwingterminalrc"), KConfig::NoGlobals);
    KConfigGroup menuFolders{config, QStringLiteral("PresetMenuFolders")};
    KConfigGroup catalog{config, QStringLiteral("PresetMenuFolderCatalog")};
    const auto previous = menuFolders.readEntry(selected->id, QString{});
    const auto previousPaths = catalog.readEntry("Paths", QStringList{});
    auto paths = previousPaths;
    if (!normalized.isEmpty())
        appendUnique(paths, menuFolderPrefixes(normalized));
    if (previous == normalized && paths == previousPaths) {
        setError({});
        return true;
    }
    if (normalized.isEmpty())
        menuFolders.deleteEntry(selected->id);
    else
        menuFolders.writeEntry(selected->id, normalized);
    catalog.writeEntry("Paths", paths);
    if (!syncConfig(*config)) {
        if (previous.isEmpty())
            menuFolders.deleteEntry(selected->id);
        else
            menuFolders.writeEntry(selected->id, previous);
        catalog.writeEntry("Paths", previousPaths);
        (void)syncConfig(*config);
        return setError(i18n("The preset menu folder could not be saved."));
    }

    Q_EMIT changed();
    setError({});
    return true;
}

bool TerminalPresets::setMenuFolderIconForPreset(const QString &name, const QString &icon)
{
    const auto selected = preset(name);
    if (!selected)
        return setError(i18n("Choose an existing preset before changing its folder icon."));

    const auto config = KSharedConfig::openConfig(QStringLiteral("kwingterminalrc"), KConfig::NoGlobals);
    const KConfigGroup menuFolders{config, QStringLiteral("PresetMenuFolders")};
    const auto folder = menuFolders.readEntry(selected->id, QString{});
    if (folder.isEmpty())
        return setError(i18n("Assign the preset to a folder before changing its folder icon."));
    return setMenuFolderIcon(folder, icon);
}

bool TerminalPresets::setMenuFolderIcon(const QString &folder, const QString &icon)
{
    const auto normalized = folder.trimmed();
    if (!validMenuFolderPath(normalized) || !menuFolders().contains(normalized))
        return setError(i18n("Choose an existing new tab menu folder before changing its icon."));
    if (!validWindowsTerminalIcon(icon))
        return setError(i18n("Enter an icon name or a supported local image path."));

    const auto config = KSharedConfig::openConfig(QStringLiteral("kwingterminalrc"), KConfig::NoGlobals);
    KConfigGroup menuFolderIcons{config, QStringLiteral("PresetMenuFolderIcons")};
    const auto key = hash(normalized.toUtf8());
    const auto previous = menuFolderIcons.readEntry(key, QString{});
    if (previous == icon) {
        setError({});
        return true;
    }
    if (icon.isEmpty())
        menuFolderIcons.deleteEntry(key);
    else
        menuFolderIcons.writeEntry(key, icon);
    if (!syncConfig(*config)) {
        if (previous.isEmpty())
            menuFolderIcons.deleteEntry(key);
        else
            menuFolderIcons.writeEntry(key, previous);
        (void)syncConfig(*config);
        return setError(i18n("The preset folder icon could not be saved."));
    }

    Q_EMIT changed();
    setError({});
    return true;
}

bool TerminalPresets::setMenuFolderOptionsForPreset(const QString &name, bool allowEmpty, bool inlineSingleEntry)
{
    const auto selected = preset(name);
    if (!selected)
        return setError(i18n("Choose an existing preset before changing its folder options."));

    const auto config = KSharedConfig::openConfig(QStringLiteral("kwingterminalrc"), KConfig::NoGlobals);
    const KConfigGroup menuFolders{config, QStringLiteral("PresetMenuFolders")};
    const auto folder = menuFolders.readEntry(selected->id, QString{});
    if (folder.isEmpty())
        return setError(i18n("Assign the preset to a folder before changing folder options."));
    return setMenuFolderOptions(folder, allowEmpty, inlineSingleEntry);
}

bool TerminalPresets::setMenuFolderOptions(const QString &folder, bool allowEmpty, bool inlineSingleEntry)
{
    const auto normalized = folder.trimmed();
    if (!validMenuFolderPath(normalized) || !menuFolders().contains(normalized))
        return setError(i18n("Choose an existing new tab menu folder before changing its options."));

    const auto config = KSharedConfig::openConfig(QStringLiteral("kwingterminalrc"), KConfig::NoGlobals);
    KConfigGroup menuFolderSettings{config, QStringLiteral("PresetMenuFolderSettings")};
    KConfigGroup folderSettings{&menuFolderSettings, hash(normalized.toUtf8())};
    const auto previousAllowEmpty = folderSettings.readEntry("AllowEmpty", true);
    const auto previousInlineSingleEntry = folderSettings.readEntry("InlineSingleEntry", false);
    if (previousAllowEmpty == allowEmpty && previousInlineSingleEntry == inlineSingleEntry) {
        setError({});
        return true;
    }
    folderSettings.writeEntry("AllowEmpty", allowEmpty);
    folderSettings.writeEntry("InlineSingleEntry", inlineSingleEntry);
    if (!syncConfig(*config)) {
        folderSettings.writeEntry("AllowEmpty", previousAllowEmpty);
        folderSettings.writeEntry("InlineSingleEntry", previousInlineSingleEntry);
        (void)syncConfig(*config);
        return setError(i18n("The preset folder options could not be saved."));
    }

    Q_EMIT changed();
    setError({});
    return true;
}

bool TerminalPresets::setMenuIconForPreset(const QString &name, const QString &icon)
{
    const auto selected = preset(name);
    if (!selected)
        return setError(i18n("Choose an existing preset before changing its menu icon."));
    if (!validWindowsTerminalIcon(icon))
        return setError(i18n("Enter an icon name or a supported local image path."));

    const auto config = KSharedConfig::openConfig(QStringLiteral("kwingterminalrc"), KConfig::NoGlobals);
    KConfigGroup menuIcons{config, QStringLiteral("PresetMenuIcons")};
    const auto previous = menuIcons.readEntry(selected->id, QString{});
    if (previous == icon) {
        setError({});
        return true;
    }
    if (icon.isEmpty())
        menuIcons.deleteEntry(selected->id);
    else
        menuIcons.writeEntry(selected->id, icon);
    if (!syncConfig(*config)) {
        if (previous.isEmpty())
            menuIcons.deleteEntry(selected->id);
        else
            menuIcons.writeEntry(selected->id, previous);
        (void)syncConfig(*config);
        return setError(i18n("The new tab menu icon could not be saved."));
    }

    Q_EMIT changed();
    setError({});
    return true;
}

bool TerminalPresets::setMenuSeparatorBeforePreset(const QString &name, bool separatorBefore)
{
    const auto selected = preset(name);
    if (!selected)
        return setError(i18n("Choose an existing preset before changing its menu separator."));

    const auto config = KSharedConfig::openConfig(QStringLiteral("kwingterminalrc"), KConfig::NoGlobals);
    KConfigGroup menuSeparators{config, QStringLiteral("PresetMenuSeparators")};
    const auto previous = menuSeparators.readEntry(selected->id, false);
    if (previous == separatorBefore) {
        setError({});
        return true;
    }
    if (separatorBefore)
        menuSeparators.writeEntry(selected->id, true);
    else
        menuSeparators.deleteEntry(selected->id);
    if (!syncConfig(*config)) {
        if (previous)
            menuSeparators.writeEntry(selected->id, true);
        else
            menuSeparators.deleteEntry(selected->id);
        (void)syncConfig(*config);
        return setError(i18n("The new tab menu separator could not be saved."));
    }

    Q_EMIT changed();
    setError({});
    return true;
}

bool TerminalPresets::movePresetMenuEntry(const QString &name, int delta)
{
    if (delta != -1 && delta != 1)
        return setError(i18n("Choose whether to move the preset up or down by one position."));

    const auto currentEntries = visibleEntries();
    qsizetype source = -1;
    for (qsizetype index = 0; index < currentEntries.size(); ++index) {
        if (currentEntries.at(index).toMap().value(QStringLiteral("name")).toString() == name) {
            source = index;
            break;
        }
    }
    if (source < 0)
        return setError(i18n("Choose a visible preset to reorder."));

    const auto target = source + delta;
    if (target < 0 || target >= currentEntries.size()) {
        setError({});
        return false;
    }

    auto reorderedEntries = currentEntries;
    reorderedEntries.swapItemsAt(source, target);

    const auto config = KSharedConfig::openConfig(QStringLiteral("kwingterminalrc"), KConfig::NoGlobals);
    KConfigGroup menuOrder{config, QStringLiteral("PresetMenuOrder")};
    QStringList ids{};
    QList<int> previousOrders{};
    ids.reserve(reorderedEntries.size());
    previousOrders.reserve(reorderedEntries.size());
    for (const auto &entry : reorderedEntries) {
        const auto id = entry.toMap().value(QStringLiteral("id")).toString();
        ids.append(id);
        previousOrders.append(menuOrder.readEntry(id, -1));
    }
    for (qsizetype index = 0; index < ids.size(); ++index)
        menuOrder.writeEntry(ids.at(index), static_cast<int>(index));

    if (!syncConfig(*config)) {
        for (qsizetype index = 0; index < ids.size(); ++index) {
            if (previousOrders.at(index) < 0)
                menuOrder.deleteEntry(ids.at(index));
            else
                menuOrder.writeEntry(ids.at(index), previousOrders.at(index));
        }
        (void)syncConfig(*config);
        return setError(i18n("The new tab menu order could not be saved."));
    }

    Q_EMIT changed();
    setError({});
    return true;
}

QVariantList TerminalPresets::visibleEntries() const
{
    QVariantList result{};
    const auto allEntries = entries();
    QList<QPair<int, QVariantMap>> ordered{};
    ordered.reserve(allEntries.size());
    for (qsizetype index = 0; index < allEntries.size(); ++index) {
        auto entry = allEntries.at(index).toMap();
        if (entry.value(QStringLiteral("hidden")).toBool())
            continue;
        const auto configuredOrder = entry.value(QStringLiteral("menuOrder")).toInt();
        const auto effectiveOrder = configuredOrder >= 0 ? configuredOrder : 1'000'000 + static_cast<int>(index);
        ordered.append(qMakePair(effectiveOrder, std::move(entry)));
    }
    std::stable_sort(ordered.begin(), ordered.end(), [](const auto &left, const auto &right) {
        return left.first < right.first;
    });
    for (auto &entry : ordered)
        result.append(std::move(entry.second));
    return result;
}

std::optional<TerminalPreset> TerminalPresets::preset(const QString &name) const
{
    const auto found = std::find_if(m_presets.cbegin(), m_presets.cend(), [&name](const auto &preset) {
        return preset.name == name;
    });

    return found != m_presets.cend() ? std::optional<TerminalPreset>(*found) : std::nullopt;
}

std::optional<TerminalPreset> TerminalPresets::presetById(const QString &id) const
{
    const auto found = std::find_if(m_presets.cbegin(), m_presets.cend(), [&id](const auto &preset) {
        return preset.id == id;
    });

    return found != m_presets.cend() ? std::optional<TerminalPreset>(*found) : std::nullopt;
}

QString TerminalPresets::errorString() const
{
    return m_error;
}

bool TerminalPresets::setError(const QString &error)
{
    if (m_error != error) {
        m_error = error;

        Q_EMIT errorChanged();
    }

    return false;
}

void TerminalPresets::refresh()
{
    TerminalPreset builtin;
    builtin.id = m_settings->defaultDefaultPresetValue();
    builtin.name = builtinPresetName();
    QList<TerminalPreset> presets{builtin};
    const QStringList directories{
        QStandardPaths::locateAll(QStandardPaths::GenericDataLocation, QStringLiteral("kwi/presets"), QStandardPaths::LocateDirectory)};

    for (const QString &directory : directories) {
        const QFileInfoList files{QDir(directory).entryInfoList({QStringLiteral("*.preset")}, QDir::Files | QDir::Readable, QDir::Name)};

        for (const auto &file : files) {
            auto candidate = readPreset(file.absoluteFilePath());

            if (!candidate || std::any_of(presets.cbegin(), presets.cend(), [&candidate](const auto &existing) {
                    return candidate->name == existing.name;
                })) {
                continue;
            }

            presets.append(std::move(*candidate));
        }
    }

    std::sort(presets.begin() + 1, presets.end(), [](const auto &left, const auto &right) {
        return QString::localeAwareCompare(left.name, right.name) < 0;
    });

    const auto previousDefault = defaultPresetName();
    m_presets = std::move(presets);

    Q_EMIT changed();

    if (defaultPresetName() != previousDefault) {
        Q_EMIT defaultPresetNameChanged();
    }
}

bool TerminalPresets::savePreset(const QString &name,
                                 const LaunchSettings &launch,
                                 bool replaceExisting,
                                 const QString &colorScheme,
                                 const QString &fontFamily,
                                 qreal fontPointSize,
                                 qreal backgroundOpacity,
                                 const QString &lightColorScheme,
                                 const QString &darkColorScheme,
                                 const QString &unfocusedColorScheme,
                                 const QString &unfocusedLightColorScheme,
                                 const QString &unfocusedDarkColorScheme,
                                 int fontWeight,
                                 const QVariantMap &fontFeatures,
                                 const QVariantMap &fontAxes,
                                 qreal unfocusedBackgroundOpacity,
                                 const QString &padding,
                                 const QString &scrollbarState,
                                 const TerminalBackgroundImage &backgroundImage,
                                 bool unfocusedBackgroundImageOverride,
                                 const TerminalBackgroundImage &unfocusedBackgroundImage,
                                 const QString &intenseTextStyle,
                                 const QString &cursorShape,
                                 int cursorHeight,
                                 const QString &unfocusedCursorShape,
                                 int unfocusedCursorHeight,
                                 const QString &tabColor,
                                 const QString &tabTitle,
                                 bool suppressApplicationTitle,
                                 bool hidden,
                                 const QString &icon,
                                 int useAcrylic,
                                 int unfocusedUseAcrylic,
                                 int retroTerminalEffect,
                                 int unfocusedRetroTerminalEffect)
{
    if (!validName(name) || name == builtinPresetName()) {
        // i18n: System Shell is the reserved storage identifier and must remain untranslated.
        return setError(i18n("Choose a preset name of 1–80 characters other than System Shell."));
    }

    QString error{};

    if (!validateLaunchSettings(launch, &error)
        || !validAppearance(colorScheme,
                            fontFamily,
                            fontPointSize,
                            backgroundOpacity,
                            lightColorScheme,
                            darkColorScheme,
                            unfocusedColorScheme,
                            unfocusedLightColorScheme,
                            unfocusedDarkColorScheme,
                            fontWeight,
                            fontFeatures,
                            fontAxes,
                            unfocusedBackgroundOpacity,
                            padding,
                            scrollbarState,
                            backgroundImage,
                            unfocusedBackgroundImageOverride,
                            unfocusedBackgroundImage,
                            intenseTextStyle,
                            cursorShape,
                            cursorHeight,
                            unfocusedCursorShape,
                            unfocusedCursorHeight,
                            useAcrylic,
                            unfocusedUseAcrylic,
                            retroTerminalEffect,
                            unfocusedRetroTerminalEffect)
        || !validWindowsTerminalTabColor(tabColor) || !validWindowsTerminalTabTitle(tabTitle) || !validWindowsTerminalIcon(icon)) {
        if (error.isEmpty())
            error = i18n("Choose valid terminal appearance settings.");
        return setError(error);
    }

    if (!QDir{}.mkpath(userDirectory())) {
        return setError(i18n("The terminal preset directory could not be created."));
    }

    QLockFile lock(QDir(userDirectory()).filePath(QStringLiteral(".presets.lock")));
    if (!lock.tryLock(0))
        return setError(i18n("Another preset change is in progress. Try again."));
    refresh();
    const auto current = preset(name);
    if (current && !replaceExisting)
        return setError(i18n("A preset with this name already exists."));
    if (current && !current->editable)
        return setError(i18n("Make a copy to customize an installed terminal preset."));

    const QString path{current ? current->path
                               : userDirectory() + QLatin1Char('/') + QUuid::createUuid().toString(QUuid::WithoutBraces) + QStringLiteral(".preset")};

    if (!writePreset(path,
                     name,
                     launch,
                     colorScheme,
                     fontFamily,
                     fontPointSize,
                     backgroundOpacity,
                     lightColorScheme,
                     darkColorScheme,
                     unfocusedColorScheme,
                     unfocusedLightColorScheme,
                     unfocusedDarkColorScheme,
                     fontWeight,
                     fontFeatures,
                     fontAxes,
                     unfocusedBackgroundOpacity,
                     padding,
                     scrollbarState,
                     backgroundImage,
                     unfocusedBackgroundImageOverride,
                     unfocusedBackgroundImage,
                     intenseTextStyle,
                     cursorShape,
                     cursorHeight,
                     unfocusedCursorShape,
                     unfocusedCursorHeight,
                     tabColor,
                     tabTitle,
                     suppressApplicationTitle,
                     hidden,
                     icon,
                     useAcrylic,
                     unfocusedUseAcrylic,
                     retroTerminalEffect,
                     unfocusedRetroTerminalEffect)) {
        return setError(i18n("The terminal preset could not be saved."));
    }

    refresh();
    setError({});

    return true;
}

bool TerminalPresets::updatePreset(const QString &name,
                                   const QString &newName,
                                   const LaunchSettings &launch,
                                   const QString &colorScheme,
                                   const QString &fontFamily,
                                   qreal fontPointSize,
                                   qreal backgroundOpacity,
                                   const QString &lightColorScheme,
                                   const QString &darkColorScheme,
                                   const QString &unfocusedColorScheme,
                                   const QString &unfocusedLightColorScheme,
                                   const QString &unfocusedDarkColorScheme,
                                   int fontWeight,
                                   const QVariantMap &fontFeatures,
                                   const QVariantMap &fontAxes,
                                   qreal unfocusedBackgroundOpacity,
                                   const QString &padding,
                                   const QString &scrollbarState,
                                   const TerminalBackgroundImage &backgroundImage,
                                   bool unfocusedBackgroundImageOverride,
                                   const TerminalBackgroundImage &unfocusedBackgroundImage,
                                   const QString &intenseTextStyle,
                                   const QString &cursorShape,
                                   int cursorHeight,
                                   const QString &unfocusedCursorShape,
                                   int unfocusedCursorHeight,
                                   const QString &tabColor,
                                   const QString &tabTitle,
                                   bool suppressApplicationTitle,
                                   bool hidden,
                                   const QString &icon,
                                   int useAcrylic,
                                   int unfocusedUseAcrylic,
                                   int retroTerminalEffect,
                                   int unfocusedRetroTerminalEffect)
{
    QLockFile lock(QDir(userDirectory()).filePath(QStringLiteral(".presets.lock")));
    if (!lock.tryLock(0))
        return setError(i18n("Another preset change is in progress. Try again."));
    refresh();
    const auto current = preset(name);

    if (!current || !current->editable || !validName(newName) || (name != newName && preset(newName))) {
        return setError(i18n("Choose a unique name for a user-owned terminal preset."));
    }

    QString error{};

    if (!validateLaunchSettings(launch, &error)
        || !validAppearance(colorScheme,
                            fontFamily,
                            fontPointSize,
                            backgroundOpacity,
                            lightColorScheme,
                            darkColorScheme,
                            unfocusedColorScheme,
                            unfocusedLightColorScheme,
                            unfocusedDarkColorScheme,
                            fontWeight,
                            fontFeatures,
                            fontAxes,
                            unfocusedBackgroundOpacity,
                            padding,
                            scrollbarState,
                            backgroundImage,
                            unfocusedBackgroundImageOverride,
                            unfocusedBackgroundImage,
                            intenseTextStyle,
                            cursorShape,
                            cursorHeight,
                            unfocusedCursorShape,
                            unfocusedCursorHeight,
                            useAcrylic,
                            unfocusedUseAcrylic,
                            retroTerminalEffect,
                            unfocusedRetroTerminalEffect)
        || !validWindowsTerminalTabColor(tabColor) || !validWindowsTerminalTabTitle(tabTitle) || !validWindowsTerminalIcon(icon)) {
        if (error.isEmpty())
            error = i18n("Choose valid terminal appearance settings.");
        return setError(error);
    }

    if (!writePreset(current->path,
                     newName,
                     launch,
                     colorScheme,
                     fontFamily,
                     fontPointSize,
                     backgroundOpacity,
                     lightColorScheme,
                     darkColorScheme,
                     unfocusedColorScheme,
                     unfocusedLightColorScheme,
                     unfocusedDarkColorScheme,
                     fontWeight,
                     fontFeatures,
                     fontAxes,
                     unfocusedBackgroundOpacity,
                     padding,
                     scrollbarState,
                     backgroundImage,
                     unfocusedBackgroundImageOverride,
                     unfocusedBackgroundImage,
                     intenseTextStyle,
                     cursorShape,
                     cursorHeight,
                     unfocusedCursorShape,
                     unfocusedCursorHeight,
                     tabColor,
                     tabTitle,
                     suppressApplicationTitle,
                     hidden,
                     icon,
                     useAcrylic,
                     unfocusedUseAcrylic,
                     retroTerminalEffect,
                     unfocusedRetroTerminalEffect)) {
        return setError(i18n("The terminal preset could not be saved."));
    }

    refresh();
    setError({});

    return true;
}

bool TerminalPresets::removePreset(const QString &name)
{
    QLockFile lock(QDir(userDirectory()).filePath(QStringLiteral(".presets.lock")));
    if (!lock.tryLock(0))
        return setError(i18n("Another preset change is in progress. Try again."));
    refresh();
    const auto current = preset(name);

    if (!current || !current->editable || !QFile::remove(current->path)) {
        return setError(i18n("Only user-owned terminal presets can be removed."));
    }

    refresh();

    if (m_settings->defaultPreset() == current->id) {
        // A missing preset always resolves to System Shell, including when an
        // administrator has locked the default selection in KConfig.
        if (!m_settings->isDefaultPresetImmutable()) {
            setDefaultPreset(builtinPresetName());
        }
    }

    setError({});

    return true;
}

QVariantMap TerminalPresets::reviewPresetImport(const QUrl &url) const
{
    const auto bytes = readImport(url);
    const auto suffix = QFileInfo(url.toLocalFile()).suffix();
    if (suffix.compare(QLatin1String("yaml"), Qt::CaseInsensitive) == 0
        || suffix.compare(QLatin1String("yml"), Qt::CaseInsensitive) == 0) {
        return {{QStringLiteral("valid"), false},
                {QStringLiteral("sourceFormat"), QStringLiteral("Tabby")},
                {QStringLiteral("profiles"), tabbyProfileChoices(bytes)},
                {QStringLiteral("revision"), hash(bytes)}};
    }
    if (suffix.compare(QLatin1String("csv"), Qt::CaseInsensitive) == 0) {
        return {{QStringLiteral("valid"), false},
                {QStringLiteral("sourceFormat"), QStringLiteral("Termius")},
                {QStringLiteral("profiles"), termiusHostChoices(bytes)},
                {QStringLiteral("revision"), hash(bytes)}};
    }
    const auto document = parseJsonc(bytes);
    const auto root = document && document->isObject() ? document->object() : QJsonObject{};
    if (root.value(QStringLiteral("profiles")).isObject())
        return {{QStringLiteral("valid"), false},
                {QStringLiteral("sourceFormat"), QStringLiteral("Windows Terminal")},
                {QStringLiteral("profiles"), windowsTerminalProfileChoices(bytes)},
                {QStringLiteral("revision"), hash(bytes)}};
    const auto incoming = QFileInfo(url.toLocalFile()).suffix().compare(QLatin1String("conf"), Qt::CaseInsensitive) == 0
        ? decodeKittyImport(bytes, url.toLocalFile())
        : decodeImport(bytes);
    if (!incoming) {
        const auto openSshHosts = parseOpenSshConfigImport(bytes, url.toLocalFile());
        if (openSshHosts)
            return {{QStringLiteral("valid"), false},
                    {QStringLiteral("sourceFormat"), QStringLiteral("OpenSSH")},
                    {QStringLiteral("profiles"), openSshHostChoices(bytes, url.toLocalFile())},
                    {QStringLiteral("revision"), openSshHosts->constFirst().sourceRevision}};
        return {{QStringLiteral("valid"), false}};
    }
    auto review = summary(incoming->name,
                          incoming->launch,
                          incoming->environmentCount,
                          incoming->colorScheme,
                          incoming->fontFamily,
                          incoming->fontPointSize,
                          incoming->backgroundOpacity,
                          incoming->lightColorScheme,
                          incoming->darkColorScheme,
                          incoming->sourceFormat,
                          incoming->sourceDirectory,
                          incoming->omittedFields,
                          incoming->windowsTerminalPalettes,
                          incoming->windowsTerminalPaletteOverrides,
                          incoming->unfocusedColorScheme,
                          incoming->unfocusedLightColorScheme,
                          incoming->unfocusedDarkColorScheme,
                          incoming->fontWeight,
                          incoming->fontFeatures,
                          incoming->fontAxes,
                          incoming->unfocusedBackgroundOpacity,
                          incoming->padding,
                          incoming->scrollbarState,
                          incoming->backgroundImage,
                          incoming->unfocusedBackgroundImageOverride,
                          incoming->unfocusedBackgroundImage,
                          incoming->intenseTextStyle,
                          incoming->cursorShape,
                          incoming->cursorHeight,
                          incoming->unfocusedCursorShape,
                          incoming->unfocusedCursorHeight,
                          incoming->tabColor,
                          incoming->tabTitle,
                          incoming->suppressApplicationTitle,
                          incoming->hidden,
                          incoming->useAcrylic,
                          incoming->unfocusedUseAcrylic,
                          incoming->retroTerminalEffect,
                          incoming->unfocusedRetroTerminalEffect);
    review.insert(QStringLiteral("icon"), incoming->icon);
    review.insert(QStringLiteral("useAcrylic"), incoming->useAcrylic);
    review.insert(QStringLiteral("unfocusedUseAcrylic"), incoming->unfocusedUseAcrylic);
    review.insert(QStringLiteral("retroTerminalEffect"), incoming->retroTerminalEffect);
    review.insert(QStringLiteral("unfocusedRetroTerminalEffect"), incoming->unfocusedRetroTerminalEffect);
    review.insert(QStringLiteral("iconIsImage"), windowsTerminalIconUsesImage(incoming->icon));
    if (!incoming->icon.isEmpty())
        review.insert(QStringLiteral("hasAppearance"), true);
    review.insert(QStringLiteral("kittyPaletteAvailable"), incoming->kittyPaletteAvailable);
    review.insert(QStringLiteral("kittyPalette"), incoming->kittyPalette);
    if (incoming->kittyPaletteAvailable)
        review.insert(QStringLiteral("hasAppearance"), true);
    review.insert(QStringLiteral("profileKeyboardMappings"), incoming->profileKeyboardMappings.toVariantList());
    review.insert(QStringLiteral("profileKeyboardMappingCount"), incoming->profileKeyboardMappings.size());
    review.insert(QStringLiteral("hasProfileKeyboardMappings"), incoming->hasProfileKeyboardMappings
                      && !incoming->profileKeyboardMappings.isEmpty());
    review.insert(QStringLiteral("kittyCustomModes"), incoming->kittyCustomModes.toVariantList());
    review.insert(QStringLiteral("kittyCustomModeCount"), incoming->kittyCustomModes.size());
    review.insert(QStringLiteral("hasKittyCustomModes"), incoming->hasKittyCustomModes && !incoming->kittyCustomModes.isEmpty());
    QStringList portablePaletteNames;
    for (auto it = incoming->portablePalettes.cbegin(); it != incoming->portablePalettes.cend(); ++it)
        portablePaletteNames.append(it.value().toMap().value(QStringLiteral("name")).toString());
    review.insert(QStringLiteral("portablePaletteNames"), portablePaletteNames);
    review.insert(QStringLiteral("portablePaletteCount"), portablePaletteNames.size());
    review.insert(QStringLiteral("revision"), hash(bytes));
    review.insert(QStringLiteral("conflict"), preset(incoming->name).has_value());
    return review;
}
QVariantMap TerminalPresets::reviewWindowsTerminalProfile(const QUrl &url, const QString &profileId) const
{
    const auto bytes = readImport(url);
    const auto imported = decodeWindowsTerminalProfile(bytes, profileId, url.toLocalFile());
    if (!imported)
        return {{QStringLiteral("valid"), false},
                {QStringLiteral("sourceFormat"), QStringLiteral("Windows Terminal")},
                {QStringLiteral("profiles"), windowsTerminalProfileChoices(bytes)}};
    auto review = summary(imported->name,
                          imported->launch,
                          imported->environmentCount,
                          {},
                          imported->fontFamily,
                          imported->fontPointSize,
                          imported->backgroundOpacity,
                          {},
                          {},
                          imported->sourceFormat,
                          imported->sourceDirectory,
                          imported->omittedFields,
                          imported->windowsTerminalPalettes,
                          imported->windowsTerminalPaletteOverrides,
                          {}, {}, {}, imported->fontWeight, imported->fontFeatures, imported->fontAxes,
                          imported->unfocusedBackgroundOpacity, imported->padding, imported->scrollbarState, imported->backgroundImage,
                          imported->unfocusedBackgroundImageOverride, imported->unfocusedBackgroundImage, imported->intenseTextStyle,
                          imported->cursorShape, imported->cursorHeight, imported->unfocusedCursorShape, imported->unfocusedCursorHeight,
                          imported->tabColor, imported->tabTitle, imported->suppressApplicationTitle, imported->hidden,
                          imported->useAcrylic, imported->unfocusedUseAcrylic,
                          imported->retroTerminalEffect, imported->unfocusedRetroTerminalEffect);
    review.insert(QStringLiteral("icon"), imported->icon);
    review.insert(QStringLiteral("useAcrylic"), imported->useAcrylic);
    review.insert(QStringLiteral("unfocusedUseAcrylic"), imported->unfocusedUseAcrylic);
    review.insert(QStringLiteral("retroTerminalEffect"), imported->retroTerminalEffect);
    review.insert(QStringLiteral("unfocusedRetroTerminalEffect"), imported->unfocusedRetroTerminalEffect);
    review.insert(QStringLiteral("profileBackgroundImageAcrossWindow"), imported->profileBackgroundImageAcrossWindow);
    review.insert(QStringLiteral("tabWidthMode"), imported->tabWidthMode);
    review.insert(QStringLiteral("newTabPosition"), imported->newTabPosition);
    review.insert(QStringLiteral("showTabsInTitlebar"), imported->showTabsInTitlebar);
    review.insert(QStringLiteral("showTabsFullscreen"), imported->showTabsFullscreen);
    review.insert(QStringLiteral("showTerminalTitleInTitlebar"), imported->showTerminalTitleInTitlebar);
    review.insert(QStringLiteral("useAcrylicInTabRow"), imported->useAcrylicInTabRow);
    review.insert(QStringLiteral("alwaysShowTabs"), imported->alwaysShowTabs);
    review.insert(QStringLiteral("confirmCloseAllTabs"), imported->confirmCloseAllTabs);
    review.insert(QStringLiteral("alwaysOnTop"), imported->alwaysOnTop);
    review.insert(QStringLiteral("iconIsImage"), windowsTerminalIconUsesImage(imported->icon));
    if (!imported->icon.isEmpty())
        review.insert(QStringLiteral("hasAppearance"), true);
    review.insert(QStringLiteral("windowsTerminalSchemeNames"), imported->windowsTerminalSchemeNames);
    if (!imported->windowsTerminalSchemeNames.isEmpty())
        review.insert(QStringLiteral("hasAppearance"), true);
    review.insert(QStringLiteral("profileId"), imported->profileId);
    review.insert(QStringLiteral("revision"), hash(bytes));
    review.insert(QStringLiteral("profiles"), windowsTerminalProfileChoices(bytes));
    review.insert(QStringLiteral("conflict"), preset(imported->name).has_value());
    return review;
}

QVariantMap TerminalPresets::reviewTabbyProfile(const QUrl &url, const QString &profileId) const
{
    const auto bytes = readImport(url);
    const auto imported = decodeTabbyImport(bytes, profileId);
    if (!imported)
        return {{QStringLiteral("valid"), false},
                {QStringLiteral("sourceFormat"), QStringLiteral("Tabby SSH")},
                {QStringLiteral("profiles"), tabbyProfileChoices(bytes)},
                {QStringLiteral("revision"), hash(bytes)}};
    auto review = summary(imported->name, imported->launch, 0, {}, {}, 0, -1, {}, {}, imported->sourceFormat, {}, imported->omittedFields);
    review.insert(QStringLiteral("profileId"), profileId);
    review.insert(QStringLiteral("revision"), hash(bytes));
    review.insert(QStringLiteral("conflict"), preset(imported->name).has_value());
    return review;
}
QVariantMap TerminalPresets::reviewTermiusHost(const QUrl &url, const QString &profileId) const
{
    const auto bytes = readImport(url);
    const auto imported = decodeTermiusCsvImport(bytes, profileId);
    if (!imported)
        return {{QStringLiteral("valid"), false},
                {QStringLiteral("sourceFormat"), QStringLiteral("Termius Host")},
                {QStringLiteral("profiles"), termiusHostChoices(bytes)},
                {QStringLiteral("revision"), hash(bytes)}};
    auto review = summary(imported->name, imported->launch, 0, {}, {}, 0, -1, {}, {}, imported->sourceFormat, {}, imported->omittedFields);
    review.insert(QStringLiteral("profileId"), profileId);
    review.insert(QStringLiteral("sourceGroup"), imported->menuFolder);
    review.insert(QStringLiteral("hostDestination"), imported->hostDestination);
    review.insert(QStringLiteral("hostGroup"), imported->hostGroup);
    review.insert(QStringLiteral("hostTags"), imported->hostTags);
    review.insert(QStringLiteral("hostTagsOmitted"), imported->hostTagsOmitted);
    review.insert(QStringLiteral("hostProtocol"), imported->hostProtocol);
    review.insert(QStringLiteral("hostPort"), imported->hostPort);
    review.insert(QStringLiteral("revision"), hash(bytes));
    review.insert(QStringLiteral("conflict"), preset(imported->name).has_value());
    return review;
}

QVariantMap TerminalPresets::reviewOpenSshHost(const QUrl &url, const QString &profileId) const
{
    const auto bytes = readImport(url);
    const auto imported = decodeOpenSshHostImport(bytes, profileId, url.toLocalFile());
    if (!imported)
        return {{QStringLiteral("valid"), false},
                {QStringLiteral("sourceFormat"), QStringLiteral("OpenSSH")},
                {QStringLiteral("profiles"), openSshHostChoices(bytes, url.toLocalFile())},
                {QStringLiteral("revision"), openSshSourceRevision(bytes, url.toLocalFile())}};
    auto review = summary(imported->alias, imported->launch, 0, {}, {}, 0, -1, {}, {}, QStringLiteral("OpenSSH"), {}, imported->omittedFields);
    review.insert(QStringLiteral("profileId"), imported->alias);
    review.insert(QStringLiteral("revision"), imported->sourceRevision);
    review.insert(QStringLiteral("conflict"), preset(imported->alias).has_value());
    review.insert(QStringLiteral("routeDetails"), imported->routeDetails);
    review.insert(QStringLiteral("routeLimitations"), imported->routeLimitations);
    return review;
}

QVariantMap TerminalPresets::inspectOpenSshAlias(const QString &alias) const
{
    const QString sourcePath = QDir::home().filePath(QStringLiteral(".ssh/config"));
    return inspectOpenSshAliasFrom(QUrl::fromLocalFile(sourcePath), alias);
}

QVariantMap TerminalPresets::inspectOpenSshAliasFrom(const QUrl &url, const QString &alias) const
{
    if (!WorkflowStore::validDestination(alias) || alias.contains(QLatin1Char('@')) || !url.isLocalFile())
        return {{QStringLiteral("valid"), false}};
    const QString sourcePath = url.toLocalFile();
    const auto bytes = readImport(url);
    const auto imports = bytes.isEmpty() ? std::nullopt : parseOpenSshConfigImport(bytes, sourcePath);
    if (!imports)
        return {{QStringLiteral("valid"), false}, {QStringLiteral("alias"), alias}};
    const auto host = std::find_if(imports->cbegin(), imports->cend(), [&alias](const OpenSshConfigImport &candidate) {
        return candidate.alias.compare(alias, Qt::CaseInsensitive) == 0;
    });
    if (host == imports->cend())
        return {{QStringLiteral("valid"), false}, {QStringLiteral("alias"), alias}};
    return {{QStringLiteral("valid"), true}, {QStringLiteral("alias"), host->alias},
            {QStringLiteral("routeDetails"), host->routeDetails}, {QStringLiteral("routeLimitations"), host->routeLimitations},
            {QStringLiteral("omittedFields"), host->omittedFields}, {QStringLiteral("revision"), host->sourceRevision},
            {QStringLiteral("hostKeyAlias"), host->hostKeyAlias},
            {QStringLiteral("userKnownHostsConfigured"), host->userKnownHostsConfigured},
            {QStringLiteral("globalKnownHostsConfigured"), host->globalKnownHostsConfigured},
            {QStringLiteral("port"), host->port}, {QStringLiteral("portResolved"), host->portResolved}};
}

QVariantMap TerminalPresets::reviewWindowsTerminalMenu(const QUrl &url) const
{
    return reviewWindowsTerminalMenu(url, {}, {});
}
QVariantMap TerminalPresets::reviewWindowsTerminalMenu(const QUrl &url, const QVariantMap &profileMappings) const
{
    return reviewWindowsTerminalMenu(url, profileMappings, {});
}
QVariantMap TerminalPresets::reviewWindowsTerminalMenu(const QUrl &url,
                                                       const QVariantMap &profileMappings,
                                                       const QVariantMap &actionMappings) const
{
    const auto bytes = readImport(url);
    const auto document = parseJsonc(bytes);
    if (!document || !document->isObject())
        return {{QStringLiteral("valid"), false}, {QStringLiteral("sourceFormat"), QStringLiteral("Windows Terminal")}};

    const auto root = document->object();
    const auto profiles = root.value(QStringLiteral("profiles")).toObject();
    const auto profilesValue = profiles.value(QStringLiteral("list"));
    if (!profilesValue.isArray() || profilesValue.toArray().size() > 256)
        return {{QStringLiteral("valid"), false}, {QStringLiteral("sourceFormat"), QStringLiteral("Windows Terminal")}};

    const auto profilesArray = profilesValue.toArray();
    auto menuValue = root.value(QStringLiteral("newTabMenu"));
    if (menuValue.isUndefined())
        menuValue = QJsonArray{QJsonObject{{QStringLiteral("type"), QStringLiteral("remainingProfiles")}}};
    if (!menuValue.isArray() || menuValue.toArray().size() > 512)
        return {{QStringLiteral("valid"), false}, {QStringLiteral("sourceFormat"), QStringLiteral("Windows Terminal")}};

    QHash<QString, QJsonObject> actionsById;
    const auto actionsValue = root.value(QStringLiteral("actions"));
    if (actionsValue.isArray()) {
        for (const auto &value : actionsValue.toArray()) {
            if (!value.isObject())
                continue;
            const auto action = value.toObject();
            const auto id = action.value(QStringLiteral("id"));
            if (id.isString() && !id.toString().trimmed().isEmpty())
                actionsById.insert(id.toString().trimmed(), action);
        }
    }

    QStringList issues;
    QSet<QString> representedProfileIds;
    qsizetype serial = 0;
    const auto sourceDirectory = QFileInfo(url.toLocalFile()).absolutePath();
    const auto normalizeIcon = [&](const QJsonValue &value, const QString &description) {
        if (value.isUndefined() || value.isNull())
            return QString{};
        if (!value.isString() || !validWindowsTerminalIcon(value.toString())) {
            issues.append(i18n("%1 has an invalid icon value.", description));
            return QString{};
        }
        auto icon = value.toString();
        const bool windowsAbsolute = icon.size() > 2 && icon.at(1) == QLatin1Char(':')
            && (icon.at(2) == QLatin1Char('\\') || icon.at(2) == QLatin1Char('/'));
        if (windowsTerminalIconUsesImage(icon) && !icon.isEmpty() && !windowsAbsolute && !QDir::isAbsolutePath(icon)
            && QUrl(icon).scheme().isEmpty())
            icon = QFileInfo(QDir(sourceDirectory).filePath(icon)).absoluteFilePath();
        return icon;
    };
    const auto actionTarget = [](const QJsonValue &command) {
        QString name;
        if (command.isString()) {
            name = command.toString();
        } else if (command.isObject()) {
            const auto object = command.toObject();
            if (!object.value(QStringLiteral("action")).isString())
                return QString{};
            name = object.value(QStringLiteral("action")).toString();

            const auto hasOnlyKeys = [](const QJsonObject &value, const QStringList &allowed) {
                for (auto it = value.begin(); it != value.end(); ++it) {
                    if (!allowed.contains(it.key()))
                        return false;
                }
                return true;
            };
            if (name == QLatin1String("splitPane")) {
                if (!hasOnlyKeys(object, {QStringLiteral("action"), QStringLiteral("split"),
                                          QStringLiteral("splitMode"), QStringLiteral("size")}))
                    return QString{};
                const auto splitValue = object.value(QStringLiteral("split"));
                if (!splitValue.isString())
                    return QString{};
                const auto sizeValue = object.value(QStringLiteral("size"));
                if (!sizeValue.isUndefined() && (!sizeValue.isDouble() || sizeValue.toDouble() != 0.5))
                    return QString{};
                const auto modeValue = object.value(QStringLiteral("splitMode"));
                if (!modeValue.isUndefined() && (!modeValue.isString() || modeValue.toString() != QLatin1String("duplicate")))
                    return QString{};
                const auto split = splitValue.toString();
                const auto duplicate = !modeValue.isUndefined();
                static const QHash<QString, QString> splitTargets{
                    {QStringLiteral("auto"), QStringLiteral("splitAutomaticallyAction")},
                    {QStringLiteral("vertical"), QStringLiteral("splitRightAction")},
                    {QStringLiteral("horizontal"), QStringLiteral("splitDownAction")},
                    {QStringLiteral("left"), QStringLiteral("splitLeftAction")},
                    {QStringLiteral("right"), QStringLiteral("splitRightAction")},
                    {QStringLiteral("up"), QStringLiteral("splitUpAction")},
                    {QStringLiteral("down"), QStringLiteral("splitDownAction")},
                };
                static const QHash<QString, QString> duplicateTargets{
                    {QStringLiteral("auto"), QStringLiteral("duplicatePaneAction")},
                    {QStringLiteral("vertical"), QStringLiteral("duplicatePaneRightAction")},
                    {QStringLiteral("horizontal"), QStringLiteral("duplicatePaneDownAction")},
                    {QStringLiteral("left"), QStringLiteral("duplicatePaneLeftAction")},
                    {QStringLiteral("right"), QStringLiteral("duplicatePaneRightAction")},
                    {QStringLiteral("up"), QStringLiteral("duplicatePaneUpAction")},
                    {QStringLiteral("down"), QStringLiteral("duplicatePaneDownAction")},
                };
                return duplicate ? duplicateTargets.value(split) : splitTargets.value(split);
            }
            if (name == QLatin1String("moveFocus") || name == QLatin1String("resizePane")) {
                if (object.size() != 2 || !object.value(QStringLiteral("direction")).isString())
                    return QString{};
                const auto direction = object.value(QStringLiteral("direction")).toString();
                static const QHash<QString, QString> focusTargets{
                    {QStringLiteral("left"), QStringLiteral("focusPaneLeftAction")},
                    {QStringLiteral("right"), QStringLiteral("focusPaneRightAction")},
                    {QStringLiteral("up"), QStringLiteral("focusPaneUpAction")},
                    {QStringLiteral("down"), QStringLiteral("focusPaneDownAction")},
                    {QStringLiteral("previousInOrder"), QStringLiteral("previousPaneAction")},
                    {QStringLiteral("nextInOrder"), QStringLiteral("nextPaneAction")},
                };
                static const QHash<QString, QString> resizeTargets{
                    {QStringLiteral("left"), QStringLiteral("resizePaneLeftAction")},
                    {QStringLiteral("right"), QStringLiteral("resizePaneRightAction")},
                    {QStringLiteral("up"), QStringLiteral("resizePaneUpAction")},
                    {QStringLiteral("down"), QStringLiteral("resizePaneDownAction")},
                };
                return name == QLatin1String("moveFocus") ? focusTargets.value(direction) : resizeTargets.value(direction);
            }
            if (name == QLatin1String("findMatch")) {
                if (object.size() != 2 || !object.value(QStringLiteral("direction")).isString())
                    return QString{};
                const auto direction = object.value(QStringLiteral("direction")).toString();
                if (direction == QLatin1String("next"))
                    return QStringLiteral("findNextAction");
                if (direction == QLatin1String("prev"))
                    return QStringLiteral("findPreviousAction");
                return QString{};
            }
            if (name == QLatin1String("clearBuffer")) {
                if (object.size() != 2 || object.value(QStringLiteral("clear")).toString() != QLatin1String("scrollback"))
                    return QString{};
                return QStringLiteral("clearHistoryAction");
            }
            if (name == QLatin1String("sendInput")) {
                const auto input = object.value(QStringLiteral("input"));
                if (object.size() != 2 || !input.isString() || input.toString().isEmpty()
                    || input.toString().size() > 8192 || input.toString().contains(QChar::Null))
                    return QString{};
                return QStringLiteral("sendInputReviewAction");
            }
            if (object.size() != 1)
                return QString{};
        } else {
            return QString{};
        }
        static const QHash<QString, QString> targets{
            {QStringLiteral("newTab"), QStringLiteral("newTabAction")},
            {QStringLiteral("newWindow"), QStringLiteral("newWindowAction")},
            {QStringLiteral("closeTab"), QStringLiteral("closeTabAction")},
            {QStringLiteral("duplicateTab"), QStringLiteral("duplicateTabAction")},
            {QStringLiteral("toggleAlwaysOnTop"), QStringLiteral("alwaysOnTopAction")},
            {QStringLiteral("toggleFocusMode"), QStringLiteral("focusModeAction")},
            {QStringLiteral("find"), QStringLiteral("findAction")},
            {QStringLiteral("openSettings"), QStringLiteral("settingsAction")},
            {QStringLiteral("toggleBackgroundOpacity"), QStringLiteral("toggleBackgroundOpacityAction")},
            {QStringLiteral("toggleRetroTerminalEffect"), QStringLiteral("toggleRetroEffectAction")},
            {QStringLiteral("toggleFullscreen"), QStringLiteral("fullscreenAction")},
            {QStringLiteral("quit"), QStringLiteral("applicationQuitAction")},
            {QStringLiteral("closePane"), QStringLiteral("closePaneAction")},
            {QStringLiteral("togglePaneZoom"), QStringLiteral("maximizePaneAction")},
            {QStringLiteral("toggleReadOnlyMode"), QStringLiteral("readOnlyAction")},
            {QStringLiteral("scrollUpPage"), QStringLiteral("scrollPageUpAction")},
            {QStringLiteral("scrollDownPage"), QStringLiteral("scrollPageDownAction")},
            {QStringLiteral("closeOtherTabs"), QStringLiteral("closeOtherTabsAction")},
            {QStringLiteral("closeTabsAfter"), QStringLiteral("closeTabsAfterAction")},
        };
        return targets.value(name);
    };
    const QList<QPair<QString, QString>> actionChoices{
        {QStringLiteral("newTabAction"), i18n("New Tab")},
        {QStringLiteral("newWindowAction"), i18n("New Window")},
        {QStringLiteral("duplicateTabAction"), i18n("Duplicate Tab")},
        {QStringLiteral("closeTabAction"), i18n("Close Tab")},
        {QStringLiteral("closeOtherTabsAction"), i18n("Close Other Tabs")},
        {QStringLiteral("closeTabsAfterAction"), i18n("Close Tabs After Current")},
        {QStringLiteral("quickTerminalAction"), i18n("Quick Terminal")},
        {QStringLiteral("organizeTabsAction"), i18n("Organize Tabs")},
        {QStringLiteral("renameTabAction"), i18n("Rename Tab")},
        {QStringLiteral("nextTabAction"), i18n("Next Tab")},
        {QStringLiteral("previousTabAction"), i18n("Previous Tab")},
        {QStringLiteral("lastUsedTabAction"), i18n("Last Used Tab")},
        {QStringLiteral("moveTabLeftAction"), i18n("Move Tab Left")},
        {QStringLiteral("moveTabRightAction"), i18n("Move Tab Right")},
        {QStringLiteral("detachTabAction"), i18n("Detach Tab")},
        {QStringLiteral("searchTabsAction"), i18n("Search Tabs")},
        {QStringLiteral("actionPickerAction"), i18n("Action Picker")},
        {QStringLiteral("searchPanesAction"), i18n("Search Panes")},
        {QStringLiteral("sendInputReviewAction"), i18n("Review and Send Input")},
        {QStringLiteral("splitRightAction"), i18n("Split Right")},
        {QStringLiteral("splitDownAction"), i18n("Split Below")},
        {QStringLiteral("splitLeftAction"), i18n("Split Left")},
        {QStringLiteral("splitUpAction"), i18n("Split Above")},
        {QStringLiteral("splitAutomaticallyAction"), i18n("Split Automatically")},
        {QStringLiteral("duplicatePaneAction"), i18n("Duplicate Pane")},
        {QStringLiteral("duplicatePaneRightAction"), i18n("Duplicate Pane Right")},
        {QStringLiteral("duplicatePaneDownAction"), i18n("Duplicate Pane Below")},
        {QStringLiteral("duplicatePaneLeftAction"), i18n("Duplicate Pane Left")},
        {QStringLiteral("duplicatePaneUpAction"), i18n("Duplicate Pane Above")},
        {QStringLiteral("closePaneAction"), i18n("Close Pane")},
        {QStringLiteral("maximizePaneAction"), i18n("Toggle Pane Zoom")},
        {QStringLiteral("equalizePanesAction"), i18n("Equalize Panes")},
        {QStringLiteral("detachPaneAction"), i18n("Detach Pane")},
        {QStringLiteral("movePaneToTabAction"), i18n("Move Pane to New Tab")},
        {QStringLiteral("nextPaneAction"), i18n("Next Pane")},
        {QStringLiteral("previousPaneAction"), i18n("Previous Pane")},
        {QStringLiteral("focusPaneLeftAction"), i18n("Focus Pane Left")},
        {QStringLiteral("focusPaneRightAction"), i18n("Focus Pane Right")},
        {QStringLiteral("focusPaneUpAction"), i18n("Focus Pane Up")},
        {QStringLiteral("focusPaneDownAction"), i18n("Focus Pane Down")},
        {QStringLiteral("focusPaneDividerAction"), i18n("Focus Pane Divider")},
        {QStringLiteral("resizePaneLeftAction"), i18n("Move Divider Left")},
        {QStringLiteral("resizePaneRightAction"), i18n("Move Divider Right")},
        {QStringLiteral("resizePaneUpAction"), i18n("Move Divider Up")},
        {QStringLiteral("resizePaneDownAction"), i18n("Move Divider Down")},
        {QStringLiteral("copyAction"), i18n("Copy")},
        {QStringLiteral("pasteAction"), i18n("Paste")},
        {QStringLiteral("pasteSelectionAction"), i18n("Paste Selection")},
        {QStringLiteral("pasteHistoryAction"), i18n("Paste History")},
        {QStringLiteral("selectAllAction"), i18n("Select All")},
        {QStringLiteral("selectionModeAction"), i18n("Selection Mode")},
        {QStringLiteral("saveOutputAction"), i18n("Save Output")},
        {QStringLiteral("saveSelectedOutputAction"), i18n("Save Selected Output")},
        {QStringLiteral("saveRedactedOutputAction"), i18n("Save Redacted Output")},
        {QStringLiteral("printSelectionAction"), i18n("Print Selection")},
        {QStringLiteral("clearHistoryAction"), i18n("Clear History")},
        {QStringLiteral("resetTerminalAction"), i18n("Reset Terminal")},
        {QStringLiteral("findAction"), i18n("Find")},
        {QStringLiteral("findNextAction"), i18n("Find Next")},
        {QStringLiteral("findPreviousAction"), i18n("Find Previous")},
        {QStringLiteral("scrollLineUpAction"), i18n("Scroll Line Up")},
        {QStringLiteral("scrollLineDownAction"), i18n("Scroll Line Down")},
        {QStringLiteral("scrollPageUpAction"), i18n("Scroll Page Up")},
        {QStringLiteral("scrollPageDownAction"), i18n("Scroll Page Down")},
        {QStringLiteral("previousPromptAction"), i18n("Previous Prompt")},
        {QStringLiteral("nextPromptAction"), i18n("Next Prompt")},
        {QStringLiteral("copyCommandOutputAction"), i18n("Copy Command Output")},
        {QStringLiteral("openDirectoryAction"), i18n("Open Directory")},
        {QStringLiteral("openLinkChooserAction"), i18n("Open Link Chooser")},
        {QStringLiteral("quickSelectAction"), i18n("Quick Select")},
        {QStringLiteral("quickSelectWordsAction"), i18n("Quick Select Words")},
        {QStringLiteral("readOnlyAction"), i18n("Toggle Read Only")},
        {QStringLiteral("toggleBackgroundOpacityAction"), i18n("Toggle Background Opacity")},
        {QStringLiteral("toggleRetroEffectAction"), i18n("Toggle Retro Effect")},
        {QStringLiteral("monitorActivityAction"), i18n("Monitor Activity")},
        {QStringLiteral("monitorSilenceAction"), i18n("Monitor Silence")},
        {QStringLiteral("fullscreenAction"), i18n("Toggle Full Screen")},
        {QStringLiteral("focusModeAction"), i18n("Toggle Focus Mode")},
        {QStringLiteral("alwaysOnTopAction"), i18n("Toggle Always on Top")},
        {QStringLiteral("zoomInAction"), i18n("Zoom In")},
        {QStringLiteral("zoomOutAction"), i18n("Zoom Out")},
        {QStringLiteral("resetZoomAction"), i18n("Reset Zoom")},
        {QStringLiteral("autoHideTabBarAction"), i18n("Toggle Automatic Tab Bar Hiding")},
        {QStringLiteral("settingsAction"), i18n("Open Settings")},
        {QStringLiteral("notificationsAction"), i18n("Notifications")},
        {QStringLiteral("applicationQuitAction"), i18n("Quit kwiNG")},
    };
    QVariantList availableActions;
    QHash<QString, QString> availableActionNames;
    availableActions.append(QVariantMap{{QStringLiteral("id"), QString{}},
                                        {QStringLiteral("name"), i18n("Choose an action…")}});
    for (const auto &[id, name] : actionChoices) {
        availableActions.append(QVariantMap{{QStringLiteral("id"), id}, {QStringLiteral("name"), name}});
        availableActionNames.insert(id, name);
    }
    const auto findSourceProfile = [&](const QString &reference) -> std::optional<QPair<QString, QJsonObject>> {
        QList<QPair<QString, QJsonObject>> matches;
        for (qsizetype index = 0; index < profilesArray.size(); ++index) {
            const auto sourceProfile = profilesArray.at(index).toObject();
            const auto name = sourceProfile.value(QStringLiteral("name")).toString();
            const auto guid = sourceProfile.value(QStringLiteral("guid")).toString();
            if (name == reference || (!guid.isEmpty() && guid.compare(reference, Qt::CaseInsensitive) == 0))
                matches.append(qMakePair(windowsTerminalProfileId(sourceProfile, index), sourceProfile));
        }
        return matches.size() == 1 ? std::optional<QPair<QString, QJsonObject>>(matches.first()) : std::nullopt;
    };
    QVariantList profileReferences;
    QVariantMap selectedProfileMappings;
    QSet<QString> seenProfileReferences;
    QVariantList actionReferences;
    QVariantMap selectedActionMappings;
    QSet<QString> seenActionReferences;
    const auto targetPresetFor = [&](const QString &sourceId, const QString &sourceName) -> std::optional<TerminalPreset> {
        const auto requestedId = profileMappings.value(sourceId).toString();
        auto target = requestedId.isEmpty() ? preset(sourceName) : presetById(requestedId);
        if (target && target->hidden)
            target.reset();
        if (target && !seenProfileReferences.contains(sourceId)) {
            seenProfileReferences.insert(sourceId);
            selectedProfileMappings.insert(sourceId, target->id);
            profileReferences.append(QVariantMap{{QStringLiteral("id"), sourceId},
                                                 {QStringLiteral("sourceName"), sourceName},
                                                 {QStringLiteral("presetId"), target->id},
                                                 {QStringLiteral("presetName"), target->name}});
        } else if (!target && !seenProfileReferences.contains(sourceId)) {
            seenProfileReferences.insert(sourceId);
            selectedProfileMappings.insert(sourceId, QString{});
            profileReferences.append(QVariantMap{{QStringLiteral("id"), sourceId},
                                                 {QStringLiteral("sourceName"), sourceName},
                                                 {QStringLiteral("presetId"), QString{}},
                                                 {QStringLiteral("presetName"), QString{}}});
            issues.append(requestedId.isEmpty()
                ? i18n("Map the Windows Terminal profile “%1” to an available kwiNG preset before importing this menu.", sourceName)
                : i18n("The selected kwiNG preset for “%1” is no longer available.", sourceName));
        }
        return target;
    };
    const auto targetActionFor = [&](const QString &sourceId, const QString &sourceName, const QJsonValue &command) {
        const auto hasRequestedMapping = actionMappings.contains(sourceId);
        const auto requestedTarget = actionMappings.value(sourceId).toString();
        const auto automaticTarget = actionTarget(command);
        const auto target = hasRequestedMapping ? requestedTarget : automaticTarget;
        const auto isFirstReference = !seenActionReferences.contains(sourceId);
        seenActionReferences.insert(sourceId);
        if (isFirstReference) {
            selectedActionMappings.insert(sourceId, target);
            actionReferences.append(QVariantMap{{QStringLiteral("id"), sourceId},
                                                {QStringLiteral("sourceName"), sourceName},
                                                {QStringLiteral("appAction"), target},
                                                {QStringLiteral("automatic"), !hasRequestedMapping && !automaticTarget.isEmpty()}});
        } else {
            selectedActionMappings.insert(sourceId, target);
        }
        if (target.isEmpty()) {
            issues.append(i18n("Map the Windows Terminal action “%1” to a kwiNG action before importing this menu.", sourceName));
            return QString{};
        }
        if (!availableActionNames.contains(target)) {
            issues.append(i18n("The selected kwiNG action for “%1” is no longer available.", sourceName));
            return QString{};
        }
        return target;
    };
    std::function<QVariantList(const QJsonArray &, const QString &, int)> convertEntries;
    convertEntries = [&](const QJsonArray &entries, const QString &parentPath, int depth) -> QVariantList {
        QVariantList result;
        if (depth > 16 || entries.size() > 512) {
            issues.append(i18n("The Windows Terminal New Tab menu is nested too deeply or has too many entries."));
            return result;
        }
        for (const auto &value : entries) {
            if (!value.isObject()) {
                issues.append(i18n("A Windows Terminal New Tab menu entry is not an object."));
                continue;
            }
            const auto entry = value.toObject();
            const auto typeValue = entry.value(QStringLiteral("type"));
            if (!typeValue.isString()) {
                issues.append(i18n("A Windows Terminal New Tab menu entry has no type."));
                continue;
            }
            const auto type = typeValue.toString();
            const auto identity = QStringLiteral("windows-terminal-%1").arg(serial++);
            if (type == QLatin1String("separator")) {
                result.append(QVariantMap{{QStringLiteral("kind"), QStringLiteral("separator")}, {QStringLiteral("id"), identity}});
                continue;
            }
            if (type == QLatin1String("profile")) {
                const auto reference = entry.value(QStringLiteral("profile"));
                if (!reference.isString() || reference.toString().trimmed().isEmpty()) {
                    issues.append(i18n("A Windows Terminal profile menu entry has no profile name or GUID."));
                    continue;
                }
                const auto sourceProfile = findSourceProfile(reference.toString());
                if (!sourceProfile) {
                    issues.append(i18n("The Windows Terminal profile reference “%1” is missing or ambiguous.", reference.toString()));
                    continue;
                }
                const auto name = sourceProfile->second.value(QStringLiteral("name")).toString();
                const auto targetPreset = targetPresetFor(sourceProfile->first, name);
                const auto icon = normalizeIcon(entry.value(QStringLiteral("icon")), i18n("Profile “%1”", name));
                representedProfileIds.insert(sourceProfile->first);
                result.append(QVariantMap{{QStringLiteral("kind"), QStringLiteral("preset")},
                                          {QStringLiteral("id"), targetPreset ? targetPreset->id : QString{}},
                                          {QStringLiteral("name"), name},
                                          {QStringLiteral("sourceProfileId"), sourceProfile->first},
                                          {QStringLiteral("icon"), icon},
                                          {QStringLiteral("iconIsImage"), windowsTerminalIconUsesImage(icon)}});
                continue;
            }
            if (type == QLatin1String("folder")) {
                const auto nameValue = entry.value(QStringLiteral("name"));
                const auto childrenValue = entry.value(QStringLiteral("entries"));
                if (!nameValue.isString() || nameValue.toString().trimmed().isEmpty() || !childrenValue.isArray()) {
                    issues.append(i18n("A Windows Terminal folder needs a name and an entries list."));
                    continue;
                }
                const auto name = nameValue.toString();
                const auto path = parentPath.isEmpty() ? identity : parentPath + QLatin1Char('/') + identity;
                const auto icon = normalizeIcon(entry.value(QStringLiteral("icon")), i18n("Folder “%1”", name));
                result.append(QVariantMap{{QStringLiteral("kind"), QStringLiteral("folder")},
                                          {QStringLiteral("id"), identity},
                                          {QStringLiteral("path"), path},
                                          {QStringLiteral("name"), name},
                                          {QStringLiteral("icon"), icon},
                                          {QStringLiteral("iconIsImage"), windowsTerminalIconUsesImage(icon)},
                                          {QStringLiteral("allowEmpty"), entry.value(QStringLiteral("allowEmpty")).isBool()
                                               ? entry.value(QStringLiteral("allowEmpty")).toBool() : true},
                                          {QStringLiteral("inline"), entry.value(QStringLiteral("inline")).toBool(false)},
                                          {QStringLiteral("entries"), convertEntries(childrenValue.toArray(), path, depth + 1)}});
                continue;
            }
            if (type == QLatin1String("matchProfiles") || type == QLatin1String("remainingProfiles")) {
                if (type == QLatin1String("matchProfiles") && !entry.value(QStringLiteral("name")).isString()
                    && !entry.value(QStringLiteral("commandline")).isString() && !entry.value(QStringLiteral("source")).isString()) {
                    issues.append(i18n("A matchProfiles entry needs a name, commandline, or source value."));
                    continue;
                }
                for (qsizetype index = 0; index < profilesArray.size(); ++index) {
                    const auto sourceProfile = profilesArray.at(index).toObject();
                    const auto id = windowsTerminalProfileId(sourceProfile, index);
                    const auto effective = mergedWindowsTerminalProfile(profiles, sourceProfile);
                    const auto name = effective.value(QStringLiteral("name")).toString();
                    if (name.isEmpty() || effective.value(QStringLiteral("hidden")).toBool())
                        continue;
                    if (type == QLatin1String("remainingProfiles") && representedProfileIds.contains(id))
                        continue;
                    if (type == QLatin1String("matchProfiles")) {
                        const auto matches = [&](const QString &key) {
                            const auto criteria = entry.value(key);
                            return criteria.isUndefined() || (criteria.isString() && effective.value(key).toString() == criteria.toString());
                        };
                        if (!matches(QStringLiteral("name")) || !matches(QStringLiteral("commandline")) || !matches(QStringLiteral("source")))
                            continue;
                    }
                    representedProfileIds.insert(id);
                    const auto targetPreset = targetPresetFor(id, name);
                    result.append(QVariantMap{{QStringLiteral("kind"), QStringLiteral("preset")},
                                              {QStringLiteral("id"), targetPreset ? targetPreset->id : QString{}},
                                              {QStringLiteral("name"), name},
                                              {QStringLiteral("sourceProfileId"), id},
                                              {QStringLiteral("icon"), QString{}},
                                              {QStringLiteral("iconIsImage"), false}});
                }
                continue;
            }
            if (type == QLatin1String("action")) {
                const auto actionId = entry.value(QStringLiteral("id"));
                const auto action = actionId.isString() ? actionsById.value(actionId.toString()) : QJsonObject{};
                if (!actionId.isString() || action.isEmpty()) {
                    issues.append(i18n("The Windows Terminal action “%1” is not defined.", actionId.toString()));
                    continue;
                }
                const auto actionName = action.value(QStringLiteral("name")).toString().trimmed();
                const auto sourceName = actionName.isEmpty() ? actionId.toString() : actionName;
                const auto command = action.value(QStringLiteral("command"));
                const auto target = targetActionFor(actionId.toString(), sourceName, command);
                if (target.isEmpty()) {
                    continue;
                }
                QString inputText;
                if (target == QLatin1String("sendInputReviewAction")) {
                    const auto sourceCommand = command.toObject();
                    if (!command.isObject() || sourceCommand.size() != 2
                        || sourceCommand.value(QStringLiteral("action")).toString() != QLatin1String("sendInput")
                        || !sourceCommand.value(QStringLiteral("input")).isString()) {
                        issues.append(i18n("The Windows Terminal action “%1” has no valid input text to review.", sourceName));
                        continue;
                    }
                    inputText = sourceCommand.value(QStringLiteral("input")).toString();
                    if (inputText.isEmpty() || inputText.size() > 8192 || inputText.contains(QChar::Null)) {
                        issues.append(i18n("The Windows Terminal action “%1” has input that is empty or exceeds kwiNG's reviewed input limit.", sourceName));
                        continue;
                    }
                }
                auto icon = normalizeIcon(entry.value(QStringLiteral("icon")), i18n("Action “%1”", actionId.toString()));
                if (icon.isEmpty())
                    icon = normalizeIcon(action.value(QStringLiteral("icon")), i18n("Action “%1”", actionId.toString()));
                const auto labelValue = action.value(QStringLiteral("name"));
                const auto label = labelValue.isString() && !labelValue.toString().trimmed().isEmpty() ? labelValue.toString() : actionId.toString();
                auto converted = QVariantMap{{QStringLiteral("kind"), QStringLiteral("action")},
                                          {QStringLiteral("id"), identity},
                                          {QStringLiteral("actionId"), actionId.toString()},
                                          {QStringLiteral("appAction"), target},
                                          {QStringLiteral("name"), label},
                                          {QStringLiteral("icon"), icon},
                                          {QStringLiteral("iconIsImage"), windowsTerminalIconUsesImage(icon)}};
                if (target == QLatin1String("sendInputReviewAction"))
                    converted.insert(QStringLiteral("inputText"), inputText);
                result.append(converted);
                continue;
            }
            issues.append(i18n("Windows Terminal menu entry type “%1” is not supported.", type));
        }
        return result;
    };

    const auto menu = convertEntries(menuValue.toArray(), {}, 0);
    return {{QStringLiteral("valid"), true},
            {QStringLiteral("importable"), issues.isEmpty()},
            {QStringLiteral("revision"), hash(bytes)},
            {QStringLiteral("entries"), menu},
            {QStringLiteral("profileReferences"), profileReferences},
            {QStringLiteral("profileMappings"), selectedProfileMappings},
            {QStringLiteral("actionReferences"), actionReferences},
            {QStringLiteral("actionMappings"), selectedActionMappings},
            {QStringLiteral("availableActions"), availableActions},
            {QStringLiteral("availablePresets"), visibleEntries()},
            {QStringLiteral("issues"), issues},
            {QStringLiteral("sourceFormat"), QStringLiteral("Windows Terminal")}};
}
bool TerminalPresets::importReviewedWindowsTerminalMenu(const QUrl &url, const QString &revision)
{
    return importReviewedWindowsTerminalMenu(url, revision, {}, {});
}
bool TerminalPresets::importReviewedWindowsTerminalMenu(const QUrl &url, const QString &revision, const QVariantMap &profileMappings)
{
    return importReviewedWindowsTerminalMenu(url, revision, profileMappings, {});
}
bool TerminalPresets::importReviewedWindowsTerminalMenu(const QUrl &url,
                                                        const QString &revision,
                                                        const QVariantMap &profileMappings,
                                                        const QVariantMap &actionMappings)
{
    const auto bytes = readImport(url);
    if (revision.isEmpty() || hash(bytes) != revision)
        return setError(i18n("The Windows Terminal settings changed or cannot be read. Review the menu again."));
    const auto review = reviewWindowsTerminalMenu(url, profileMappings, actionMappings);
    if (!review.value(QStringLiteral("valid")).toBool() || !review.value(QStringLiteral("importable")).toBool())
        return setError(review.value(QStringLiteral("issues")).toStringList().join(QLatin1Char('\n')));

    const auto tree = QJsonDocument::fromVariant(review.value(QStringLiteral("entries"))).toJson(QJsonDocument::Compact);
    const auto config = KSharedConfig::openConfig(QStringLiteral("kwingterminalrc"), KConfig::NoGlobals);
    KConfigGroup group{config, QStringLiteral("ImportedWindowsTerminalMenu")};
    const auto previous = group.readEntry("Tree", QByteArray{});
    group.writeEntry("Tree", tree);
    if (!syncConfig(*config)) {
        if (previous.isEmpty())
            group.deleteEntry("Tree");
        else
            group.writeEntry("Tree", previous);
        (void)syncConfig(*config);
        return setError(i18n("The Windows Terminal New Tab menu could not be saved."));
    }
    Q_EMIT changed();
    setError({});
    return true;
}
bool TerminalPresets::clearImportedWindowsTerminalMenu()
{
    const auto config = KSharedConfig::openConfig(QStringLiteral("kwingterminalrc"), KConfig::NoGlobals);
    KConfigGroup group{config, QStringLiteral("ImportedWindowsTerminalMenu")};
    if (!group.hasKey("Tree")) {
        setError({});
        return true;
    }
    const auto previous = group.readEntry("Tree", QByteArray{});
    group.deleteEntry("Tree");
    if (!syncConfig(*config)) {
        group.writeEntry("Tree", previous);
        (void)syncConfig(*config);
        return setError(i18n("The imported Windows Terminal New Tab menu could not be cleared."));
    }
    Q_EMIT changed();
    setError({});
    return true;
}
bool TerminalPresets::importReviewedPreset(const QUrl &url,
                                           const QString &revision,
                                           const QString &name,
                                           bool command,
                                           bool directory,
                                           bool container,
                                           bool appearance,
                                           bool profileKeyboardMappings,
                                           const QString &importedColorScheme,
                                           bool kittyCustomModes)
{
    const auto bytes = readImport(url);
    const auto imported = QFileInfo(url.toLocalFile()).suffix().compare(QLatin1String("conf"), Qt::CaseInsensitive) == 0
        ? decodeKittyImport(bytes, url.toLocalFile())
        : decodeImport(bytes);
    if (!imported || revision.isEmpty() || hash(bytes) != revision)
        return setError(i18n("The preset changed or cannot be read. Review the file again."));
    if (!validName(name) || !WorkflowStore::validName(name) || name == builtinPresetName())
        return setError(i18n("Choose a valid new preset name."));
    refresh();
    if (preset(name))
        return setError(i18n("A preset with this name exists. Choose another name; imports never replace a preset."));
    if (appearance && !importedColorScheme.isEmpty() && !validPaletteReference(importedColorScheme))
        return setError(i18n("The imported color scheme reference is invalid."));
    const AppearanceSettings visual{appearance ? (importedColorScheme.isEmpty() ? imported->colorScheme : importedColorScheme) : QString{},
                                    appearance ? imported->fontFamily : QString{},
                                    appearance ? imported->fontPointSize : 0,
                                    appearance ? imported->backgroundOpacity : -1,
                                    appearance ? imported->lightColorScheme : QString{},
                                    appearance ? imported->darkColorScheme : QString{},
                                    appearance ? imported->unfocusedColorScheme : QString{},
                                    appearance ? imported->unfocusedLightColorScheme : QString{},
                                    appearance ? imported->unfocusedDarkColorScheme : QString{},
                                    appearance ? imported->fontWeight : 0,
                                    appearance ? imported->fontFeatures : QVariantMap{},
                                    appearance ? imported->fontAxes : QVariantMap{},
                                    appearance ? imported->unfocusedBackgroundOpacity : -1,
                                    appearance ? imported->padding : QString{},
                                    appearance ? imported->scrollbarState : QString{},
                                    appearance ? imported->intenseTextStyle : QString{},
                                    appearance ? imported->cursorShape : QString{},
                                    appearance ? imported->cursorHeight : 0,
                                    appearance ? imported->unfocusedCursorShape : QString{},
                                    appearance ? imported->unfocusedCursorHeight : 0,
                                    appearance ? imported->tabColor : QString{},
                                    appearance ? imported->tabTitle : QString{},
                                    appearance && imported->suppressApplicationTitle,
                                    appearance && imported->hidden,
                                    appearance ? imported->icon : QString{},
                                    appearance ? imported->useAcrylic : -1,
                                    appearance ? imported->unfocusedUseAcrylic : -1,
                                    appearance ? imported->retroTerminalEffect : -1,
                                    appearance ? imported->unfocusedRetroTerminalEffect : -1,
                                    appearance ? imported->backgroundImage : TerminalBackgroundImage{},
                                    appearance && imported->unfocusedBackgroundImageOverride,
                                    appearance ? imported->unfocusedBackgroundImage : TerminalBackgroundImage{}};
    std::optional<QVariantList> normalizedMappings;
    if (profileKeyboardMappings && imported->hasProfileKeyboardMappings) {
        normalizedMappings = replaceProfileKeyboardMappings(*m_settings, name, imported->profileKeyboardMappings);
        if (!normalizedMappings) {
            return setError(i18n("The imported profile key mappings exceed local limits or are invalid."));
        }
    }
    const QString previousProfileMappings = m_settings->profileKeyboardMappings();
    if (!savePreset(name,
                      selectedLaunch(imported->launch, command, directory, container),
                      false,
                      visual.colorScheme,
                      visual.fontFamily,
                      visual.fontPointSize,
                      visual.backgroundOpacity,
                      visual.lightColorScheme,
                      visual.darkColorScheme,
                      visual.unfocusedColorScheme,
                      visual.unfocusedLightColorScheme,
                      visual.unfocusedDarkColorScheme,
                      visual.fontWeight,
                      visual.fontFeatures,
                      visual.fontAxes,
                      visual.unfocusedBackgroundOpacity,
                      visual.padding,
                      visual.scrollbarState,
                      visual.backgroundImage,
                      visual.unfocusedBackgroundImageOverride,
                      visual.unfocusedBackgroundImage,
                      visual.intenseTextStyle,
                      visual.cursorShape,
                      visual.cursorHeight,
                      visual.unfocusedCursorShape,
                      visual.unfocusedCursorHeight,
                      visual.tabColor,
                      visual.tabTitle,
                      visual.suppressApplicationTitle,
                      visual.hidden,
                      visual.icon,
                      visual.useAcrylic,
                      visual.unfocusedUseAcrylic,
                      visual.retroTerminalEffect,
                      visual.unfocusedRetroTerminalEffect)) {
        return false;
    }
    if (normalizedMappings) {
        const QString error = m_settings->saveProfileKeyboardMappings(*normalizedMappings);
        if (!error.isEmpty()) {
            (void)removePreset(name);
            return setError(error);
        }
    }
    if (kittyCustomModes && imported->hasKittyCustomModes) {
        const QJsonDocument currentModesDocument = QJsonDocument::fromJson(m_settings->customKeyboardModes().toUtf8());
        if (!currentModesDocument.isArray()) {
            if (normalizedMappings) {
                const QJsonDocument previousDocument = QJsonDocument::fromJson(previousProfileMappings.toUtf8());
                if (previousDocument.isArray())
                    (void)m_settings->saveProfileKeyboardMappings(previousDocument.array().toVariantList());
            }
            (void)removePreset(name);
            return setError(i18n("Existing custom shortcut modes cannot be read. Review and repair them before importing kitty modes."));
        }
        QVariantList mergedModes = currentModesDocument.array().toVariantList();
        QSet<QString> existingNames;
        for (const QVariant &value : std::as_const(mergedModes))
            existingNames.insert(value.toMap().value(QStringLiteral("name")).toString().toCaseFolded());
        for (const QJsonValue &value : imported->kittyCustomModes) {
            QVariantMap mode = value.toObject().toVariantMap();
            const QString sourceModeName = mode.value(QStringLiteral("name")).toString();
            QString modeName = QStringLiteral("Kitty %1 · %2").arg(name, sourceModeName);
            if (modeName.size() > 64)
                modeName = modeName.left(64).trimmed();
            const QString baseName = modeName;
            int suffix = 2;
            while (existingNames.contains(modeName.toCaseFolded())) {
                const QString suffixText = QStringLiteral(" (%1)").arg(suffix++);
                modeName = baseName.left(64 - suffixText.size()).trimmed() + suffixText;
            }
            existingNames.insert(modeName.toCaseFolded());
            QString modeId{QStringLiteral("kitty.")};
            modeId.append(QUuid::createUuid().toString(QUuid::WithoutBraces).remove(QLatin1Char('-')));
            mode.insert(QStringLiteral("id"), modeId);
            mode.insert(QStringLiteral("name"), modeName);
            mode.insert(QStringLiteral("activationPolicy"), QStringLiteral("replace"));
            mode.insert(QStringLiteral("presetNames"), QVariantList{name});
            mergedModes.append(mode);
        }
        const QString modeError = m_settings->saveCustomKeyboardModes(mergedModes);
        if (!modeError.isEmpty()) {
            if (normalizedMappings) {
                const QJsonDocument previousDocument = QJsonDocument::fromJson(previousProfileMappings.toUtf8());
                if (previousDocument.isArray())
                    (void)m_settings->saveProfileKeyboardMappings(previousDocument.array().toVariantList());
            }
            (void)removePreset(name);
            return setError(modeError);
        }
    }
    return true;
}
bool TerminalPresets::importReviewedWindowsTerminalProfile(const QUrl &url,
                                                           const QString &revision,
                                                           const QString &profileId,
                                                           const QString &name,
                                                           bool command,
                                                           bool directory,
                                                           bool appearance,
                                                           const QString &colorScheme,
                                                           const QString &lightColorScheme,
                                                           const QString &darkColorScheme,
                                                           const QString &unfocusedColorScheme,
                                                           const QString &unfocusedLightColorScheme,
                                                           const QString &unfocusedDarkColorScheme)
{
    const auto bytes = readImport(url);
    const auto imported = decodeWindowsTerminalProfile(bytes, profileId, url.toLocalFile());
    if (!imported || revision.isEmpty() || hash(bytes) != revision)
        return setError(i18n("The Windows Terminal settings changed or cannot be read. Review the file again."));
    if (!validName(name) || !WorkflowStore::validName(name) || name == builtinPresetName())
        return setError(i18n("Choose a valid new preset name."));
    refresh();
    if (preset(name))
        return setError(i18n("A preset with this name exists. Choose another name; imports never replace a preset."));
    return savePreset(name,
                      selectedLaunch(imported->launch, command, directory, false),
                      false,
                      appearance ? colorScheme : QString{},
                      appearance ? imported->fontFamily : QString{},
                      appearance ? imported->fontPointSize : 0,
                      appearance ? imported->backgroundOpacity : -1,
                      appearance ? lightColorScheme : QString{},
                      appearance ? darkColorScheme : QString{},
                      appearance ? unfocusedColorScheme : QString{},
                      appearance ? unfocusedLightColorScheme : QString{},
                      appearance ? unfocusedDarkColorScheme : QString{},
                      appearance ? imported->fontWeight : 0,
                      appearance ? imported->fontFeatures : QVariantMap{},
                      appearance ? imported->fontAxes : QVariantMap{},
                      appearance ? imported->unfocusedBackgroundOpacity : -1,
                      appearance ? imported->padding : QString{},
                      appearance ? imported->scrollbarState : QString{},
                      appearance ? imported->backgroundImage : TerminalBackgroundImage{},
                      appearance && imported->unfocusedBackgroundImageOverride,
                      appearance ? imported->unfocusedBackgroundImage : TerminalBackgroundImage{},
                      appearance ? imported->intenseTextStyle : QString{},
                      appearance ? imported->cursorShape : QString{},
                      appearance ? imported->cursorHeight : 0,
                      appearance ? imported->unfocusedCursorShape : QString{},
                      appearance ? imported->unfocusedCursorHeight : 0,
                      appearance ? imported->tabColor : QString{},
                      appearance ? imported->tabTitle : QString{},
                      appearance && imported->suppressApplicationTitle,
                      appearance && imported->hidden,
                      appearance ? imported->icon : QString{},
                      appearance ? imported->useAcrylic : -1,
                      appearance ? imported->unfocusedUseAcrylic : -1,
                      appearance ? imported->retroTerminalEffect : -1,
                      appearance ? imported->unfocusedRetroTerminalEffect : -1);
}

bool TerminalPresets::importReviewedTabbyProfile(const QUrl &url,
                                                 const QString &revision,
                                                 const QString &profileId,
                                                 const QString &name,
                                                 bool command)
{
    const auto bytes = readImport(url);
    const auto imported = decodeTabbyImport(bytes, profileId);
    if (!imported || revision.isEmpty() || hash(bytes) != revision)
        return setError(i18n("The Tabby configuration changed or cannot be read. Review the file again."));
    if (!validName(name) || !WorkflowStore::validName(name) || name == builtinPresetName())
        return setError(i18n("Choose a valid new preset name."));
    refresh();
    if (preset(name))
        return setError(i18n("A preset with this name exists. Choose another name; imports never replace a preset."));
    return savePreset(name, selectedLaunch(imported->launch, command, false, false), false);
}
bool TerminalPresets::importReviewedTermiusHost(const QUrl &url,
                                                const QString &revision,
                                                const QString &profileId,
                                                const QString &name,
                                                bool command,
                                                bool saveConnection)
{
    const auto bytes = readImport(url);
    const auto imported = decodeTermiusCsvImport(bytes, profileId);
    if (!imported || revision.isEmpty() || hash(bytes) != revision)
        return setError(i18n("The Termius CSV changed or cannot be read. Review the file again."));
    if (!validName(name) || !WorkflowStore::validName(name) || name == builtinPresetName())
        return setError(i18n("Choose a valid new preset name."));
    if (saveConnection && imported->hostProtocol != QLatin1String("ssh"))
        return setError(i18n("Only SSH rows can be saved as SSH connections."));
    refresh();
    if (preset(name))
        return setError(i18n("A preset with this name exists. Choose another name; imports never replace a preset."));
    const QStringList previousMenuFolders = menuFolders();
    if (!savePreset(name, selectedLaunch(imported->launch, command, false, false), false))
        return false;
    if (!imported->menuFolder.isEmpty() && !setMenuFolderForPreset(name, imported->menuFolder)) {
        const QString folderError = errorString();
        removePreset(name);
        return setError(folderError);
    }
    if (saveConnection && !WorkflowStore::saveHost(name, imported->hostDestination, imported->hostGroup,
                                                    imported->hostTags, {}, {}, {}, imported->hostPort, false)) {
        if (!removePreset(name)) {
            const QString rollbackError = errorString();
            return setError(i18n("The saved SSH connection could not be created, and the imported preset could not be rolled back: %1").arg(rollbackError));
        }
        QStringList newMenuFolders;
        for (const auto &folder : menuFolders()) {
            if (!previousMenuFolders.contains(folder))
                newMenuFolders.append(folder);
        }
        std::sort(newMenuFolders.begin(), newMenuFolders.end(), [](const QString &left, const QString &right) {
            const int leftDepth = left.count(QLatin1Char('/'));
            const int rightDepth = right.count(QLatin1Char('/'));
            return leftDepth == rightDepth ? left < right : leftDepth > rightDepth;
        });
        for (const auto &folder : newMenuFolders)
            (void)removeMenuFolder(folder);
        return setError(i18n("A saved SSH connection with this name already exists, or the imported route is invalid."));
    }
    setError({});
    return true;
}

bool TerminalPresets::importReviewedOpenSshHost(const QUrl &url,
                                                const QString &revision,
                                                const QString &profileId,
                                                const QString &name,
                                                bool command)
{
    const auto bytes = readImport(url);
    const auto imported = decodeOpenSshHostImport(bytes, profileId, url.toLocalFile());
    if (!imported || revision.isEmpty() || imported->sourceRevision != revision)
        return setError(i18n("The OpenSSH config changed or cannot be read. Review the file again."));
    if (!validName(name) || !WorkflowStore::validName(name) || name == builtinPresetName())
        return setError(i18n("Choose a valid new preset name."));
    refresh();
    if (preset(name))
        return setError(i18n("A preset with this name exists. Choose another name; imports never replace a preset."));
    return savePreset(name, selectedLaunch(imported->launch, command, false, false), false);
}
QVariantMap TerminalPresets::reviewPresetExport(const QString &name,
                                                 bool command,
                                                 bool directory,
                                                 bool container,
                                                 bool appearance,
                                                 bool profileKeyboardMappings) const
{
    const auto entry = preset(name);
    if (!entry || name == builtinPresetName())
        return {{QStringLiteral("valid"), false}};
    const auto launch = selectedLaunch(entry->launch, command, directory, container);
    const auto visual = selectedAppearance(*entry, appearance);
    auto review = summary(name,
                          launch,
                          static_cast<int>(entry->launch.environment.size()),
                          visual.colorScheme,
                          visual.fontFamily,
                          visual.fontPointSize,
                          visual.backgroundOpacity,
                          visual.lightColorScheme,
                          visual.darkColorScheme,
                          QStringLiteral("kwiNG"),
                          {},
                          {},
                          {},
                          {},
                          visual.unfocusedColorScheme,
                          visual.unfocusedLightColorScheme,
                          visual.unfocusedDarkColorScheme,
                          visual.fontWeight,
                          visual.fontFeatures,
                          visual.fontAxes,
                          visual.unfocusedBackgroundOpacity,
                          visual.padding,
                          visual.scrollbarState,
                          visual.backgroundImage,
                          visual.unfocusedBackgroundImageOverride,
                          visual.unfocusedBackgroundImage,
                          visual.intenseTextStyle,
                          visual.cursorShape,
                          visual.cursorHeight,
                          visual.unfocusedCursorShape,
                          visual.unfocusedCursorHeight,
                          visual.tabColor,
                          visual.tabTitle,
                          visual.suppressApplicationTitle,
                          visual.hidden,
                          visual.useAcrylic,
                          visual.unfocusedUseAcrylic,
                          visual.retroTerminalEffect,
                          visual.unfocusedRetroTerminalEffect);
    review.insert(QStringLiteral("icon"), visual.icon);
    review.insert(QStringLiteral("iconIsImage"), windowsTerminalIconUsesImage(visual.icon));
    if (!visual.icon.isEmpty())
        review.insert(QStringLiteral("hasAppearance"), true);
    const QJsonArray mappings = profileKeyboardMappingsForPreset(*m_settings, name);
    review.insert(QStringLiteral("profileKeyboardMappings"), mappings.toVariantList());
    review.insert(QStringLiteral("profileKeyboardMappingCount"), mappings.size());
    review.insert(QStringLiteral("hasProfileKeyboardMappings"), !mappings.isEmpty());
    const QByteArray portableBytes = portablePreset(name, command, directory, container, appearance, profileKeyboardMappings);
    review.insert(QStringLiteral("revision"), hash(portableBytes));
    const QJsonObject portableObject = QJsonDocument::fromJson(portableBytes).object();
    const QJsonObject portablePalettes = portableObject.value(QStringLiteral("portablePalettes")).toObject();
    QStringList portablePaletteNames;
    for (auto it = portablePalettes.begin(); it != portablePalettes.end(); ++it)
        portablePaletteNames.append(it.value().toObject().value(QStringLiteral("name")).toString());
    review.insert(QStringLiteral("portablePaletteNames"), portablePaletteNames);
    review.insert(QStringLiteral("portablePaletteCount"), portablePaletteNames.size());
    QStringList missingPortablePalettes;
    if (appearance) {
        for (const QString &id : {visual.colorScheme, visual.lightColorScheme, visual.darkColorScheme, visual.unfocusedColorScheme,
                                  visual.unfocusedLightColorScheme, visual.unfocusedDarkColorScheme}) {
            if ((id.startsWith(QLatin1String("user:")) || id.startsWith(QLatin1String("imported:"))) && !portablePalettes.contains(id))
                missingPortablePalettes.append(id);
        }
    }
    missingPortablePalettes.removeDuplicates();
    review.insert(QStringLiteral("missingPortablePaletteIds"), missingPortablePalettes);
    return review;
}
QByteArray TerminalPresets::portablePreset(const QString &name,
                                           bool command,
                                           bool directory,
                                           bool container,
                                           bool appearance,
                                           bool profileKeyboardMappings) const
{
    const auto entry = preset(name);
    if (!entry || name == builtinPresetName())
        return {};
    const auto visual = selectedAppearance(*entry, appearance);
    QByteArray bytes = portable(name,
                                      selectedLaunch(entry->launch, command, directory, container),
                                      visual.colorScheme,
                                      visual.fontFamily,
                                      visual.fontPointSize,
                                      visual.backgroundOpacity,
                                      visual.lightColorScheme,
                                      visual.darkColorScheme,
                                      visual.unfocusedColorScheme,
                                      visual.unfocusedLightColorScheme,
                                      visual.unfocusedDarkColorScheme,
                                      visual.fontWeight,
                                      visual.fontFeatures,
                                      visual.fontAxes,
                                      visual.unfocusedBackgroundOpacity,
                                      visual.padding,
                                      visual.scrollbarState,
                                      visual.backgroundImage,
                                      visual.unfocusedBackgroundImageOverride,
                                      visual.unfocusedBackgroundImage,
                                      visual.intenseTextStyle,
                                      visual.cursorShape,
                                      visual.cursorHeight,
                                      visual.unfocusedCursorShape,
                                      visual.unfocusedCursorHeight,
                                      visual.tabColor,
                                      visual.tabTitle,
                                      visual.suppressApplicationTitle,
                                      visual.hidden,
                                      visual.icon,
                                      visual.useAcrylic,
                                      visual.unfocusedUseAcrylic,
                                      visual.retroTerminalEffect,
                                      visual.unfocusedRetroTerminalEffect);
    if (profileKeyboardMappings)
        bytes = portableWithProfileKeyboardMappings(bytes, profileKeyboardMappingsForPreset(*m_settings, name));
    if (appearance && m_paletteModel) {
        const auto document = QJsonDocument::fromJson(bytes);
        if (!document.isObject())
            return {};
        auto object = document.object();
        QJsonObject portablePalettes;
        for (const QString &id : {visual.colorScheme, visual.lightColorScheme, visual.darkColorScheme, visual.unfocusedColorScheme,
                                  visual.unfocusedLightColorScheme, visual.unfocusedDarkColorScheme}) {
            if ((!id.startsWith(QLatin1String("user:")) && !id.startsWith(QLatin1String("imported:"))) || portablePalettes.contains(id))
                continue;
            const QVariantMap data = m_paletteModel->portableSchemeData(id);
            if (!data.isEmpty())
                portablePalettes.insert(id, QJsonObject::fromVariantMap(data));
        }
        if (!portablePalettes.isEmpty()) {
            object.insert(QStringLiteral("version"), 19);
            object.insert(QStringLiteral("portablePalettes"), portablePalettes);
            bytes = QJsonDocument(object).toJson(QJsonDocument::Indented);
        }
    }
    return bytes;
}
QVariantMap TerminalPresets::reviewPortablePreset(const QByteArray &bytes) const
{
    // Team imports are JSON only. Never invoke the legacy on-disk snapshot parser.
    if (bytes.isEmpty() || bytes.size() > MaxImportBytes
        || QJsonDocument::fromJson(bytes).object().value(QStringLiteral("format")).toString() != QLatin1String("kwiNG-launch-preset"))
        return {{QStringLiteral("valid"), false}};
    const auto incoming = decodeImport(bytes);
    if (!incoming)
        return {{QStringLiteral("valid"), false}};
    auto review = summary(incoming->name,
                          incoming->launch,
                          incoming->environmentCount,
                          incoming->colorScheme,
                          incoming->fontFamily,
                          incoming->fontPointSize,
                          incoming->backgroundOpacity,
                          incoming->lightColorScheme,
                          incoming->darkColorScheme,
                          QStringLiteral("kwiNG"),
                          {},
                          {},
                          {},
                          {},
                          incoming->unfocusedColorScheme,
                          incoming->unfocusedLightColorScheme,
                          incoming->unfocusedDarkColorScheme,
                          incoming->fontWeight,
                          incoming->fontFeatures,
                          incoming->fontAxes,
                          incoming->unfocusedBackgroundOpacity,
                          incoming->padding,
                          incoming->scrollbarState,
                          incoming->backgroundImage,
                          incoming->unfocusedBackgroundImageOverride,
                          incoming->unfocusedBackgroundImage,
                          incoming->intenseTextStyle,
                          incoming->cursorShape,
                          incoming->cursorHeight,
                          incoming->unfocusedCursorShape,
                          incoming->unfocusedCursorHeight,
                          incoming->tabColor,
                          incoming->tabTitle,
                          incoming->suppressApplicationTitle,
                          incoming->hidden,
                          incoming->useAcrylic,
                          incoming->unfocusedUseAcrylic,
                          incoming->retroTerminalEffect,
                          incoming->unfocusedRetroTerminalEffect);
    review.insert(QStringLiteral("icon"), incoming->icon);
    review.insert(QStringLiteral("useAcrylic"), incoming->useAcrylic);
    review.insert(QStringLiteral("unfocusedUseAcrylic"), incoming->unfocusedUseAcrylic);
    review.insert(QStringLiteral("retroTerminalEffect"), incoming->retroTerminalEffect);
    review.insert(QStringLiteral("unfocusedRetroTerminalEffect"), incoming->unfocusedRetroTerminalEffect);
    review.insert(QStringLiteral("iconIsImage"), windowsTerminalIconUsesImage(incoming->icon));
    if (!incoming->icon.isEmpty())
        review.insert(QStringLiteral("hasAppearance"), true);
    review.insert(QStringLiteral("profileKeyboardMappings"), incoming->profileKeyboardMappings.toVariantList());
    review.insert(QStringLiteral("profileKeyboardMappingCount"), incoming->profileKeyboardMappings.size());
    review.insert(QStringLiteral("hasProfileKeyboardMappings"), incoming->hasProfileKeyboardMappings
                      && !incoming->profileKeyboardMappings.isEmpty());
    QStringList portablePaletteNames;
    for (auto it = incoming->portablePalettes.cbegin(); it != incoming->portablePalettes.cend(); ++it)
        portablePaletteNames.append(it.value().toMap().value(QStringLiteral("name")).toString());
    review.insert(QStringLiteral("portablePaletteNames"), portablePaletteNames);
    review.insert(QStringLiteral("portablePaletteCount"), portablePaletteNames.size());
    review.insert(QStringLiteral("revision"), hash(bytes));
    review.insert(QStringLiteral("conflict"), preset(incoming->name).has_value());
    return review;
}
bool TerminalPresets::importPortablePreset(const QByteArray &bytes,
                                           const QString &revision,
                                           const QString &name,
                                           bool command,
                                           bool directory,
                                           bool container,
                                           bool appearance,
                                           bool profileKeyboardMappings)
{
    const auto review = reviewPortablePreset(bytes);
    if (!review.value(QStringLiteral("valid")).toBool() || revision.isEmpty() || hash(bytes) != revision || !validName(name) || !WorkflowStore::validName(name)
        || name == builtinPresetName())
        return false;
    const auto imported = decodeImport(bytes);
    refresh();
    if (!imported || preset(name))
        return false;
    QMap<QString, QString> paletteReferences;
    QSet<QString> createdPalettes;
    if (appearance && !imported->portablePalettes.isEmpty()) {
        if (!m_paletteModel) {
            return setError(i18n("The portable preset includes palettes, but the palette catalog is unavailable."));
        }
        for (auto it = imported->portablePalettes.cbegin(); it != imported->portablePalettes.cend(); ++it) {
            const bool existed = m_paletteModel->hasOwnedSchemeFile(it.key());
            const QString id = m_paletteModel->importPortableSchemeForPreset(it.key(), it.value().toMap());
            if (id.isEmpty()) {
                for (const QString &createdId : std::as_const(createdPalettes))
                    (void)m_paletteModel->removeScheme(createdId);
                return setError(m_paletteModel->errorString());
            }
            paletteReferences.insert(it.key(), id);
            if (!existed || id != it.key())
                createdPalettes.insert(id);
        }
    }
    const auto schemeReference = [&paletteReferences, appearance](const QString &id) {
        return appearance ? paletteReferences.value(id, id) : QString{};
    };
    const AppearanceSettings visual{schemeReference(imported->colorScheme),
                                    appearance ? imported->fontFamily : QString{},
                                    appearance ? imported->fontPointSize : 0,
                                    appearance ? imported->backgroundOpacity : -1,
                                    schemeReference(imported->lightColorScheme),
                                    schemeReference(imported->darkColorScheme),
                                    schemeReference(imported->unfocusedColorScheme),
                                    schemeReference(imported->unfocusedLightColorScheme),
                                    schemeReference(imported->unfocusedDarkColorScheme),
                                    appearance ? imported->fontWeight : 0,
                                    appearance ? imported->fontFeatures : QVariantMap{},
                                    appearance ? imported->fontAxes : QVariantMap{},
                                    appearance ? imported->unfocusedBackgroundOpacity : -1,
                                    appearance ? imported->padding : QString{},
                                    appearance ? imported->scrollbarState : QString{},
                                    appearance ? imported->intenseTextStyle : QString{},
                                    appearance ? imported->cursorShape : QString{},
                                    appearance ? imported->cursorHeight : 0,
                                    appearance ? imported->unfocusedCursorShape : QString{},
                                    appearance ? imported->unfocusedCursorHeight : 0,
                                    appearance ? imported->tabColor : QString{},
                                    appearance ? imported->tabTitle : QString{},
                                    appearance && imported->suppressApplicationTitle,
                                    appearance && imported->hidden,
                                    appearance ? imported->icon : QString{},
                                    appearance ? imported->useAcrylic : -1,
                                    appearance ? imported->unfocusedUseAcrylic : -1,
                                    appearance ? imported->retroTerminalEffect : -1,
                                    appearance ? imported->unfocusedRetroTerminalEffect : -1,
                                    appearance ? imported->backgroundImage : TerminalBackgroundImage{},
                                    appearance && imported->unfocusedBackgroundImageOverride,
                                    appearance ? imported->unfocusedBackgroundImage : TerminalBackgroundImage{}};
    std::optional<QVariantList> normalizedMappings;
    if (profileKeyboardMappings && imported->hasProfileKeyboardMappings) {
        normalizedMappings = replaceProfileKeyboardMappings(*m_settings, name, imported->profileKeyboardMappings);
        if (!normalizedMappings) {
            if (m_paletteModel) {
                for (const QString &createdId : std::as_const(createdPalettes))
                    (void)m_paletteModel->removeScheme(createdId);
            }
            return setError(i18n("The imported profile key mappings exceed local limits or are invalid."));
        }
    }
    if (!savePreset(name,
                      selectedLaunch(imported->launch, command, directory, container),
                      false,
                      visual.colorScheme,
                      visual.fontFamily,
                      visual.fontPointSize,
                      visual.backgroundOpacity,
                      visual.lightColorScheme,
                      visual.darkColorScheme,
                      visual.unfocusedColorScheme,
                      visual.unfocusedLightColorScheme,
                      visual.unfocusedDarkColorScheme,
                      visual.fontWeight,
                      visual.fontFeatures,
                      visual.fontAxes,
                      visual.unfocusedBackgroundOpacity,
                      visual.padding,
                      visual.scrollbarState,
                      visual.backgroundImage,
                      visual.unfocusedBackgroundImageOverride,
                      visual.unfocusedBackgroundImage,
                      visual.intenseTextStyle,
                      visual.cursorShape,
                      visual.cursorHeight,
                      visual.unfocusedCursorShape,
                      visual.unfocusedCursorHeight,
                      visual.tabColor,
                      visual.tabTitle,
                      visual.suppressApplicationTitle,
                      visual.hidden,
                      visual.icon,
                      visual.useAcrylic,
                      visual.unfocusedUseAcrylic,
                      visual.retroTerminalEffect,
                      visual.unfocusedRetroTerminalEffect)) {
        if (m_paletteModel) {
            for (const QString &createdId : std::as_const(createdPalettes))
                (void)m_paletteModel->removeScheme(createdId);
        }
        return false;
    }
    if (normalizedMappings) {
        const QString error = m_settings->saveProfileKeyboardMappings(*normalizedMappings);
        if (!error.isEmpty()) {
            (void)removePreset(name);
            if (m_paletteModel) {
                for (const QString &createdId : std::as_const(createdPalettes))
                    (void)m_paletteModel->removeScheme(createdId);
            }
            return setError(error);
        }
    }
    return true;
}

bool TerminalPresets::applySyncedPreset(const QString &name, const QByteArray &expected, const QByteArray &incoming)
{
    if (name == builtinPresetName() || !validName(name) || expected.isEmpty() || incoming.isEmpty())
        return false;
    const auto decoded = decodeImport(incoming);
    if (!decoded || decoded->name != name || decoded->environmentCount != 0)
        return false;
    QLockFile lock(QDir(userDirectory()).filePath(QStringLiteral(".presets.lock")));
    if (!lock.tryLock(0))
        return false;
    refresh();
    const auto current = preset(name);
    const auto expectedDocument = QJsonDocument::fromJson(expected);
    const bool expectedHasKeyboardMappings = expectedDocument.isObject()
        && expectedDocument.object().contains(QStringLiteral("profileKeyboardMappings"));
    if (!current || !current->editable
        || portablePreset(name, true, true, true, true, expectedHasKeyboardMappings) != expected)
        return false;
    auto launch = decoded->launch;
    // The existing local environment is intentionally never transferred or erased.
    launch.environment = current->launch.environment;
    if (!validateLaunchSettings(launch)
        || !validAppearance(decoded->colorScheme,
                            decoded->fontFamily,
                            decoded->fontPointSize,
                            decoded->backgroundOpacity,
                            decoded->lightColorScheme,
                            decoded->darkColorScheme,
                            decoded->unfocusedColorScheme,
                            decoded->unfocusedLightColorScheme,
                            decoded->unfocusedDarkColorScheme,
                            decoded->fontWeight,
                            decoded->fontFeatures,
                            decoded->fontAxes,
                            decoded->unfocusedBackgroundOpacity,
                            decoded->padding,
                            decoded->scrollbarState,
                            decoded->backgroundImage,
                            decoded->unfocusedBackgroundImageOverride,
                            decoded->unfocusedBackgroundImage,
                            decoded->intenseTextStyle,
                            decoded->cursorShape,
                            decoded->cursorHeight,
                            decoded->unfocusedCursorShape,
                            decoded->unfocusedCursorHeight,
                            decoded->useAcrylic,
                            decoded->unfocusedUseAcrylic,
                            decoded->retroTerminalEffect,
                            decoded->unfocusedRetroTerminalEffect)
        || !validWindowsTerminalTabColor(decoded->tabColor)
        || !validWindowsTerminalTabTitle(decoded->tabTitle)
        || !validWindowsTerminalIcon(decoded->icon))
        return false;

    QString previousMappings;
    std::optional<QVariantList> normalizedMappings;
    if (decoded->hasProfileKeyboardMappings) {
        normalizedMappings = replaceProfileKeyboardMappings(*m_settings, name, decoded->profileKeyboardMappings);
        if (!normalizedMappings) {
            return false;
        }
        previousMappings = m_settings->profileKeyboardMappings();
        if (!m_settings->saveProfileKeyboardMappings(*normalizedMappings).isEmpty()) {
            return false;
        }
    }

    QMap<QString, QVariantMap> previousPortablePalettes;
    QSet<QString> createdPortablePalettes;
    const auto rollbackPortablePalettes = [this, &previousPortablePalettes, &createdPortablePalettes] {
        if (!m_paletteModel)
            return;
        for (auto it = previousPortablePalettes.cbegin(); it != previousPortablePalettes.cend(); ++it)
            (void)m_paletteModel->importPortableSchemeForPreset(it.key(), it.value(), true);
        for (const QString &id : std::as_const(createdPortablePalettes))
            (void)m_paletteModel->removeScheme(id);
    };
    if (!decoded->portablePalettes.isEmpty()) {
        if (!m_paletteModel) {
            if (normalizedMappings) {
                m_settings->setProfileKeyboardMappings(previousMappings);
                (void)m_settings->save();
            }
            return false;
        }
        for (auto it = decoded->portablePalettes.cbegin(); it != decoded->portablePalettes.cend(); ++it) {
            const bool existed = m_paletteModel->hasOwnedSchemeFile(it.key());
            if (existed) {
                const QVariantMap previous = m_paletteModel->portableSchemeData(it.key());
                if (previous.isEmpty()) {
                    rollbackPortablePalettes();
                    if (normalizedMappings) {
                        m_settings->setProfileKeyboardMappings(previousMappings);
                        (void)m_settings->save();
                    }
                    return false;
                }
                previousPortablePalettes.insert(it.key(), previous);
            } else {
                createdPortablePalettes.insert(it.key());
            }
            if (m_paletteModel->importPortableSchemeForPreset(it.key(), it.value().toMap(), true) != it.key()) {
                rollbackPortablePalettes();
                if (normalizedMappings) {
                    m_settings->setProfileKeyboardMappings(previousMappings);
                    (void)m_settings->save();
                }
                return false;
            }
        }
    }

    const bool written = writePreset(current->path,
                                     name,
                                     launch,
                                     decoded->colorScheme,
                                     decoded->fontFamily,
                                     decoded->fontPointSize,
                                     decoded->backgroundOpacity,
                                     decoded->lightColorScheme,
                                     decoded->darkColorScheme,
                                     decoded->unfocusedColorScheme,
                                     decoded->unfocusedLightColorScheme,
                                     decoded->unfocusedDarkColorScheme,
                                     decoded->fontWeight,
                                     decoded->fontFeatures,
                                     decoded->fontAxes,
                                     decoded->unfocusedBackgroundOpacity,
                                     decoded->padding,
                                     decoded->scrollbarState,
                                     decoded->backgroundImage,
                                     decoded->unfocusedBackgroundImageOverride,
                                     decoded->unfocusedBackgroundImage,
                                     decoded->intenseTextStyle,
                                     decoded->cursorShape,
                                     decoded->cursorHeight,
                                     decoded->unfocusedCursorShape,
                                     decoded->unfocusedCursorHeight,
                                     decoded->tabColor,
                                     decoded->tabTitle,
                                     decoded->suppressApplicationTitle,
                                     decoded->hidden,
                                     decoded->icon,
                                     decoded->useAcrylic,
                                     decoded->unfocusedUseAcrylic,
                                     decoded->retroTerminalEffect,
                                     decoded->unfocusedRetroTerminalEffect);
    if (!written) {
        rollbackPortablePalettes();
        if (normalizedMappings) {
            m_settings->setProfileKeyboardMappings(previousMappings);
            (void)m_settings->save();
        }
        return false;
    }
    refresh();
    return true;
}

bool TerminalPresets::exportPreset(const QString &name,
                                   const QUrl &url,
                                   const QString &revision,
                                   bool command,
                                   bool directory,
                                   bool container,
                                   bool appearance,
                                   bool profileKeyboardMappings)
{
    refresh();
    const auto entry = preset(name);
    if (!entry || name == builtinPresetName())
        return setError(i18n("Choose an existing custom preset."));
    const auto bytes = portablePreset(name, command, directory, container, appearance, profileKeyboardMappings);
    if (revision.isEmpty() || hash(bytes) != revision) return setError(i18n("The preset changed. Review the export again."));
    const QFileInfo info(url.toLocalFile());
    if (!url.isLocalFile() || !url.host().isEmpty() || !info.isAbsolute() || info.exists() || info.isSymLink()
        || QFileInfo(info.absolutePath()).canonicalFilePath().isEmpty())
        return setError(i18n("Choose a new local export file. Existing files are not overwritten."));
    QTemporaryFile file(QDir(info.absolutePath()).filePath(QStringLiteral(".kwi-preset-XXXXXX")));
    if (!file.open() || !file.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner)
        || file.write(bytes) != bytes.size() || !file.flush()) return setError(i18n("Could not export the preset."));
    file.close();
    // QFile rename refuses an existing target, including an intervening file created after review.
    if (!file.rename(info.absoluteFilePath())) return setError(i18n("The export destination exists or cannot be written."));
    file.setAutoRemove(false);
    setError({});
    return true;
}
bool TerminalPresets::importPreset(const QUrl &url)
{
    // Legacy entry point remains safe; executable and contextual fields need an explicit review.
    const auto review = reviewPresetImport(url);
    return importReviewedPreset(url, review.value(QStringLiteral("revision")).toString(), review.value(QStringLiteral("name")).toString(),
                                false, false, false, false);
}
}
