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
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QList>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QMap>
#include <QPalette>
#include <QSaveFile>
#include <QSet>
#include <QStandardPaths>
#include <QSslError>
#include <QStringDecoder>
#include <QStringList>
#include <QTemporaryDir>
#include <QTemporaryFile>
#include <QUuid>
#include <QVariant>
#include <QXmlStreamReader>
#include <array>
#include <algorithm>
#include <cmath>
#include <memory>
#include <optional>
#include <utility>
#include <vector>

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

constexpr qsizetype maximumThemeImportBytes = 256 * 1024;
constexpr qsizetype maximumThemeImportFiles = 64;
constexpr qsizetype maximumRemoteThemeCatalogBytes = 4 * 1024 * 1024;
constexpr qsizetype maximumRemoteThemeCatalogEntries = 2048;

struct ParsedThemeSource {
    QString name;
    QByteArray colorscheme;
    QVariantMap preview;
    QString appearanceVariant{};
};

QString safeThemeName(QString name)
{
    QString result;
    result.reserve(name.size());
    for (const QChar character : name.trimmed()) {
        const auto category = character.category();
        const bool mark = category == QChar::Mark_NonSpacing || category == QChar::Mark_SpacingCombining || category == QChar::Mark_Enclosing;
        if (character.isLetterOrNumber() || mark || character == u' ' || character == u'-' || character == u'_' || character == u'.' || character == u'(' || character == u')') {
            result.append(character);
        } else {
            result.append(u' ');
        }
    }
    result = result.simplified().left(80).trimmed();
    return result.isEmpty() ? i18nc("@item color scheme", "Imported theme") : result;
}

bool validRemoteThemePath(const QString &path)
{
    if (!path.startsWith(QLatin1String("schemes/")) || path.size() > 512 || path.contains(u'\\') || path.contains(QChar::Null)
        || !path.endsWith(QLatin1String(".itermcolors"), Qt::CaseInsensitive)) {
        return false;
    }
    const auto segments = path.split(u'/');
    if (segments.size() < 2 || segments.first() != QLatin1String("schemes")) return false;
    for (qsizetype index = 1; index < segments.size(); ++index) {
        if (segments.at(index).isEmpty() || segments.at(index) == QLatin1String(".") || segments.at(index) == QLatin1String("..")) return false;
        for (const QChar character : segments.at(index)) {
            if (character.category() == QChar::Other_Control) return false;
        }
    }
    return true;
}

QByteArray serializePalette(const QString &name, const TerminalColors &colors, const std::array<bool, 16> *specifiedAnsi = nullptr)
{
    QByteArray result{"[General]\nDescription="};
    result += name.toUtf8();
    result += "\n";
    const auto writeColor = [&result](const QString &group, const QColor &color) {
        if (!color.isValid()) return;
        result += '\n';
        result += '[';
        result += group.toUtf8();
        result += "]\nColor=";
        result += color.name(QColor::HexRgb).toLatin1();
        result += '\n';
    };
    writeColor(QStringLiteral("Foreground"), colors.foreground);
    writeColor(QStringLiteral("Background"), colors.background);
    writeColor(QStringLiteral("SelectionForeground"), colors.selectionForeground);
    writeColor(QStringLiteral("SelectionBackground"), colors.selectionBackground);
    writeColor(QStringLiteral("Cursor"), colors.cursor);
    writeColor(QStringLiteral("CursorText"), colors.cursorText);
    writeColor(QStringLiteral("ForegroundIntense"), colors.boldForeground);
    if (colors.faint) {
        writeColor(QStringLiteral("ForegroundFaint"), colors.faint->foreground);
        writeColor(QStringLiteral("BackgroundFaint"), colors.faint->background);
        for (int index = 0; index < 8; ++index) {
            writeColor(QStringLiteral("Color%1Faint").arg(index), colors.faint->ansi[index]);
        }
    }
    for (int index = 0; index < 16; ++index) {
        if (specifiedAnsi && !(*specifiedAnsi)[size_t(index)]) continue;
        const QString group = QStringLiteral("Color%1%2").arg(index % 8).arg(index >= 8 ? QStringLiteral("Intense") : QString{});
        writeColor(group, QColor::fromRgb(colors.ansi.value(index)));
    }
    return result;
}

std::optional<QColor> parseThemeColor(const QString &value)
{
    const QColor color{value.trimmed()};
    if (!color.isValid() || color.alpha() != 255) return std::nullopt;
    return color;
}

std::optional<QVariantMap> previewTheme(const QString &name,
                                        const QByteArray &colorscheme,
                                        int explicitColors,
                                        int ignoredPaletteEntries,
                                        int omittedVariants,
                                        const QPalette &applicationPalette)
{
    QTemporaryFile previewFile;
    if (!previewFile.open() || previewFile.write(colorscheme) != colorscheme.size() || !previewFile.flush()) return std::nullopt;
    const auto palette = loadTerminalPaletteFile(previewFile.fileName(), applicationPalette);
    if (!palette) return std::nullopt;
    QVariantList ansi;
    for (const auto color : palette->colors.ansi) ansi.append(QColor::fromRgb(color));
    return QVariantMap{{QStringLiteral("name"), name},
                       {QStringLiteral("explicitColors"), explicitColors},
                       {QStringLiteral("ignoredPaletteEntries"), ignoredPaletteEntries},
                       {QStringLiteral("omittedVariants"), omittedVariants},
                       {QStringLiteral("foreground"), palette->colors.foreground},
                       {QStringLiteral("background"), palette->colors.background},
                       {QStringLiteral("selectionForeground"), palette->colors.selectionForeground},
                       {QStringLiteral("selectionBackground"), palette->colors.selectionBackground},
                       {QStringLiteral("cursor"), palette->colors.cursor},
                       {QStringLiteral("ansi"), ansi}};
}

std::optional<ParsedThemeSource> parseGhosttyOrKittyTheme(const QString &path, const QByteArray &sourceBytes, const QPalette &applicationPalette)
{
    QStringDecoder decoder{QStringDecoder::Utf8};
    QString text = decoder.decode(sourceBytes);
    if (decoder.hasError() || text.toUtf8() != sourceBytes) return std::nullopt;
    if (!text.isEmpty() && text.front() == QChar::ByteOrderMark) text.remove(0, 1);

    TerminalColors colors{};
    std::array<bool, 16> specifiedAnsi{};
    bool foregroundSeen = false;
    bool backgroundSeen = false;
    int explicitColors = 0;
    int ignoredPaletteEntries = 0;
    QString selectionForegroundReference;
    QString selectionBackgroundReference;
    const auto setColor = [&](const QString &key, const QString &value) {
        QColor *destination = nullptr;
        if (key == QLatin1String("foreground")) { destination = &colors.foreground; foregroundSeen = true; }
        else if (key == QLatin1String("background")) { destination = &colors.background; backgroundSeen = true; }
        else if (key == QLatin1String("cursor") || key == QLatin1String("cursor-color")) destination = &colors.cursor;
        else if (key == QLatin1String("cursor_text_color") || key == QLatin1String("cursor-text")) destination = &colors.cursorText;
        else if (key == QLatin1String("selection_foreground") || key == QLatin1String("selection-foreground")) destination = &colors.selectionForeground;
        else if (key == QLatin1String("selection_background") || key == QLatin1String("selection-background")) destination = &colors.selectionBackground;
        if (!destination) return true;
        if ((key == QLatin1String("selection-foreground") || key == QLatin1String("selection_foreground")
             || key == QLatin1String("selection-background") || key == QLatin1String("selection_background"))
            && (value == QLatin1String("cell-foreground") || value == QLatin1String("cell-background"))) {
            if (key == QLatin1String("selection-foreground") || key == QLatin1String("selection_foreground")) selectionForegroundReference = value;
            else selectionBackgroundReference = value;
            ++explicitColors;
            return true;
        }
        auto parsed = parseThemeColor(value);
        if (!parsed) return false;
        *destination = *parsed;
        if (key == QLatin1String("selection-foreground") || key == QLatin1String("selection_foreground")) selectionForegroundReference.clear();
        if (key == QLatin1String("selection-background") || key == QLatin1String("selection_background")) selectionBackgroundReference.clear();
        ++explicitColors;
        return true;
    };

    const auto lines = text.split(u'\n');
    for (QString line : lines) {
        line = line.trimmed();
        if (line.isEmpty() || line.startsWith(u'#') || line.startsWith(u';')) continue;
        QString key;
        QString value;
        const qsizetype equals = line.indexOf(u'=');
        if (equals >= 0) {
            key = line.left(equals).trimmed().toLower();
            value = line.mid(equals + 1).trimmed();
        } else {
            qsizetype separator = -1;
            for (qsizetype index = 0; index < line.size(); ++index) {
                if (line.at(index).isSpace()) {
                    separator = index;
                    break;
                }
            }
            if (separator < 1) continue;
            key = line.left(separator).trimmed().toLower();
            value = line.mid(separator).trimmed();
        }

        if (key == QLatin1String("palette")) {
            const qsizetype colorSeparator = value.indexOf(u'=');
            if (colorSeparator < 1) continue;
            bool indexOk = false;
            const int index = value.left(colorSeparator).trimmed().toInt(&indexOk);
            if (!indexOk || index < 0) continue;
            if (index > 15) {
                ++ignoredPaletteEntries;
                continue;
            }
            auto color = parseThemeColor(value.mid(colorSeparator + 1));
            if (!color) return std::nullopt;
            colors.ansi.resize(16);
            colors.ansi[index] = color->rgb();
            specifiedAnsi[size_t(index)] = true;
            ++explicitColors;
            continue;
        }
        if (key.startsWith(QLatin1String("color"))) {
            bool indexOk = false;
            const int index = key.mid(5).toInt(&indexOk);
            if (indexOk && index >= 0 && index <= 15) {
                auto color = parseThemeColor(value);
                if (!color) return std::nullopt;
                colors.ansi.resize(16);
                colors.ansi[index] = color->rgb();
                specifiedAnsi[size_t(index)] = true;
                ++explicitColors;
                continue;
            }
            if (indexOk && index > 15) ++ignoredPaletteEntries;
        }
        if (!setColor(key, value)) return std::nullopt;
    }
    if (!foregroundSeen || !backgroundSeen) return std::nullopt;
    const auto resolveSelection = [&colors](const QString &reference) {
        if (reference.isEmpty()) return QColor{};
        return reference == QLatin1String("cell-foreground") ? colors.foreground : colors.background;
    };
    if (!selectionForegroundReference.isEmpty()) colors.selectionForeground = resolveSelection(selectionForegroundReference);
    if (!selectionBackgroundReference.isEmpty()) colors.selectionBackground = resolveSelection(selectionBackgroundReference);

    // The terminal palette loader supplies application-aware defaults for omitted
    // ANSI and selection colors. Serialize only the allowlisted fields.
    const auto name = safeThemeName(QFileInfo(path).completeBaseName());
    const QByteArray native = serializePalette(name, colors, &specifiedAnsi);
    const auto preview = previewTheme(name, native, explicitColors, ignoredPaletteEntries, 0, applicationPalette);
    if (!preview) return std::nullopt;
    return ParsedThemeSource{name, native, *preview};
}

std::optional<ParsedThemeSource> parseWindowsTerminalScheme(const QJsonObject &object,
                                                            const QString &fallbackName,
                                                            const QPalette &applicationPalette)
{
    QString name = object.value(QStringLiteral("name")).toString();
    if (name.isEmpty()) name = fallbackName;
    name = safeThemeName(name);

    TerminalColors colors{};
    colors.ansi.resize(16);
    std::array<bool, 16> specifiedAnsi{};
    bool foregroundSeen = false;
    bool backgroundSeen = false;
    int explicitColors = 0;
    const auto setColor = [&](const QString &key, QColor *destination, bool *seen = nullptr) {
        const auto value = object.value(key);
        if (value.isUndefined()) return true;
        if (!value.isString()) return false;
        const auto parsed = parseThemeColor(value.toString());
        if (!parsed) return false;
        *destination = *parsed;
        if (seen) *seen = true;
        ++explicitColors;
        return true;
    };
    if (!setColor(QStringLiteral("foreground"), &colors.foreground, &foregroundSeen)
        || !setColor(QStringLiteral("background"), &colors.background, &backgroundSeen)
        || !setColor(QStringLiteral("cursorColor"), &colors.cursor)
        || !setColor(QStringLiteral("selectionBackground"), &colors.selectionBackground)) {
        return std::nullopt;
    }
    if (!foregroundSeen || !backgroundSeen) return std::nullopt;

    const std::array<QString, 8> normalNames{QStringLiteral("black"), QStringLiteral("red"), QStringLiteral("green"), QStringLiteral("yellow"),
                                             QStringLiteral("blue"), QStringLiteral("purple"), QStringLiteral("cyan"), QStringLiteral("white")};
    const std::array<QString, 8> brightNames{QStringLiteral("brightBlack"), QStringLiteral("brightRed"), QStringLiteral("brightGreen"), QStringLiteral("brightYellow"),
                                             QStringLiteral("brightBlue"), QStringLiteral("brightPurple"), QStringLiteral("brightCyan"), QStringLiteral("brightWhite")};
    for (int index = 0; index < 8; ++index) {
        for (const auto &[key, colorIndex] : {std::pair{normalNames[size_t(index)], index}, std::pair{brightNames[size_t(index)], index + 8}}) {
            const auto value = object.value(key);
            if (value.isUndefined()) continue;
            if (!value.isString()) return std::nullopt;
            const auto parsed = parseThemeColor(value.toString());
            if (!parsed) return std::nullopt;
            colors.ansi[colorIndex] = parsed->rgb();
            specifiedAnsi[size_t(colorIndex)] = true;
            ++explicitColors;
        }
    }
    const QByteArray native = serializePalette(name, colors, &specifiedAnsi);
    const auto preview = previewTheme(name, native, explicitColors, 0, 0, applicationPalette);
    if (!preview) return std::nullopt;
    return ParsedThemeSource{name, native, *preview};
}

std::optional<QByteArray> normalizeWindowsTerminalJson(const QByteArray &sourceBytes)
{
    QByteArray result;
    result.reserve(sourceBytes.size());
    bool inString = false;
    bool escaped = false;
    bool inLineComment = false;
    bool inBlockComment = false;
    for (qsizetype index = 0; index < sourceBytes.size(); ++index) {
        const char character = sourceBytes.at(index);
        const char next = index + 1 < sourceBytes.size() ? sourceBytes.at(index + 1) : '\0';
        if (inLineComment) {
            if (character == '\n' || character == '\r') {
                inLineComment = false;
                result.append(character);
            } else {
                result.append(' ');
            }
            continue;
        }
        if (inBlockComment) {
            if (character == '*' && next == '/') {
                result.append("  ");
                ++index;
                inBlockComment = false;
            } else {
                result.append(character == '\n' || character == '\r' ? character : ' ');
            }
            continue;
        }
        if (inString) {
            result.append(character);
            if (escaped) escaped = false;
            else if (character == '\\') escaped = true;
            else if (character == '"') inString = false;
            continue;
        }
        if (character == '"') {
            inString = true;
            result.append(character);
        } else if (character == '/' && next == '/') {
            inLineComment = true;
            result.append("  ");
            ++index;
        } else if (character == '/' && next == '*') {
            inBlockComment = true;
            result.append("  ");
            ++index;
        } else {
            result.append(character);
        }
    }
    if (inBlockComment || inString) return std::nullopt;
    if (result.startsWith("\xEF\xBB\xBF")) result.remove(0, 3);

    inString = false;
    escaped = false;
    for (qsizetype index = 0; index < result.size(); ++index) {
        const char character = result.at(index);
        if (inString) {
            if (escaped) escaped = false;
            else if (character == '\\') escaped = true;
            else if (character == '"') inString = false;
            continue;
        }
        if (character == '"') {
            inString = true;
            continue;
        }
        if (character != ',') continue;
        qsizetype next = index + 1;
        while (next < result.size() && (result.at(next) == ' ' || result.at(next) == '\t' || result.at(next) == '\n' || result.at(next) == '\r')) ++next;
        if (next < result.size() && (result.at(next) == '}' || result.at(next) == ']')) result[index] = ' ';
    }
    return result;
}

std::optional<QVector<ParsedThemeSource>> parseWindowsTerminalFile(const QByteArray &sourceBytes,
                                                                   const QString &sourceName,
                                                                   const QPalette &applicationPalette)
{
    const auto normalized = normalizeWindowsTerminalJson(sourceBytes);
    if (!normalized) return std::nullopt;
    QJsonParseError parseError;
    const auto document = QJsonDocument::fromJson(*normalized, &parseError);
    if (parseError.error != QJsonParseError::NoError || !document.isObject()) return std::nullopt;
    const QJsonObject root = document.object();
    QVector<QJsonObject> schemes;
    const auto schemesValue = root.value(QStringLiteral("schemes"));
    if (schemesValue.isArray()) {
        for (const auto &value : schemesValue.toArray()) {
            if (!value.isObject()) return std::nullopt;
            schemes.append(value.toObject());
        }
    } else if (schemesValue.isUndefined() && root.contains(QStringLiteral("name"))) {
        schemes.append(root);
    } else {
        return std::nullopt;
    }
    if (schemes.isEmpty() || schemes.size() > maximumThemeImportFiles) return std::nullopt;

    QVector<ParsedThemeSource> parsed;
    parsed.reserve(schemes.size());
    const QString baseName = QFileInfo(sourceName).completeBaseName();
    for (qsizetype index = 0; index < schemes.size(); ++index) {
        const QString fallbackName = schemes.size() == 1 ? baseName : QStringLiteral("%1 (%2)").arg(baseName).arg(index + 1);
        const auto scheme = parseWindowsTerminalScheme(schemes.at(index), fallbackName, applicationPalette);
        if (!scheme) return std::nullopt;
        parsed.append(*scheme);
    }
    return parsed;
}

bool parseItermColorDictionary(QXmlStreamReader &xml, QColor &color)
{
    double red = 0.0;
    double green = 0.0;
    double blue = 0.0;
    double alpha = 1.0;
    bool redSeen = false;
    bool greenSeen = false;
    bool blueSeen = false;
    bool colorSpaceValid = true;
    while (xml.readNextStartElement()) {
        if (xml.name() != QLatin1String("key")) return false;
        const QString key = xml.readElementText();
        if (!xml.readNextStartElement()) return false;
        if (key == QLatin1String("Color Space")) {
            colorSpaceValid = xml.name() == QLatin1String("string") && xml.readElementText().compare(QLatin1String("sRGB"), Qt::CaseInsensitive) == 0;
            if (!colorSpaceValid) return false;
            continue;
        }
        double *component = nullptr;
        if (key == QLatin1String("Red Component")) { component = &red; redSeen = true; }
        else if (key == QLatin1String("Green Component")) { component = &green; greenSeen = true; }
        else if (key == QLatin1String("Blue Component")) { component = &blue; blueSeen = true; }
        else if (key == QLatin1String("Alpha Component")) component = &alpha;
        if (!component) {
            xml.skipCurrentElement();
            continue;
        }
        if (xml.name() != QLatin1String("real") && xml.name() != QLatin1String("integer")) return false;
        bool valid = false;
        *component = xml.readElementText().toDouble(&valid);
        if (!valid || !std::isfinite(*component) || *component < 0.0 || *component > 1.0) return false;
    }
    if (xml.hasError() || !colorSpaceValid || !redSeen || !greenSeen || !blueSeen || alpha < 1.0) return false;
    color = QColor::fromRgbF(red, green, blue);
    return color.isValid();
}

std::optional<QVector<ParsedThemeSource>> parseItermColorPreset(const QString &path,
                                                               const QByteArray &sourceBytes,
                                                               const QPalette &applicationPalette)
{
    QXmlStreamReader xml(sourceBytes);
    if (!xml.readNextStartElement() || xml.name() != QLatin1String("plist") || !xml.readNextStartElement() || xml.name() != QLatin1String("dict")) {
        return std::nullopt;
    }

    const QString name = safeThemeName(QFileInfo(path).completeBaseName());
    QMap<QString, QColor> baseFields;
    QMap<QString, QColor> lightFields;
    QMap<QString, QColor> darkFields;
    int ignoredPaletteEntries = 0;
    while (xml.readNextStartElement()) {
        if (xml.name() != QLatin1String("key")) return std::nullopt;
        QString key = xml.readElementText();
        if (!xml.readNextStartElement()) return std::nullopt;
        if (xml.name() != QLatin1String("dict")) {
            xml.skipCurrentElement();
            continue;
        }

        QMap<QString, QColor> *fields = &baseFields;
        if (key.endsWith(QLatin1String(" (Dark)"))) {
            key.chop(7);
            fields = &darkFields;
        } else if (key.endsWith(QLatin1String(" (Light)"))) {
            key.chop(8);
            fields = &lightFields;
        }
        QString field;
        int ansiIndex = -1;
        if (key.startsWith(QLatin1String("Ansi "))) {
            const qsizetype colorEnd = key.indexOf(QLatin1String(" Color"), 5);
            if (colorEnd > 5) {
                bool indexOk = false;
                const int index = key.mid(5, colorEnd - 5).toInt(&indexOk);
                if (indexOk && colorEnd + 6 == key.size()) ansiIndex = index;
            }
        }
        if (ansiIndex > 15) {
            ++ignoredPaletteEntries;
            xml.skipCurrentElement();
            continue;
        }
        if (ansiIndex >= 0) field = QStringLiteral("ansi%1").arg(ansiIndex);
        else if (key == QLatin1String("Foreground Color")) field = QStringLiteral("foreground");
        else if (key == QLatin1String("Background Color")) field = QStringLiteral("background");
        else if (key == QLatin1String("Cursor Color")) field = QStringLiteral("cursor");
        else if (key == QLatin1String("Cursor Text Color")) field = QStringLiteral("cursorText");
        else if (key == QLatin1String("Selection Color")) field = QStringLiteral("selectionBackground");
        else if (key == QLatin1String("Selected Text Color")) field = QStringLiteral("selectionForeground");
        else if (key == QLatin1String("Bold Color")) field = QStringLiteral("boldForeground");
        if (field.isEmpty()) {
            xml.skipCurrentElement();
            continue;
        }

        QColor color;
        if (!parseItermColorDictionary(xml, color)) return std::nullopt;
        fields->insert(field, color);
    }
    while (!xml.atEnd()) xml.readNext();
    if (xml.hasError() || !baseFields.contains(QStringLiteral("foreground")) || !baseFields.contains(QStringLiteral("background"))) return std::nullopt;

    const auto buildColors = [](const QMap<QString, QColor> &fields, TerminalColors &colors, std::array<bool, 16> &specifiedAnsi) {
        colors.ansi.resize(16);
        for (auto iterator = fields.cbegin(); iterator != fields.cend(); ++iterator) {
            const QString &field = iterator.key();
            const QColor &color = iterator.value();
            if (field.startsWith(QLatin1String("ansi"))) {
                bool indexOk = false;
                const int index = field.mid(4).toInt(&indexOk);
                if (!indexOk || index < 0 || index > 15) return false;
                colors.ansi[index] = color.rgb();
                specifiedAnsi[size_t(index)] = true;
            } else if (field == QLatin1String("foreground")) colors.foreground = color;
            else if (field == QLatin1String("background")) colors.background = color;
            else if (field == QLatin1String("cursor")) colors.cursor = color;
            else if (field == QLatin1String("cursorText")) colors.cursorText = color;
            else if (field == QLatin1String("selectionForeground")) colors.selectionForeground = color;
            else if (field == QLatin1String("selectionBackground")) colors.selectionBackground = color;
            else if (field == QLatin1String("boldForeground")) colors.boldForeground = color;
        }
        return true;
    };

    TerminalColors baseColors{};
    std::array<bool, 16> baseAnsi{};
    if (!buildColors(baseFields, baseColors, baseAnsi)) return std::nullopt;
    QVector<ParsedThemeSource> parsed;
    const auto appendScheme = [&](const QString &schemeName,
                                  const QString &variant,
                                  const QMap<QString, QColor> &variantFields) {
        TerminalColors colors = baseColors;
        std::array<bool, 16> specifiedAnsi = baseAnsi;
        if (!buildColors(variantFields, colors, specifiedAnsi)) return false;
        const int explicitColors = int(baseFields.size() + variantFields.size());
        const auto native = serializePalette(schemeName, colors, &specifiedAnsi);
        const auto preview = previewTheme(schemeName, native, explicitColors, ignoredPaletteEntries, 0, applicationPalette);
        if (!preview) return false;
        parsed.append(ParsedThemeSource{schemeName, native, *preview, variant});
        return true;
    };
    if (!appendScheme(name, {}, {})) return std::nullopt;
    if (!lightFields.isEmpty() && !appendScheme(name + QStringLiteral(" (Light)"), QStringLiteral("light"), lightFields)) return std::nullopt;
    if (!darkFields.isEmpty() && !appendScheme(name + QStringLiteral(" (Dark)"), QStringLiteral("dark"), darkFields)) return std::nullopt;
    return parsed;
}

std::optional<QVector<ParsedThemeSource>> parseThemeSource(const QString &path, const QByteArray &sourceBytes, const QPalette &applicationPalette)
{
    const QFileInfo info{path};
    if (info.suffix().compare(QLatin1String("colorscheme"), Qt::CaseInsensitive) == 0) {
        // Parse the reviewed bytes from a private snapshot. Reopening the
        // original path here could import different contents than the digest
        // associated with the review if the source changed during parsing.
        QTemporaryFile sourceSnapshot;
        if (!sourceSnapshot.open() || sourceSnapshot.write(sourceBytes) != sourceBytes.size() || !sourceSnapshot.flush()) return std::nullopt;
        const QString snapshotPath = sourceSnapshot.fileName();
        const auto palette = loadTerminalPaletteFile(snapshotPath, applicationPalette);
        if (!palette) return std::nullopt;
        const auto name = safeThemeName(palette->description.isEmpty() ? info.completeBaseName() : palette->description);
        const KConfig sourceConfig{snapshotPath, KConfig::SimpleConfig};
        QStringList colorGroups{QStringLiteral("Foreground"), QStringLiteral("Background"), QStringLiteral("SelectionForeground"),
                                QStringLiteral("SelectionBackground"), QStringLiteral("Cursor"), QStringLiteral("CursorText"),
                                QStringLiteral("ForegroundIntense"), QStringLiteral("ForegroundFaint"), QStringLiteral("BackgroundFaint")};
        for (int index = 0; index < 8; ++index) {
            colorGroups.append(QStringLiteral("Color%1").arg(index));
            colorGroups.append(QStringLiteral("Color%1Intense").arg(index));
            colorGroups.append(QStringLiteral("Color%1Faint").arg(index));
        }
        const int explicitColors = int(std::ranges::count_if(colorGroups, [&sourceConfig](const QString &group) {
            return sourceConfig.group(group).hasKey(QStringLiteral("Color"));
        }));
        const auto native = serializePalette(name, palette->colors);
        const auto preview = previewTheme(name, native, explicitColors, 0, 0, applicationPalette);
        if (!preview) return std::nullopt;
        return QVector<ParsedThemeSource>{ParsedThemeSource{name, native, *preview}};
    }
    if (info.suffix().compare(QLatin1String("conf"), Qt::CaseInsensitive) == 0) {
        const auto parsed = parseGhosttyOrKittyTheme(path, sourceBytes, applicationPalette);
        if (!parsed) return std::nullopt;
        return QVector<ParsedThemeSource>{*parsed};
    }
    if (info.suffix().compare(QLatin1String("itermcolors"), Qt::CaseInsensitive) == 0) {
        return parseItermColorPreset(path, sourceBytes, applicationPalette);
    }
    if (info.suffix().compare(QLatin1String("json"), Qt::CaseInsensitive) == 0) {
        return parseWindowsTerminalFile(sourceBytes, info.fileName(), applicationPalette);
    }
    return std::nullopt;
}
}

TerminalPaletteModel::TerminalPaletteModel(TerminalSettings *settings, QObject *parent)
    : QObject{parent}
    , m_settings{settings}
{
    Q_ASSERT(settings);

    connect(settings, &TerminalSettings::colorSchemeChanged, this, &TerminalPaletteModel::changed);
}

TerminalPaletteModel::~TerminalPaletteModel() = default;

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

QVariantList TerminalPaletteModel::remoteThemes() const
{
    return m_remoteThemes;
}

bool TerminalPaletteModel::remoteCatalogLoading() const
{
    return m_remoteCatalogLoading;
}

bool TerminalPaletteModel::remoteThemeDownloading() const
{
    return m_remoteThemeDownloading;
}

bool TerminalPaletteModel::remoteCatalogLoaded() const
{
    return m_remoteCatalogLoaded;
}

QString TerminalPaletteModel::remoteCatalogError() const
{
    return m_remoteCatalogError;
}

QString TerminalPaletteModel::remoteThemeError() const
{
    return m_remoteThemeError;
}

QVariantList TerminalPaletteModel::parseRemoteThemeCatalog(const QByteArray &json)
{
    if (json.isEmpty() || json.size() > maximumRemoteThemeCatalogBytes) return {};
    QJsonParseError parseError;
    const QJsonDocument document = QJsonDocument::fromJson(json, &parseError);
    if (parseError.error != QJsonParseError::NoError || !document.isArray()) return {};

    QVariantList themes;
    QSet<QString> paths;
    const auto entries = document.array();
    for (const auto &entry : entries) {
        if (themes.size() >= maximumRemoteThemeCatalogEntries || !entry.isObject()) break;
        const auto object = entry.toObject();
        const QString path = object.value(QStringLiteral("path")).toString();
        if (object.value(QStringLiteral("type")).toString() != QLatin1String("file") || !validRemoteThemePath(path) || paths.contains(path)) continue;
        paths.insert(path);

        QString name = QFileInfo(path).fileName();
        name.chop(QStringLiteral(".itermcolors").size());
        themes.append(QVariantMap{{QStringLiteral("name"), safeThemeName(name)}, {QStringLiteral("path"), path}});
    }
    std::sort(themes.begin(), themes.end(), [](const QVariant &left, const QVariant &right) {
        const QString leftName = left.toMap().value(QStringLiteral("name")).toString();
        const QString rightName = right.toMap().value(QStringLiteral("name")).toString();
        const int order = QString::compare(leftName, rightName, Qt::CaseInsensitive);
        return order == 0 ? leftName < rightName : order < 0;
    });
    return themes;
}

void TerminalPaletteModel::loadRemoteThemeCatalog(bool forceRefresh)
{
    if (m_remoteReply || (!forceRefresh && m_remoteCatalogLoaded)) return;

    m_remoteCatalogError.clear();
    m_remoteBody.clear();
    m_remoteOversized = false;
    m_remoteCatalogLoading = true;
    m_remoteThemeDownloading = false;
    if (!m_network) m_network = new QNetworkAccessManager(this);

    QNetworkRequest request{QUrl(QStringLiteral("https://api.github.com/repos/mbadolato/iTerm2-Color-Schemes/contents/schemes?ref=master"))};
    request.setRawHeader("Accept", "application/vnd.github+json");
    request.setRawHeader("User-Agent", "kwiNG-theme-catalog");
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
    request.setAttribute(QNetworkRequest::CacheLoadControlAttribute, QNetworkRequest::AlwaysNetwork);
    request.setAttribute(QNetworkRequest::CacheSaveControlAttribute, false);
    request.setAttribute(QNetworkRequest::CookieLoadControlAttribute, QNetworkRequest::Manual);
    request.setAttribute(QNetworkRequest::CookieSaveControlAttribute, QNetworkRequest::Manual);
    request.setAttribute(QNetworkRequest::AuthenticationReuseAttribute, QNetworkRequest::Manual);
    request.setTransferTimeout(20000);

    m_remoteReply = m_network->get(request);
    m_remoteReply->setReadBufferSize(maximumRemoteThemeCatalogBytes + 1);
    connect(m_remoteReply, &QNetworkReply::sslErrors, this, [this](const QList<QSslError> &) {
        if (m_remoteReply) m_remoteReply->abort();
    });
    connect(m_remoteReply, &QNetworkReply::readyRead, this, [this] {
        if (!m_remoteReply || !m_remoteCatalogLoading) return;
        m_remoteBody += m_remoteReply->readAll();
        if (m_remoteBody.size() > maximumRemoteThemeCatalogBytes) {
            m_remoteOversized = true;
            m_remoteReply->abort();
        }
    });
    connect(m_remoteReply, &QNetworkReply::finished, this, [this] { finishRemoteRequest(m_remoteReply); });
    Q_EMIT remoteStateChanged();
}

void TerminalPaletteModel::downloadRemoteTheme(const QString &path)
{
    if (m_remoteReply || !validRemoteThemePath(path) || !m_remoteCatalogLoaded
        || std::none_of(m_remoteThemes.cbegin(), m_remoteThemes.cend(), [&path](const QVariant &entry) {
               return entry.toMap().value(QStringLiteral("path")).toString() == path;
           })) {
        m_remoteThemeError = i18nc("@info", "Choose a theme from the online catalog and try again.");
        Q_EMIT remoteStateChanged();
        return;
    }

    m_remoteImportDirectory.reset();
    m_pendingSchemeImports.clear();
    m_importRevision.clear();
    m_remoteThemePath = path;
    m_remoteThemeError.clear();
    m_remoteCatalogError.clear();
    m_remoteBody.clear();
    m_remoteOversized = false;
    m_remoteCatalogLoading = false;
    m_remoteThemeDownloading = true;
    if (!m_network) m_network = new QNetworkAccessManager(this);

    const QString encodedPath = QString::fromLatin1(QUrl::toPercentEncoding(path, "/"));
    const QUrl url{QStringLiteral("https://raw.githubusercontent.com/mbadolato/iTerm2-Color-Schemes/master/") + encodedPath};
    QNetworkRequest request{url};
    request.setRawHeader("Accept", "application/octet-stream");
    request.setRawHeader("User-Agent", "kwiNG-theme-catalog");
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
    request.setAttribute(QNetworkRequest::CacheLoadControlAttribute, QNetworkRequest::AlwaysNetwork);
    request.setAttribute(QNetworkRequest::CacheSaveControlAttribute, false);
    request.setAttribute(QNetworkRequest::CookieLoadControlAttribute, QNetworkRequest::Manual);
    request.setAttribute(QNetworkRequest::CookieSaveControlAttribute, QNetworkRequest::Manual);
    request.setAttribute(QNetworkRequest::AuthenticationReuseAttribute, QNetworkRequest::Manual);
    request.setTransferTimeout(20000);

    m_remoteReply = m_network->get(request);
    m_remoteReply->setReadBufferSize(maximumThemeImportBytes + 1);
    connect(m_remoteReply, &QNetworkReply::sslErrors, this, [this](const QList<QSslError> &) {
        if (m_remoteReply) m_remoteReply->abort();
    });
    connect(m_remoteReply, &QNetworkReply::readyRead, this, [this] {
        if (!m_remoteReply || !m_remoteThemeDownloading) return;
        m_remoteBody += m_remoteReply->readAll();
        if (m_remoteBody.size() > maximumThemeImportBytes) {
            m_remoteOversized = true;
            m_remoteReply->abort();
        }
    });
    connect(m_remoteReply, &QNetworkReply::finished, this, [this] { finishRemoteRequest(m_remoteReply); });
    Q_EMIT remoteStateChanged();
}

void TerminalPaletteModel::cancelRemoteThemeDownload()
{
    if (!m_remoteThemeDownloading) return;
    QNetworkReply *reply = m_remoteReply;
    m_remoteReply = nullptr;
    m_remoteThemeDownloading = false;
    m_remoteBody.clear();
    m_remoteThemePath.clear();
    if (reply) {
        disconnect(reply, nullptr, this, nullptr);
        reply->abort();
        reply->deleteLater();
    }
    Q_EMIT remoteStateChanged();
}

void TerminalPaletteModel::finishRemoteRequest(QNetworkReply *reply)
{
    if (!reply) return;
    reply->deleteLater();
    if (reply != m_remoteReply) return;

    m_remoteBody += reply->readAll();
    const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    const auto networkError = reply->error();
    const QString networkMessage = reply->errorString();
    m_remoteReply = nullptr;

    if (m_remoteCatalogLoading) {
        m_remoteCatalogLoading = false;
        if (networkError != QNetworkReply::NoError || status != 200 || m_remoteOversized) {
            m_remoteCatalogError = m_remoteOversized
                ? i18nc("@info", "The online theme catalog exceeded its 4 MiB limit.")
                : i18nc("@info", "Could not load the online theme catalog (HTTP %1): %2", status, networkMessage);
        } else {
            const QVariantList parsed = parseRemoteThemeCatalog(m_remoteBody);
            if (parsed.isEmpty()) {
                m_remoteCatalogError = i18nc("@info", "The online theme catalog did not contain supported color schemes.");
            } else {
                m_remoteThemes = parsed;
                m_remoteCatalogLoaded = true;
                m_remoteCatalogError.clear();
            }
        }
        m_remoteBody.clear();
        Q_EMIT remoteStateChanged();
        return;
    }

    if (!m_remoteThemeDownloading) return;
    m_remoteThemeDownloading = false;
    QVariantMap result;
    if (networkError != QNetworkReply::NoError || status != 200 || m_remoteOversized || m_remoteBody.isEmpty()) {
        m_remoteThemeError = m_remoteOversized
            ? i18nc("@info", "The downloaded color scheme exceeded its 256 KiB limit.")
            : i18nc("@info", "Could not download this color scheme (HTTP %1): %2", status, networkMessage);
        result = {{QStringLiteral("valid"), false}, {QStringLiteral("error"), m_remoteThemeError}};
        setError(m_remoteThemeError);
    } else {
        auto temporaryDirectory = std::make_unique<QTemporaryDir>();
        const QString fileName = QFileInfo(m_remoteThemePath).fileName();
        const QString path = QDir(temporaryDirectory->path()).filePath(fileName);
        QSaveFile file(path);
        if (!temporaryDirectory->isValid() || !validRemoteThemePath(m_remoteThemePath) || !file.open(QIODevice::WriteOnly)
            || !file.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner) || file.write(m_remoteBody) != m_remoteBody.size() || !file.commit()) {
            m_remoteThemeError = i18nc("@info", "Could not prepare the downloaded color scheme for review.");
            result = {{QStringLiteral("valid"), false}, {QStringLiteral("error"), m_remoteThemeError}};
            setError(m_remoteThemeError);
        } else {
            result = reviewSchemeImportsInternal({QUrl::fromLocalFile(path)});
            if (result.value(QStringLiteral("valid")).toBool()) {
                m_remoteImportDirectory = std::move(temporaryDirectory);
                m_remoteThemeError.clear();
            } else {
                m_remoteThemeError = result.value(QStringLiteral("error")).toString();
            }
        }
    }
    m_remoteThemePath.clear();
    m_remoteBody.clear();
    Q_EMIT remoteStateChanged();
    Q_EMIT remoteThemeReviewReady(result);
}

void TerminalPaletteModel::discardReviewedSchemeImports(const QString &revision)
{
    if (revision.isEmpty() || revision != m_importRevision) return;
    m_pendingSchemeImports.clear();
    m_importRevision.clear();
    m_remoteImportDirectory.reset();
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
        setError(i18nc("@info", "Choose a local Konsole color scheme file."));

        return false;
    }

    const QFileInfo source{url.toLocalFile()};

    if (!source.isFile() || !source.isReadable() || source.size() > 256 * 1024) {
        setError(i18nc("@info", "The color scheme could not be read or is too large."));

        return false;
    }

    const auto palette = loadTerminalPaletteFile(source.filePath(), QGuiApplication::palette());

    if (!palette) {
        setError(i18nc("@info", "This file does not contain a valid terminal color scheme."));

        return false;
    }

    if (!validateName({}, palette->description.trimmed())) {
        return false;
    }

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

QVariantMap TerminalPaletteModel::reviewSchemeImports(const QVariantList &sources)
{
    m_remoteImportDirectory.reset();
    return reviewSchemeImportsInternal(sources);
}

QVariantMap TerminalPaletteModel::reviewSchemeImportsInternal(const QVariantList &sources)
{
    m_pendingSchemeImports.clear();
    m_importRevision.clear();
    if (sources.isEmpty() || sources.size() > maximumThemeImportFiles) {
        const QString error = i18nc("@info", "Choose between 1 and %1 local color scheme files.", maximumThemeImportFiles);
        setError(error);
        return {{QStringLiteral("valid"), false}, {QStringLiteral("error"), error}};
    }

    refresh();
    QSet<QString> usedNames;
    for (const auto &entry : entries()) {
        const auto values = entry.toMap();
        if (values.value(QStringLiteral("editable")).toBool()) {
            usedNames.insert(values.value(QStringLiteral("name")).toString().toCaseFolded());
        }
    }

    QSet<QString> paths;
    QVector<PendingSchemeImport> pending;
    QVariantList preview;
    for (const auto &value : sources) {
        const QUrl url = value.toUrl();
        if (!url.isLocalFile() || !url.host().isEmpty()) {
            const QString error = i18nc("@info", "Import only reads local color scheme files.");
            setError(error);
            return {{QStringLiteral("valid"), false}, {QStringLiteral("error"), error}};
        }
        const QFileInfo info{url.toLocalFile()};
        const QString path = info.canonicalFilePath();
        QFile source(info.filePath());
        if (path.isEmpty() || !info.isFile() || info.isSymLink() || !info.isReadable() || info.size() < 1 || info.size() > maximumThemeImportBytes
            || paths.contains(path) || !source.open(QIODevice::ReadOnly)) {
            const QString error = i18nc("@info", "A selected color scheme is unreadable, repeated, linked, or larger than 256 KiB.");
            setError(error);
            return {{QStringLiteral("valid"), false}, {QStringLiteral("error"), error}};
        }
        paths.insert(path);
        const QByteArray bytes = source.read(maximumThemeImportBytes + 1);
        if (bytes.size() > maximumThemeImportBytes || !source.atEnd() || bytes.size() != info.size()) {
            const QString error = i18nc("@info", "A selected color scheme changed or could not be read completely.");
            setError(error);
            return {{QStringLiteral("valid"), false}, {QStringLiteral("error"), error}};
        }
        auto parsed = parseThemeSource(path, bytes, QGuiApplication::palette());
        if (!parsed || parsed->isEmpty()) {
            const QString error = i18nc("@info", "%1 is not a supported Konsole, Ghostty, kitty, iTerm2, or Windows Terminal color scheme.", info.fileName());
            setError(error);
            return {{QStringLiteral("valid"), false}, {QStringLiteral("error"), error}};
        }
        const QString sourceGroup = QUuid::createUuid().toString(QUuid::WithoutBraces);
        if (pending.size() + parsed->size() > maximumThemeImportFiles) {
            const QString error = i18nc("@info", "A batch can contain at most %1 imported color schemes.", maximumThemeImportFiles);
            setError(error);
            return {{QStringLiteral("valid"), false}, {QStringLiteral("error"), error}};
        }

        const QByteArray descriptionPrefix{"[General]\nDescription="};
        for (auto parsedScheme : *parsed) {
            QString name = parsedScheme.name;
            const QString base = name.left(72).trimmed();
            for (int suffix = 2; usedNames.contains(name.toCaseFolded()); ++suffix) {
                const QString addition = QStringLiteral(" (%1)").arg(suffix);
                name = base.left(80 - addition.size()).trimmed() + addition;
            }
            usedNames.insert(name.toCaseFolded());
            const qsizetype descriptionEnd = parsedScheme.colorscheme.indexOf('\n', descriptionPrefix.size());
            if (!parsedScheme.colorscheme.startsWith(descriptionPrefix) || descriptionEnd < 0) {
                const QString error = i18nc("@info", "Could not prepare the reviewed color scheme.");
                setError(error);
                return {{QStringLiteral("valid"), false}, {QStringLiteral("error"), error}};
            }
            parsedScheme.colorscheme.replace(descriptionPrefix.size(), descriptionEnd - descriptionPrefix.size(), name.toUtf8());
            parsedScheme.name = name;
            parsedScheme.preview.insert(QStringLiteral("name"), name);
            parsedScheme.preview.insert(QStringLiteral("source"), info.fileName());
            parsedScheme.preview.insert(QStringLiteral("sourceGroup"), sourceGroup);
            if (!parsedScheme.appearanceVariant.isEmpty()) {
                parsedScheme.preview.insert(QStringLiteral("appearanceVariant"), parsedScheme.appearanceVariant);
            }
            pending.append({path,
                            QCryptographicHash::hash(bytes, QCryptographicHash::Sha256),
                            name,
                            parsedScheme.colorscheme,
                            parsedScheme.preview,
                            parsedScheme.appearanceVariant});
            preview.append(parsedScheme.preview);
        }
    }

    m_importRevision = QUuid::createUuid().toString(QUuid::WithoutBraces);
    m_pendingSchemeImports = std::move(pending);
    clearError();
    return {{QStringLiteral("valid"), true}, {QStringLiteral("revision"), m_importRevision}, {QStringLiteral("entries"), preview}};
}

bool TerminalPaletteModel::importReviewedSchemes(const QString &revision, bool applyFirst)
{
    if (revision.isEmpty() || revision != m_importRevision || m_pendingSchemeImports.isEmpty()) {
        setError(i18nc("@info", "Review these color schemes again before importing them."));
        return false;
    }

    refresh();
    QSet<QString> usedNames;
    for (const auto &entry : entries()) {
        const auto values = entry.toMap();
        if (values.value(QStringLiteral("editable")).toBool()) usedNames.insert(values.value(QStringLiteral("name")).toString().toCaseFolded());
    }
    for (const auto &pending : m_pendingSchemeImports) {
        QFile source(pending.sourcePath);
        const QFileInfo info(pending.sourcePath);
        if (!info.isFile() || info.isSymLink() || !source.open(QIODevice::ReadOnly) || info.size() > maximumThemeImportBytes) {
            source.close();
            setError(i18nc("@info", "A source color scheme changed after review. Review the current files again."));
            m_pendingSchemeImports.clear();
            m_importRevision.clear();
            m_remoteImportDirectory.reset();
            return false;
        }
        const QByteArray bytes = source.read(maximumThemeImportBytes + 1);
        if (bytes.size() > maximumThemeImportBytes || !source.atEnd()
            || QCryptographicHash::hash(bytes, QCryptographicHash::Sha256) != pending.sourceDigest) {
            source.close();
            setError(i18nc("@info", "A source color scheme changed after review. Review the current files again."));
            m_pendingSchemeImports.clear();
            m_importRevision.clear();
            m_remoteImportDirectory.reset();
            return false;
        }
        if (usedNames.contains(pending.name.toCaseFolded())) {
            source.close();
            setError(i18nc("@info", "A color scheme with the reviewed name now exists. Review the import again."));
            m_pendingSchemeImports.clear();
            m_importRevision.clear();
            m_remoteImportDirectory.reset();
            return false;
        }
        usedNames.insert(pending.name.toCaseFolded());
    }

    const QString targetDirectory = userDirectory();
    if (!QDir{}.mkpath(targetDirectory)) {
        setError(i18nc("@info", "The color scheme directory could not be created."));
        return false;
    }

    std::vector<std::unique_ptr<QTemporaryFile>> staged;
    QStringList destinations;
    staged.reserve(size_t(m_pendingSchemeImports.size()));
    destinations.reserve(m_pendingSchemeImports.size());
    for (const auto &pending : m_pendingSchemeImports) {
        auto file = std::make_unique<QTemporaryFile>(QDir(targetDirectory).filePath(QStringLiteral(".kwi-import-XXXXXX")));
        if (!file->open() || !file->setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner)
            || file->write(pending.colorscheme) != pending.colorscheme.size() || !file->flush()) {
            setError(i18nc("@info", "Could not stage every reviewed color scheme; no scheme was imported."));
            return false;
        }
        file->close();
        destinations.append(QDir(targetDirectory).filePath(QUuid::createUuid().toString(QUuid::WithoutBraces) + QStringLiteral(".colorscheme")));
        staged.push_back(std::move(file));
    }

    QStringList committed;
    for (size_t index = 0; index < staged.size(); ++index) {
        if (!staged[index]->rename(destinations.at(qsizetype(index)))) {
            bool rollbackSucceeded = true;
            for (const auto &path : committed) rollbackSucceeded &= QFile::remove(path);
            refresh();
            setError(rollbackSucceeded ? i18nc("@info", "The color scheme batch could not be saved; imported files were rolled back.")
                                       : i18nc("@info", "The color scheme batch could not be saved and rollback was incomplete. Check the color scheme folder."));
            return false;
        }
        staged[index]->setAutoRemove(false);
        committed.append(destinations.at(qsizetype(index)));
    }

    const QString firstId = QStringLiteral("user:") + QFileInfo(destinations.constFirst()).fileName();
    refresh();
    if (applyFirst) {
        const QString firstSource = m_pendingSchemeImports.constFirst().sourcePath;
        QString fallbackId;
        QString lightId;
        QString darkId;
        for (qsizetype index = 0; index < m_pendingSchemeImports.size(); ++index) {
            const auto &pending = m_pendingSchemeImports.at(index);
            if (pending.sourcePath != firstSource) continue;
            const QString id = QStringLiteral("user:") + QFileInfo(destinations.at(index)).fileName();
            if (pending.appearanceVariant == QLatin1String("light")) lightId = id;
            else if (pending.appearanceVariant == QLatin1String("dark")) darkId = id;
            else if (fallbackId.isEmpty()) fallbackId = id;
        }
        if (!lightId.isEmpty() && !darkId.isEmpty()) {
            m_settings->setColorScheme(fallbackId.isEmpty() ? firstId : fallbackId);
            m_settings->setLightColorScheme(lightId);
            m_settings->setDarkColorScheme(darkId);
        } else {
            m_settings->setColorScheme(firstId);
        }
        m_settings->save();
    }
    m_pendingSchemeImports.clear();
    m_importRevision.clear();
    m_remoteImportDirectory.reset();
    clearError();
    return true;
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
        for (int index = 0; index < colors.ansi.size(); ++index) {
            const auto group = QByteArray("Color") + QByteArray::number(index % 8) + (index >= 8 ? QByteArray("Intense") : QByteArray{});
            if (!writeColor(group, QColor::fromRgb(colors.ansi[index]))) {
                setError(i18nc("@info", "Could not export the color scheme."));
                return false;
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
                                      const QColor &cursorText)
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

    if ((boldForeground.isValid() && boldForeground.alpha() != 255) || ansi.size() != 16 || (cursor.isValid() && cursor.alpha() != 255)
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

    for (int index{0}; index < 16; ++index) {
        KConfigGroup(&config, QStringLiteral("Color%1%2").arg(index % 8).arg(index >= 8 ? QStringLiteral("Intense") : QString{}))
            .writeEntry("Color", colors[index + 4]);
    }

    if (!syncConfig(config)) {
        setError(i18nc("@info", "The color scheme could not be saved."));

        return false;
    }

    refresh();
    m_settings->setColorScheme(savedId);
    m_settings->save();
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
