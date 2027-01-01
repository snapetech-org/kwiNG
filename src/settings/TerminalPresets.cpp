// SPDX-FileCopyrightText: 2026 Eike Hein <hein@kde.org>
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

#include "TerminalPresets.h"
#include "ConfigSync_p.h"
#include "TerminalSettings.h"
#include "WorkflowStore.h"

#include <KConfig>
#include <KConfigGroup>
#include <KDirWatch>
#include <KLocalizedString>
#include <QDir>
#include <QCryptographicHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QLockFile>
#include <QTemporaryFile>
#include <QFile>
#include <QFileInfo>
#include <QStandardPaths>
#include <QUuid>

#include <QVariantMap>
#include <algorithm>
#include <cmath>
#include <iterator>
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

bool validAppearance(const QString &colorScheme, const QString &fontFamily, qreal fontPointSize, qreal backgroundOpacity = -1,
                     const QString &lightColorScheme = {}, const QString &darkColorScheme = {},
                     const QString &cursorStyle = {}, int cursorBlinking = -1, int scrollbackLines = -2,
                     int applicationTitleChanges = -1, int titleReporting = -1,
                     int mouseReporting = -1, int mouseWheelReporting = -1, int mouseClickReporting = -1, int mouseAlternateScreenOnly = -1,
                     int alternateScroll = -1, int automaticAlternateScroll = -1, int restrictAlternateScrollToVertical = -1,
                     int disableAlternateScreenDragAutoscroll = -1, const TerminalPresetInteraction &interaction = {})
{
    const auto hasUnsafeCharacter = [](const QString &value) {
        return std::any_of(value.cbegin(), value.cend(), [](QChar character) {
            return character.category() == QChar::Other_Control || character.isNull() || character.isNonCharacter();
        });
    };
    if (fontFamily.size() > 256
        || fontFamily != fontFamily.trimmed() || hasUnsafeCharacter(colorScheme) || hasUnsafeCharacter(fontFamily)
        || !std::isfinite(fontPointSize) || (fontPointSize != 0 && (fontPointSize < 6 || fontPointSize > 48))
        || !std::isfinite(backgroundOpacity) || (backgroundOpacity != -1 && (backgroundOpacity < 0 || backgroundOpacity > 1))
        || (!cursorStyle.isEmpty() && cursorStyle != QLatin1String("block") && cursorStyle != QLatin1String("beam")
            && cursorStyle != QLatin1String("underline"))
        || cursorBlinking < -1 || cursorBlinking > 1 || scrollbackLines < -2 || scrollbackLines > 100000
        || applicationTitleChanges < -1 || applicationTitleChanges > 1 || titleReporting < -1 || titleReporting > 1
        || mouseReporting < -1 || mouseReporting > 1 || mouseWheelReporting < -1 || mouseWheelReporting > 1
        || mouseClickReporting < -1 || mouseClickReporting > 1 || mouseAlternateScreenOnly < -1 || mouseAlternateScreenOnly > 1
        || alternateScroll < -1 || alternateScroll > 1 || automaticAlternateScroll < -1 || automaticAlternateScroll > 1
        || restrictAlternateScrollToVertical < -1 || restrictAlternateScrollToVertical > 1
        || disableAlternateScreenDragAutoscroll < -1 || disableAlternateScreenDragAutoscroll > 1
        || interaction.showScrollbar < -1 || interaction.showScrollbar > 1
        || interaction.autoHideScrollbar < -1 || interaction.autoHideScrollbar > 1
        || interaction.visualBell < -1 || interaction.visualBell > 1
        || interaction.boldFont < -1 || interaction.boldFont > 1
        || interaction.boldBrightColors < -1 || interaction.boldBrightColors > 1
        || interaction.sixelScrollsRight < -1 || interaction.sixelScrollsRight > 1
        || interaction.confirmMultilinePaste < -1 || interaction.confirmMultilinePaste > 1
        || interaction.copyOnSelect < -1 || interaction.copyOnSelect > 1
        || interaction.requireCtrlForLinks < -1 || interaction.requireCtrlForLinks > 1
        || interaction.allowBracketedPaste < -1 || interaction.allowBracketedPaste > 1
        || interaction.allowTerminalClipboardWrites < -1 || interaction.allowTerminalClipboardWrites > 1
        || interaction.allowTerminalClipboardReads < -1 || interaction.allowTerminalClipboardReads > 1
        || interaction.allowTerminalPrimaryReads < -1 || interaction.allowTerminalPrimaryReads > 1
        || interaction.confirmControlCodePaste < -1 || interaction.confirmControlCodePaste > 1
        || interaction.confirmLargePaste < -1 || interaction.confirmLargePaste > 1
        || !validPaletteReference(colorScheme) || !validPaletteReference(lightColorScheme) || !validPaletteReference(darkColorScheme)) {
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
    if (general.readEntry("Format", QString{}) != QLatin1String("KwiLaunchPreset") || (version < 1 || version > 14)) {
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
        if (version >= 3) preset.backgroundOpacity = appearance.readEntry("BackgroundOpacity", -1.0);
        if (version >= 4) {
            preset.lightColorScheme = appearance.readEntry("LightColorScheme", QString{});
            preset.darkColorScheme = appearance.readEntry("DarkColorScheme", QString{});
        }
        if (version >= 5) {
            preset.cursorStyle = appearance.readEntry("CursorStyle", QString{});
            preset.cursorBlinking = appearance.readEntry("CursorBlinking", -1);
        }
        if (version >= 6) preset.scrollbackLines = appearance.readEntry("ScrollbackLines", -2);
        if (version >= 7) preset.applicationTitleChanges = appearance.readEntry("ApplicationTitleChanges", -1);
        if (version >= 8) preset.titleReporting = appearance.readEntry("TitleReporting", -1);
        if (version >= 9) {
            preset.mouseReporting = appearance.readEntry("MouseReporting", -1);
            preset.mouseWheelReporting = appearance.readEntry("MouseWheelReporting", -1);
            preset.mouseClickReporting = appearance.readEntry("MouseClickReporting", -1);
            preset.mouseAlternateScreenOnly = appearance.readEntry("MouseAlternateScreenOnly", -1);
        }
        if (version >= 10) {
            preset.alternateScroll = appearance.readEntry("AlternateScroll", -1);
            preset.automaticAlternateScroll = appearance.readEntry("AutomaticAlternateScroll", -1);
            preset.restrictAlternateScrollToVertical = appearance.readEntry("RestrictAlternateScrollToVertical", -1);
            preset.disableAlternateScreenDragAutoscroll = appearance.readEntry("DisableAlternateScreenDragAutoscroll", -1);
        }
        if (version >= 11) {
            preset.interaction.showScrollbar = appearance.readEntry("ShowScrollbar", -1);
            preset.interaction.autoHideScrollbar = appearance.readEntry("AutoHideScrollbar", -1);
            preset.interaction.visualBell = appearance.readEntry("VisualBell", -1);
            preset.interaction.boldFont = appearance.readEntry("BoldFont", -1);
            preset.interaction.boldBrightColors = appearance.readEntry("BoldBrightColors", -1);
            preset.interaction.sixelScrollsRight = appearance.readEntry("SixelScrollsRight", -1);
            preset.interaction.confirmMultilinePaste = appearance.readEntry("ConfirmMultilinePaste", -1);
            preset.interaction.copyOnSelect = appearance.readEntry("CopyOnSelect", -1);
            preset.interaction.requireCtrlForLinks = appearance.readEntry("RequireCtrlForLinks", -1);
        }
        if (version >= 12) {
            preset.interaction.allowBracketedPaste = appearance.readEntry("AllowBracketedPaste", -1);
            preset.interaction.allowTerminalClipboardWrites = appearance.readEntry("AllowTerminalClipboardWrites", -1);
        }
        if (version >= 13) {
            preset.interaction.confirmControlCodePaste = appearance.readEntry("ConfirmControlCodePaste", -1);
            preset.interaction.confirmLargePaste = appearance.readEntry("ConfirmLargePaste", -1);
        }
        if (version >= 14) {
            preset.interaction.allowTerminalClipboardReads = appearance.readEntry("AllowTerminalClipboardReads", -1);
            preset.interaction.allowTerminalPrimaryReads = appearance.readEntry("AllowTerminalPrimaryReads", -1);
        }
        if (!validAppearance(preset.colorScheme, preset.fontFamily, preset.fontPointSize, preset.backgroundOpacity,
                             preset.lightColorScheme, preset.darkColorScheme, preset.cursorStyle, preset.cursorBlinking,
                             preset.scrollbackLines, preset.applicationTitleChanges, preset.titleReporting, preset.mouseReporting,
                             preset.mouseWheelReporting, preset.mouseClickReporting, preset.mouseAlternateScreenOnly,
                             preset.alternateScroll, preset.automaticAlternateScroll, preset.restrictAlternateScrollToVertical,
                             preset.disableAlternateScreenDragAutoscroll, preset.interaction)) return {};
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

bool writePreset(const QString &path, const QString &name, const LaunchSettings &launch,
                 const QString &colorScheme, const QString &fontFamily, qreal fontPointSize, qreal backgroundOpacity,
                 const QString &lightColorScheme = {}, const QString &darkColorScheme = {},
                 const QString &cursorStyle = {}, int cursorBlinking = -1, int scrollbackLines = -2,
                 int applicationTitleChanges = -1, int titleReporting = -1,
                 int mouseReporting = -1, int mouseWheelReporting = -1, int mouseClickReporting = -1, int mouseAlternateScreenOnly = -1,
                 int alternateScroll = -1, int automaticAlternateScroll = -1, int restrictAlternateScrollToVertical = -1,
                 int disableAlternateScreenDragAutoscroll = -1, const TerminalPresetInteraction &interaction = {})
{
    if (QFileInfo(path).isSymLink() || (QFileInfo::exists(path) && !QFileInfo(path).isFile())
        || !validAppearance(colorScheme, fontFamily, fontPointSize, backgroundOpacity, lightColorScheme, darkColorScheme,
                            cursorStyle, cursorBlinking, scrollbackLines, applicationTitleChanges, titleReporting,
                            mouseReporting, mouseWheelReporting, mouseClickReporting, mouseAlternateScreenOnly,
                            alternateScroll, automaticAlternateScroll, restrictAlternateScrollToVertical,
                            disableAlternateScreenDragAutoscroll, interaction)) return false;
    QTemporaryFile scratch;
    if (!scratch.open() || !scratch.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner)) return false;
    const auto scratchPath = scratch.fileName();
    scratch.close();
    KConfig config{scratchPath, KConfig::SimpleConfig};
    KConfigGroup general{&config, QStringLiteral("General")};
    general.writeEntry("Format", QStringLiteral("KwiLaunchPreset"));
    general.writeEntry("Version", 14);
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
    appearance.writeEntry("CursorStyle", cursorStyle);
    appearance.writeEntry("CursorBlinking", cursorBlinking);
    appearance.writeEntry("ScrollbackLines", scrollbackLines);
    appearance.writeEntry("ApplicationTitleChanges", applicationTitleChanges);
    appearance.writeEntry("TitleReporting", titleReporting);
    appearance.writeEntry("MouseReporting", mouseReporting);
    appearance.writeEntry("MouseWheelReporting", mouseWheelReporting);
    appearance.writeEntry("MouseClickReporting", mouseClickReporting);
    appearance.writeEntry("MouseAlternateScreenOnly", mouseAlternateScreenOnly);
    appearance.writeEntry("AlternateScroll", alternateScroll);
    appearance.writeEntry("AutomaticAlternateScroll", automaticAlternateScroll);
    appearance.writeEntry("RestrictAlternateScrollToVertical", restrictAlternateScrollToVertical);
    appearance.writeEntry("DisableAlternateScreenDragAutoscroll", disableAlternateScreenDragAutoscroll);
    appearance.writeEntry("ShowScrollbar", interaction.showScrollbar);
    appearance.writeEntry("AutoHideScrollbar", interaction.autoHideScrollbar);
    appearance.writeEntry("VisualBell", interaction.visualBell);
    appearance.writeEntry("BoldFont", interaction.boldFont);
    appearance.writeEntry("BoldBrightColors", interaction.boldBrightColors);
    appearance.writeEntry("SixelScrollsRight", interaction.sixelScrollsRight);
    appearance.writeEntry("ConfirmMultilinePaste", interaction.confirmMultilinePaste);
    appearance.writeEntry("CopyOnSelect", interaction.copyOnSelect);
    appearance.writeEntry("RequireCtrlForLinks", interaction.requireCtrlForLinks);
    appearance.writeEntry("AllowBracketedPaste", interaction.allowBracketedPaste);
    appearance.writeEntry("AllowTerminalClipboardWrites", interaction.allowTerminalClipboardWrites);
    appearance.writeEntry("AllowTerminalClipboardReads", interaction.allowTerminalClipboardReads);
    appearance.writeEntry("AllowTerminalPrimaryReads", interaction.allowTerminalPrimaryReads);
    appearance.writeEntry("ConfirmControlCodePaste", interaction.confirmControlCodePaste);
    appearance.writeEntry("ConfirmLargePaste", interaction.confirmLargePaste);

    if (!syncConfig(config)) return false;
    QFile source(scratchPath);
    if (!source.open(QIODevice::ReadOnly)) return false;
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
struct Import {
    QString name;
    LaunchSettings launch;
    QString colorScheme;
    QString lightColorScheme;
    QString darkColorScheme;
    QString fontFamily;
    qreal fontPointSize{};
    qreal backgroundOpacity{-1};
    QString cursorStyle;
    int cursorBlinking{-1};
    int scrollbackLines{-2};
    int applicationTitleChanges{-1};
    int titleReporting{-1};
    int mouseReporting{-1};
    int mouseWheelReporting{-1};
    int mouseClickReporting{-1};
    int mouseAlternateScreenOnly{-1};
    int alternateScroll{-1};
    int automaticAlternateScroll{-1};
    int restrictAlternateScrollToVertical{-1};
    int disableAlternateScreenDragAutoscroll{-1};
    TerminalPresetInteraction interaction{};
    int environmentCount{};
};
std::optional<Import> decodeImport(const QByteArray &bytes)
{
    if (bytes.isEmpty()) return std::nullopt;
    const auto object = QJsonDocument::fromJson(bytes).object();
    if (object.value(QStringLiteral("format")).toString() == QLatin1String("kwiNG-launch-preset")) {
        const int version{object.value(QStringLiteral("version")).toInt()};
        if (version < 1 || version > 14) return std::nullopt;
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
                || (!sizeValue.isUndefined() && !sizeValue.isDouble())) return std::nullopt;
            result.colorScheme = schemeValue.toString();
            result.fontFamily = familyValue.toString();
            result.fontPointSize = sizeValue.toDouble();
            if (version >= 3) {
                const auto opacityValue = appearance.value(QStringLiteral("backgroundOpacity"));
                if (!opacityValue.isDouble()) return std::nullopt;
                result.backgroundOpacity = opacityValue.toDouble();
            }
            if (version >= 4) {
                const auto lightValue = appearance.value(QStringLiteral("lightColorScheme"));
                const auto darkValue = appearance.value(QStringLiteral("darkColorScheme"));
                if (!lightValue.isString() || !darkValue.isString()) return std::nullopt;
                result.lightColorScheme = lightValue.toString();
                result.darkColorScheme = darkValue.toString();
            }
            if (version >= 5) {
                const auto cursorStyleValue = appearance.value(QStringLiteral("cursorStyle"));
                const auto cursorBlinkingValue = appearance.value(QStringLiteral("cursorBlinking"));
                const double cursorBlinkingNumber = cursorBlinkingValue.toDouble();
                if (!cursorStyleValue.isString() || !cursorBlinkingValue.isDouble() || !std::isfinite(cursorBlinkingNumber)
                    || cursorBlinkingNumber < -1 || cursorBlinkingNumber > 1
                    || std::floor(cursorBlinkingNumber) != cursorBlinkingNumber) return std::nullopt;
                result.cursorStyle = cursorStyleValue.toString();
                result.cursorBlinking = cursorBlinkingValue.toInt();
            }
            if (version >= 6) {
                const auto scrollbackLinesValue = appearance.value(QStringLiteral("scrollbackLines"));
                const double lines = scrollbackLinesValue.toDouble();
                if (!scrollbackLinesValue.isDouble() || !std::isfinite(lines) || lines < -2 || lines > 100000
                    || std::floor(lines) != lines) return std::nullopt;
                result.scrollbackLines = scrollbackLinesValue.toInt();
            }
            if (version >= 7) {
                const auto titleChangesValue = appearance.value(QStringLiteral("applicationTitleChanges"));
                const double titleChanges = titleChangesValue.toDouble();
                if (!titleChangesValue.isDouble() || !std::isfinite(titleChanges) || titleChanges < -1 || titleChanges > 1
                    || std::floor(titleChanges) != titleChanges) return std::nullopt;
                result.applicationTitleChanges = titleChangesValue.toInt();
            }
            if (version >= 8) {
                const auto titleReportingValue = appearance.value(QStringLiteral("titleReporting"));
                const double titleReporting = titleReportingValue.toDouble();
                if (!titleReportingValue.isDouble() || !std::isfinite(titleReporting) || titleReporting < -1 || titleReporting > 1
                    || std::floor(titleReporting) != titleReporting) return std::nullopt;
                result.titleReporting = titleReportingValue.toInt();
            }
            if (version >= 9) {
                const auto readPolicy = [&appearance](const QString &key, int &target) {
                    const auto value = appearance.value(key);
                    const double number = value.toDouble();
                    if (!value.isDouble() || !std::isfinite(number) || number < -1 || number > 1
                        || std::floor(number) != number) return false;
                    target = value.toInt();
                    return true;
                };
                if (!readPolicy(QStringLiteral("mouseReporting"), result.mouseReporting)
                    || !readPolicy(QStringLiteral("mouseWheelReporting"), result.mouseWheelReporting)
                    || !readPolicy(QStringLiteral("mouseClickReporting"), result.mouseClickReporting)
                    || !readPolicy(QStringLiteral("mouseAlternateScreenOnly"), result.mouseAlternateScreenOnly)) return std::nullopt;
            }
            if (version >= 10) {
                const auto readPolicy = [&appearance](const QString &key, int &target) {
                    const auto value = appearance.value(key);
                    const double number = value.toDouble();
                    if (!value.isDouble() || !std::isfinite(number) || number < -1 || number > 1
                        || std::floor(number) != number) return false;
                    target = value.toInt();
                    return true;
                };
                if (!readPolicy(QStringLiteral("alternateScroll"), result.alternateScroll)
                    || !readPolicy(QStringLiteral("automaticAlternateScroll"), result.automaticAlternateScroll)
                    || !readPolicy(QStringLiteral("restrictAlternateScrollToVertical"), result.restrictAlternateScrollToVertical)
                    || !readPolicy(QStringLiteral("disableAlternateScreenDragAutoscroll"), result.disableAlternateScreenDragAutoscroll)) return std::nullopt;
            }
            if (version >= 11) {
                const auto readPolicy = [&appearance](const QString &key, int &target) {
                    const auto value = appearance.value(key);
                    const double number = value.toDouble();
                    if (!value.isDouble() || !std::isfinite(number) || number < -1 || number > 1
                        || std::floor(number) != number) return false;
                    target = value.toInt();
                    return true;
                };
                if (!readPolicy(QStringLiteral("showScrollbar"), result.interaction.showScrollbar)
                    || !readPolicy(QStringLiteral("autoHideScrollbar"), result.interaction.autoHideScrollbar)
                    || !readPolicy(QStringLiteral("visualBell"), result.interaction.visualBell)
                    || !readPolicy(QStringLiteral("boldFont"), result.interaction.boldFont)
                    || !readPolicy(QStringLiteral("boldBrightColors"), result.interaction.boldBrightColors)
                    || !readPolicy(QStringLiteral("sixelScrollsRight"), result.interaction.sixelScrollsRight)
                    || !readPolicy(QStringLiteral("confirmMultilinePaste"), result.interaction.confirmMultilinePaste)
                    || !readPolicy(QStringLiteral("copyOnSelect"), result.interaction.copyOnSelect)
                    || !readPolicy(QStringLiteral("requireCtrlForLinks"), result.interaction.requireCtrlForLinks)) return std::nullopt;
            }
            if (version >= 12) {
                const auto readPolicy = [&appearance](const QString &key, int &target) {
                    const auto value = appearance.value(key);
                    const double number = value.toDouble();
                    if (!value.isDouble() || !std::isfinite(number) || number < -1 || number > 1
                        || std::floor(number) != number) return false;
                    target = value.toInt();
                    return true;
                };
                if (!readPolicy(QStringLiteral("allowBracketedPaste"), result.interaction.allowBracketedPaste)
                    || !readPolicy(QStringLiteral("allowTerminalClipboardWrites"), result.interaction.allowTerminalClipboardWrites)) return std::nullopt;
            }
            if (version >= 13) {
                const auto readPolicy = [&appearance](const QString &key, int &target) {
                    const auto value = appearance.value(key);
                    const double number = value.toDouble();
                    if (!value.isDouble() || !std::isfinite(number) || number < -1 || number > 1
                        || std::floor(number) != number) return false;
                    target = value.toInt();
                    return true;
                };
                if (!readPolicy(QStringLiteral("confirmControlCodePaste"), result.interaction.confirmControlCodePaste)
                    || !readPolicy(QStringLiteral("confirmLargePaste"), result.interaction.confirmLargePaste)) return std::nullopt;
            }
            if (version >= 14) {
                const auto readPolicy = [&appearance](const QString &key, int &target) {
                    const auto value = appearance.value(key);
                    const double number = value.toDouble();
                    if (!value.isDouble() || !std::isfinite(number) || number < -1 || number > 1 || std::floor(number) != number) return false;
                    target = value.toInt();
                    return true;
                };
                if (!readPolicy(QStringLiteral("allowTerminalClipboardReads"), result.interaction.allowTerminalClipboardReads)
                    || !readPolicy(QStringLiteral("allowTerminalPrimaryReads"), result.interaction.allowTerminalPrimaryReads)) return std::nullopt;
            }
            if (!validAppearance(result.colorScheme, result.fontFamily, result.fontPointSize, result.backgroundOpacity,
                                 result.lightColorScheme, result.darkColorScheme, result.cursorStyle, result.cursorBlinking,
                                 result.scrollbackLines, result.applicationTitleChanges, result.titleReporting, result.mouseReporting,
                                 result.mouseWheelReporting, result.mouseClickReporting, result.mouseAlternateScreenOnly,
                                 result.alternateScroll, result.automaticAlternateScroll, result.restrictAlternateScrollToVertical,
                                 result.disableAlternateScreenDragAutoscroll, result.interaction)) return std::nullopt;
        }
        // Portable documents never accept environment data, even when an untrusted source includes it.
        result.environmentCount = launch.value(QStringLiteral("environment")).toArray().size();
        return validateLaunchSettings(result.launch) ? std::optional<Import>{result} : std::nullopt;
    }
    // Parse a private snapshot of legacy KConfig, never a second read of the source path.
    QTemporaryFile snapshot;
    if (!snapshot.open() || snapshot.write(bytes) != bytes.size() || !snapshot.flush()) return std::nullopt;
    const auto path = snapshot.fileName();
    snapshot.close();
    const auto preset = readPreset(path);
    if (!preset || !WorkflowStore::validName(preset->name)) return std::nullopt;
    Import result{preset->name, preset->launch, preset->colorScheme, preset->lightColorScheme, preset->darkColorScheme,
                  preset->fontFamily, preset->fontPointSize, preset->backgroundOpacity,
                  preset->cursorStyle, preset->cursorBlinking,
                  preset->scrollbackLines,
                  preset->applicationTitleChanges,
                  preset->titleReporting,
                  preset->mouseReporting,
                  preset->mouseWheelReporting,
                  preset->mouseClickReporting,
                  preset->mouseAlternateScreenOnly,
                  preset->alternateScroll,
                  preset->automaticAlternateScroll,
                  preset->restrictAlternateScrollToVertical,
                  preset->disableAlternateScreenDragAutoscroll,
                  preset->interaction,
                  static_cast<int>(preset->launch.environment.size())};
    result.launch.environment.clear();
    return result;
}
LaunchSettings selectedLaunch(const LaunchSettings &source, bool command, bool directory, bool container)
{
    LaunchSettings result;
    if (command) result.command = source.command;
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
QVariantMap summary(const QString &name, const LaunchSettings &launch, int ignoredEnvironment,
                    const QString &colorScheme = {}, const QString &fontFamily = {}, qreal fontPointSize = 0, qreal backgroundOpacity = -1,
                    const QString &lightColorScheme = {}, const QString &darkColorScheme = {},
                    const QString &cursorStyle = {}, int cursorBlinking = -1, int scrollbackLines = -2,
                    int applicationTitleChanges = -1, int titleReporting = -1,
                    int mouseReporting = -1, int mouseWheelReporting = -1, int mouseClickReporting = -1, int mouseAlternateScreenOnly = -1,
                    int alternateScroll = -1, int automaticAlternateScroll = -1, int restrictAlternateScrollToVertical = -1,
                    int disableAlternateScreenDragAutoscroll = -1, const TerminalPresetInteraction &interaction = {})
{
    // Arguments are separate rows in a plain-text preview; no shell quoting is inferred.
    return {{QStringLiteral("valid"), true}, {QStringLiteral("name"), name}, {QStringLiteral("command"), launch.command},
        {QStringLiteral("directoryMode"), static_cast<int>(launch.directoryMode)}, {QStringLiteral("directory"), launch.directory},
        {QStringLiteral("container"), launch.container}, {QStringLiteral("inheritContainer"), launch.inheritContainerContext},
        {QStringLiteral("colorScheme"), colorScheme}, {QStringLiteral("fontFamily"), fontFamily}, {QStringLiteral("fontPointSize"), fontPointSize},
        {QStringLiteral("backgroundOpacity"), backgroundOpacity}, {QStringLiteral("lightColorScheme"), lightColorScheme},
        {QStringLiteral("darkColorScheme"), darkColorScheme}, {QStringLiteral("cursorStyle"), cursorStyle},
        {QStringLiteral("cursorBlinking"), cursorBlinking}, {QStringLiteral("scrollbackLines"), scrollbackLines},
        {QStringLiteral("applicationTitleChanges"), applicationTitleChanges},
        {QStringLiteral("titleReporting"), titleReporting},
        {QStringLiteral("mouseReporting"), mouseReporting}, {QStringLiteral("mouseWheelReporting"), mouseWheelReporting},
        {QStringLiteral("mouseClickReporting"), mouseClickReporting}, {QStringLiteral("mouseAlternateScreenOnly"), mouseAlternateScreenOnly},
        {QStringLiteral("alternateScroll"), alternateScroll}, {QStringLiteral("automaticAlternateScroll"), automaticAlternateScroll},
        {QStringLiteral("restrictAlternateScrollToVertical"), restrictAlternateScrollToVertical},
        {QStringLiteral("disableAlternateScreenDragAutoscroll"), disableAlternateScreenDragAutoscroll},
        {QStringLiteral("showScrollbar"), interaction.showScrollbar}, {QStringLiteral("autoHideScrollbar"), interaction.autoHideScrollbar},
        {QStringLiteral("visualBell"), interaction.visualBell}, {QStringLiteral("boldFont"), interaction.boldFont},
        {QStringLiteral("boldBrightColors"), interaction.boldBrightColors}, {QStringLiteral("sixelScrollsRight"), interaction.sixelScrollsRight},
        {QStringLiteral("confirmMultilinePaste"), interaction.confirmMultilinePaste}, {QStringLiteral("copyOnSelect"), interaction.copyOnSelect},
        {QStringLiteral("requireCtrlForLinks"), interaction.requireCtrlForLinks},
        {QStringLiteral("allowBracketedPaste"), interaction.allowBracketedPaste},
        {QStringLiteral("allowTerminalClipboardWrites"), interaction.allowTerminalClipboardWrites},
        {QStringLiteral("allowTerminalClipboardReads"), interaction.allowTerminalClipboardReads},
        {QStringLiteral("allowTerminalPrimaryReads"), interaction.allowTerminalPrimaryReads},
        {QStringLiteral("confirmControlCodePaste"), interaction.confirmControlCodePaste},
        {QStringLiteral("confirmLargePaste"), interaction.confirmLargePaste},
        {QStringLiteral("hasAppearance"), !colorScheme.isEmpty() || !fontFamily.isEmpty() || fontPointSize > 0 || backgroundOpacity >= 0
             || !lightColorScheme.isEmpty() || !darkColorScheme.isEmpty() || !cursorStyle.isEmpty() || cursorBlinking >= 0
             || scrollbackLines != -2 || applicationTitleChanges != -1 || titleReporting != -1 || mouseReporting != -1
             || mouseWheelReporting != -1 || mouseClickReporting != -1 || mouseAlternateScreenOnly != -1
             || alternateScroll != -1 || automaticAlternateScroll != -1 || restrictAlternateScrollToVertical != -1
             || disableAlternateScreenDragAutoscroll != -1 || interaction.showScrollbar != -1 || interaction.autoHideScrollbar != -1
             || interaction.visualBell != -1 || interaction.boldFont != -1 || interaction.boldBrightColors != -1
             || interaction.sixelScrollsRight != -1 || interaction.confirmMultilinePaste != -1
             || interaction.copyOnSelect != -1 || interaction.requireCtrlForLinks != -1
             || interaction.allowBracketedPaste != -1 || interaction.allowTerminalClipboardWrites != -1
             || interaction.allowTerminalClipboardReads != -1
             || interaction.allowTerminalPrimaryReads != -1
             || interaction.confirmControlCodePaste != -1 || interaction.confirmLargePaste != -1},
        {QStringLiteral("omittedEnvironment"), ignoredEnvironment}};
}

struct AppearanceSettings {
    QString colorScheme;
    QString fontFamily;
    qreal fontPointSize{};
    qreal backgroundOpacity{-1};
    QString lightColorScheme;
    QString darkColorScheme;
    QString cursorStyle;
    int cursorBlinking{-1};
    int scrollbackLines{-2};
    int applicationTitleChanges{-1};
    int titleReporting{-1};
    int mouseReporting{-1};
    int mouseWheelReporting{-1};
    int mouseClickReporting{-1};
    int mouseAlternateScreenOnly{-1};
    int alternateScroll{-1};
    int automaticAlternateScroll{-1};
    int restrictAlternateScrollToVertical{-1};
    int disableAlternateScreenDragAutoscroll{-1};
    TerminalPresetInteraction interaction{};
};
AppearanceSettings selectedAppearance(const TerminalPreset &source, bool include)
{
    return include ? AppearanceSettings{source.colorScheme, source.fontFamily, source.fontPointSize, source.backgroundOpacity,
                                        source.lightColorScheme, source.darkColorScheme, source.cursorStyle, source.cursorBlinking,
                                        source.scrollbackLines, source.applicationTitleChanges, source.titleReporting, source.mouseReporting,
                                        source.mouseWheelReporting, source.mouseClickReporting, source.mouseAlternateScreenOnly,
                                        source.alternateScroll, source.automaticAlternateScroll, source.restrictAlternateScrollToVertical,
                                        source.disableAlternateScreenDragAutoscroll, source.interaction} : AppearanceSettings{};
}
QByteArray portable(const QString &name, const LaunchSettings &launch, const QString &colorScheme,
                    const QString &fontFamily, qreal fontPointSize, qreal backgroundOpacity,
                    const QString &lightColorScheme = {}, const QString &darkColorScheme = {},
                    const QString &cursorStyle = {}, int cursorBlinking = -1, int scrollbackLines = -2,
                    int applicationTitleChanges = -1, int titleReporting = -1,
                    int mouseReporting = -1, int mouseWheelReporting = -1, int mouseClickReporting = -1, int mouseAlternateScreenOnly = -1,
                    int alternateScroll = -1, int automaticAlternateScroll = -1, int restrictAlternateScrollToVertical = -1,
                    int disableAlternateScreenDragAutoscroll = -1, const TerminalPresetInteraction &interaction = {})
{
    const QJsonObject launchObject{{QStringLiteral("command"), QJsonArray::fromStringList(launch.command)},
            {QStringLiteral("directoryMode"), static_cast<int>(launch.directoryMode)}, {QStringLiteral("directory"), launch.directory},
            {QStringLiteral("container"), launch.container}, {QStringLiteral("inheritContainerContext"), launch.inheritContainerContext}};
    const QJsonObject appearanceObject{{QStringLiteral("colorScheme"), colorScheme}, {QStringLiteral("fontFamily"), fontFamily},
                                       {QStringLiteral("fontPointSize"), fontPointSize}, {QStringLiteral("backgroundOpacity"), backgroundOpacity},
                                       {QStringLiteral("lightColorScheme"), lightColorScheme}, {QStringLiteral("darkColorScheme"), darkColorScheme},
                                       {QStringLiteral("cursorStyle"), cursorStyle}, {QStringLiteral("cursorBlinking"), cursorBlinking}};
    auto appearanceObjectWithScrollback = appearanceObject;
    appearanceObjectWithScrollback.insert(QStringLiteral("scrollbackLines"), scrollbackLines);
    appearanceObjectWithScrollback.insert(QStringLiteral("applicationTitleChanges"), applicationTitleChanges);
    appearanceObjectWithScrollback.insert(QStringLiteral("titleReporting"), titleReporting);
    appearanceObjectWithScrollback.insert(QStringLiteral("mouseReporting"), mouseReporting);
    appearanceObjectWithScrollback.insert(QStringLiteral("mouseWheelReporting"), mouseWheelReporting);
    appearanceObjectWithScrollback.insert(QStringLiteral("mouseClickReporting"), mouseClickReporting);
    appearanceObjectWithScrollback.insert(QStringLiteral("mouseAlternateScreenOnly"), mouseAlternateScreenOnly);
    appearanceObjectWithScrollback.insert(QStringLiteral("alternateScroll"), alternateScroll);
    appearanceObjectWithScrollback.insert(QStringLiteral("automaticAlternateScroll"), automaticAlternateScroll);
    appearanceObjectWithScrollback.insert(QStringLiteral("restrictAlternateScrollToVertical"), restrictAlternateScrollToVertical);
    appearanceObjectWithScrollback.insert(QStringLiteral("disableAlternateScreenDragAutoscroll"), disableAlternateScreenDragAutoscroll);
    appearanceObjectWithScrollback.insert(QStringLiteral("showScrollbar"), interaction.showScrollbar);
    appearanceObjectWithScrollback.insert(QStringLiteral("autoHideScrollbar"), interaction.autoHideScrollbar);
    appearanceObjectWithScrollback.insert(QStringLiteral("visualBell"), interaction.visualBell);
    appearanceObjectWithScrollback.insert(QStringLiteral("boldFont"), interaction.boldFont);
    appearanceObjectWithScrollback.insert(QStringLiteral("boldBrightColors"), interaction.boldBrightColors);
    appearanceObjectWithScrollback.insert(QStringLiteral("sixelScrollsRight"), interaction.sixelScrollsRight);
    appearanceObjectWithScrollback.insert(QStringLiteral("confirmMultilinePaste"), interaction.confirmMultilinePaste);
    appearanceObjectWithScrollback.insert(QStringLiteral("copyOnSelect"), interaction.copyOnSelect);
    appearanceObjectWithScrollback.insert(QStringLiteral("requireCtrlForLinks"), interaction.requireCtrlForLinks);
    appearanceObjectWithScrollback.insert(QStringLiteral("allowBracketedPaste"), interaction.allowBracketedPaste);
    appearanceObjectWithScrollback.insert(QStringLiteral("allowTerminalClipboardWrites"), interaction.allowTerminalClipboardWrites);
    appearanceObjectWithScrollback.insert(QStringLiteral("allowTerminalClipboardReads"), interaction.allowTerminalClipboardReads);
    appearanceObjectWithScrollback.insert(QStringLiteral("allowTerminalPrimaryReads"), interaction.allowTerminalPrimaryReads);
    appearanceObjectWithScrollback.insert(QStringLiteral("confirmControlCodePaste"), interaction.confirmControlCodePaste);
    appearanceObjectWithScrollback.insert(QStringLiteral("confirmLargePaste"), interaction.confirmLargePaste);
    return QJsonDocument(QJsonObject{{QStringLiteral("format"), QStringLiteral("kwiNG-launch-preset")}, {QStringLiteral("version"), 14},
                                     {QStringLiteral("name"), name}, {QStringLiteral("launch"), launchObject},
                                     {QStringLiteral("appearance"), appearanceObjectWithScrollback}})
        .toJson(QJsonDocument::Indented);
}
}

TerminalPresets::TerminalPresets(TerminalSettings *settings, QObject *parent)
    : QObject{parent}
    , m_settings{settings}
{
    Q_ASSERT(settings);

    connect(settings, &TerminalSettings::defaultPresetChanged, this, &TerminalPresets::defaultPresetNameChanged);

    m_presets.append({m_settings->defaultDefaultPresetValue(), builtinPresetName(), {}, {}, {}, {}, {}, {}, 0, -1, {}, -1, -2, false});
}

QString TerminalPresets::builtinPresetName()
{
    return QStringLiteral("System Shell");
}

bool TerminalPresets::isLoaded() const noexcept
{
    return m_loaded;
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
    ensureLoaded();

    QStringList result{};
    result.reserve(m_presets.size());

    std::ranges::transform(m_presets, std::back_inserter(result), &TerminalPreset::name);

    return result;
}

QVariantList TerminalPresets::entries() const
{
    ensureLoaded();

    QVariantList result{};
    result.reserve(m_presets.size());

    for (const auto &entry : m_presets) {
        result.append(QVariantMap{{QStringLiteral("id"), entry.id},
                                  {QStringLiteral("name"), entry.name},
                                  {QStringLiteral("label"),
                                   entry.id == m_settings->defaultDefaultPresetValue() ? i18nc("@item:inlistbox terminal preset", "System Shell") : entry.name},
                                  {QStringLiteral("path"), entry.path},
                                  {QStringLiteral("editable"), entry.editable}});
    }

    return result;
}

std::optional<TerminalPreset> TerminalPresets::preset(const QString &name) const
{
    if (name != builtinPresetName()) {
        ensureLoaded();
    }

    const auto found = std::find_if(m_presets.cbegin(), m_presets.cend(), [&name](const auto &preset) {
        return preset.name == name;
    });

    return found != m_presets.cend() ? std::optional<TerminalPreset>(*found) : std::nullopt;
}

std::optional<TerminalPreset> TerminalPresets::presetById(const QString &id) const
{
    if (!id.isEmpty() && id != m_settings->defaultDefaultPresetValue()) {
        ensureLoaded();
    }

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
    loadPresets(true);
}

void TerminalPresets::ensureWatching()
{
    if (m_watcher) {
        return;
    }

    m_watcher = new KDirWatch(this);
    const QStringList directories{QStandardPaths::standardLocations(QStandardPaths::GenericDataLocation)};

    for (const QString &directory : directories) {
        m_watcher->addDir(directory + QStringLiteral("/kwi/presets"), KDirWatch::WatchFiles);
    }

    connect(m_watcher, &KDirWatch::dirty, this, &TerminalPresets::refresh);
    connect(m_watcher, &KDirWatch::created, this, &TerminalPresets::refresh);
    connect(m_watcher, &KDirWatch::deleted, this, &TerminalPresets::refresh);
}

void TerminalPresets::ensureLoaded() const
{
    if (!m_loaded) {
        const_cast<TerminalPresets *>(this)->loadPresets(false);
    }
}

void TerminalPresets::loadPresets(bool notify)
{
    ensureWatching();

    const auto previousDefault = m_loaded ? defaultPresetName() : builtinPresetName();
    QList<TerminalPreset> presets{{m_settings->defaultDefaultPresetValue(), builtinPresetName(), {}, {}, {}, {}, {}, {}, 0, -1, {}, -1, -2, false}};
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

    m_presets = std::move(presets);
    m_loaded = true;

    if (notify) {
        Q_EMIT changed();
    }

    if (defaultPresetName() != previousDefault) {
        Q_EMIT defaultPresetNameChanged();
    }
}

bool TerminalPresets::savePreset(const QString &name, const LaunchSettings &launch, bool replaceExisting,
                                 const QString &colorScheme, const QString &fontFamily, qreal fontPointSize, qreal backgroundOpacity,
                                 const QString &lightColorScheme, const QString &darkColorScheme,
                                 const QString &cursorStyle, int cursorBlinking, int scrollbackLines, int applicationTitleChanges,
                                 int titleReporting, int mouseReporting, int mouseWheelReporting, int mouseClickReporting,
                                 int mouseAlternateScreenOnly, int alternateScroll, int automaticAlternateScroll,
                                 int restrictAlternateScrollToVertical, int disableAlternateScreenDragAutoscroll,
                                 TerminalPresetInteraction interaction)
{
    if (!validName(name) || name == builtinPresetName()) {
        // i18n: System Shell is the reserved storage identifier and must remain untranslated.
        return setError(i18n("Choose a preset name of 1–80 characters other than System Shell."));
    }

    QString error{};

    if (!validateLaunchSettings(launch, &error)
        || !validAppearance(colorScheme, fontFamily, fontPointSize, backgroundOpacity, lightColorScheme, darkColorScheme,
                            cursorStyle, cursorBlinking, scrollbackLines, applicationTitleChanges, titleReporting,
                            mouseReporting, mouseWheelReporting, mouseClickReporting, mouseAlternateScreenOnly,
                            alternateScroll, automaticAlternateScroll, restrictAlternateScrollToVertical,
                            disableAlternateScreenDragAutoscroll, interaction)) {
        if (error.isEmpty()) error = i18n("Choose valid terminal profile settings.");
        return setError(error);
    }

    if (!QDir{}.mkpath(userDirectory())) {
        return setError(i18n("The terminal preset directory could not be created."));
    }

    QLockFile lock(QDir(userDirectory()).filePath(QStringLiteral(".presets.lock")));
    if (!lock.tryLock(0)) return setError(i18n("Another preset change is in progress. Try again."));
    refresh();
    const auto current = preset(name);
    if (current && !replaceExisting) return setError(i18n("A preset with this name already exists."));
    if (current && !current->editable) return setError(i18n("Make a copy to customize an installed terminal preset."));

    const QString path{current ? current->path
                               : userDirectory() + QLatin1Char('/') + QUuid::createUuid().toString(QUuid::WithoutBraces) + QStringLiteral(".preset")};

    if (!writePreset(path, name, launch, colorScheme, fontFamily, fontPointSize, backgroundOpacity, lightColorScheme, darkColorScheme,
                     cursorStyle, cursorBlinking, scrollbackLines, applicationTitleChanges, titleReporting,
                     mouseReporting, mouseWheelReporting, mouseClickReporting, mouseAlternateScreenOnly,
                     alternateScroll, automaticAlternateScroll, restrictAlternateScrollToVertical,
                     disableAlternateScreenDragAutoscroll, interaction)) {
        return setError(i18n("The terminal preset could not be saved."));
    }

    refresh();
    setError({});

    return true;
}

bool TerminalPresets::updatePreset(const QString &name, const QString &newName, const LaunchSettings &launch,
                                   const QString &colorScheme, const QString &fontFamily, qreal fontPointSize, qreal backgroundOpacity,
                                   const QString &lightColorScheme, const QString &darkColorScheme,
                                   const QString &cursorStyle, int cursorBlinking, int scrollbackLines, int applicationTitleChanges,
                                   int titleReporting, int mouseReporting, int mouseWheelReporting, int mouseClickReporting,
                                   int mouseAlternateScreenOnly, int alternateScroll, int automaticAlternateScroll,
                                   int restrictAlternateScrollToVertical, int disableAlternateScreenDragAutoscroll,
                                   TerminalPresetInteraction interaction)
{
    QLockFile lock(QDir(userDirectory()).filePath(QStringLiteral(".presets.lock")));
    if (!lock.tryLock(0)) return setError(i18n("Another preset change is in progress. Try again."));
    refresh();
    const auto current = preset(name);

    if (!current || !current->editable || !validName(newName) || (name != newName && preset(newName))) {
        return setError(i18n("Choose a unique name for a user-owned terminal preset."));
    }

    QString error{};

    if (!validateLaunchSettings(launch, &error)
        || !validAppearance(colorScheme, fontFamily, fontPointSize, backgroundOpacity, lightColorScheme, darkColorScheme,
                            cursorStyle, cursorBlinking, scrollbackLines, applicationTitleChanges, titleReporting,
                            mouseReporting, mouseWheelReporting, mouseClickReporting, mouseAlternateScreenOnly,
                            alternateScroll, automaticAlternateScroll, restrictAlternateScrollToVertical,
                            disableAlternateScreenDragAutoscroll, interaction)) {
        if (error.isEmpty()) error = i18n("Choose valid terminal profile settings.");
        return setError(error);
    }

    if (!writePreset(current->path, newName, launch, colorScheme, fontFamily, fontPointSize, backgroundOpacity, lightColorScheme, darkColorScheme,
                     cursorStyle, cursorBlinking, scrollbackLines, applicationTitleChanges, titleReporting,
                     mouseReporting, mouseWheelReporting, mouseClickReporting, mouseAlternateScreenOnly,
                     alternateScroll, automaticAlternateScroll, restrictAlternateScrollToVertical,
                     disableAlternateScreenDragAutoscroll, interaction)) {
        return setError(i18n("The terminal preset could not be saved."));
    }

    refresh();
    setError({});

    return true;
}

bool TerminalPresets::removePreset(const QString &name)
{
    QLockFile lock(QDir(userDirectory()).filePath(QStringLiteral(".presets.lock")));
    if (!lock.tryLock(0)) return setError(i18n("Another preset change is in progress. Try again."));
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
    const auto incoming = decodeImport(bytes);
    if (!incoming) return {{QStringLiteral("valid"), false}};
    auto review = summary(incoming->name, incoming->launch, incoming->environmentCount,
                          incoming->colorScheme, incoming->fontFamily, incoming->fontPointSize, incoming->backgroundOpacity,
                          incoming->lightColorScheme, incoming->darkColorScheme, incoming->cursorStyle, incoming->cursorBlinking,
                          incoming->scrollbackLines, incoming->applicationTitleChanges, incoming->titleReporting,
                          incoming->mouseReporting, incoming->mouseWheelReporting, incoming->mouseClickReporting,
                          incoming->mouseAlternateScreenOnly, incoming->alternateScroll, incoming->automaticAlternateScroll,
                          incoming->restrictAlternateScrollToVertical, incoming->disableAlternateScreenDragAutoscroll,
                          incoming->interaction);
    review.insert(QStringLiteral("revision"), hash(bytes));
    review.insert(QStringLiteral("conflict"), preset(incoming->name).has_value());
    return review;
}
bool TerminalPresets::importReviewedPreset(const QUrl &url, const QString &revision, const QString &name,
                                           bool command, bool directory, bool container, bool appearance)
{
    const auto bytes = readImport(url);
    const auto imported = decodeImport(bytes);
    if (!imported || revision.isEmpty() || hash(bytes) != revision) return setError(i18n("The preset changed or cannot be read. Review the file again."));
    if (!validName(name) || !WorkflowStore::validName(name) || name == builtinPresetName()) return setError(i18n("Choose a valid new preset name."));
    refresh();
    if (preset(name)) return setError(i18n("A preset with this name exists. Choose another name; imports never replace a preset."));
    const AppearanceSettings visual{appearance ? imported->colorScheme : QString{}, appearance ? imported->fontFamily : QString{},
                                    appearance ? imported->fontPointSize : 0, appearance ? imported->backgroundOpacity : -1,
                                    appearance ? imported->lightColorScheme : QString{}, appearance ? imported->darkColorScheme : QString{},
                                    appearance ? imported->cursorStyle : QString{}, appearance ? imported->cursorBlinking : -1,
                                    appearance ? imported->scrollbackLines : -2, appearance ? imported->applicationTitleChanges : -1,
                                    appearance ? imported->titleReporting : -1, appearance ? imported->mouseReporting : -1,
                                    appearance ? imported->mouseWheelReporting : -1, appearance ? imported->mouseClickReporting : -1,
                                    appearance ? imported->mouseAlternateScreenOnly : -1, appearance ? imported->alternateScroll : -1,
                                    appearance ? imported->automaticAlternateScroll : -1,
                                    appearance ? imported->restrictAlternateScrollToVertical : -1,
                                    appearance ? imported->disableAlternateScreenDragAutoscroll : -1,
                                    appearance ? imported->interaction : TerminalPresetInteraction{}};
    return savePreset(name, selectedLaunch(imported->launch, command, directory, container), false,
                      visual.colorScheme, visual.fontFamily, visual.fontPointSize, visual.backgroundOpacity,
                      visual.lightColorScheme, visual.darkColorScheme, visual.cursorStyle, visual.cursorBlinking, visual.scrollbackLines,
                      visual.applicationTitleChanges, visual.titleReporting, visual.mouseReporting, visual.mouseWheelReporting,
                      visual.mouseClickReporting, visual.mouseAlternateScreenOnly, visual.alternateScroll,
                      visual.automaticAlternateScroll, visual.restrictAlternateScrollToVertical,
                      visual.disableAlternateScreenDragAutoscroll, visual.interaction);
}
QVariantMap TerminalPresets::reviewPresetExport(const QString &name, bool command, bool directory, bool container, bool appearance) const
{
    const auto entry = preset(name);
    if (!entry || name == builtinPresetName()) return {{QStringLiteral("valid"), false}};
    const auto launch = selectedLaunch(entry->launch, command, directory, container);
    const auto visual = selectedAppearance(*entry, appearance);
    auto review = summary(name, launch, static_cast<int>(entry->launch.environment.size()), visual.colorScheme, visual.fontFamily,
                          visual.fontPointSize, visual.backgroundOpacity, visual.lightColorScheme, visual.darkColorScheme,
                          visual.cursorStyle, visual.cursorBlinking, visual.scrollbackLines, visual.applicationTitleChanges,
                          visual.titleReporting, visual.mouseReporting, visual.mouseWheelReporting, visual.mouseClickReporting,
                          visual.mouseAlternateScreenOnly, visual.alternateScroll, visual.automaticAlternateScroll,
                          visual.restrictAlternateScrollToVertical, visual.disableAlternateScreenDragAutoscroll,
                          visual.interaction);
    review.insert(QStringLiteral("revision"), hash(portable(name, launch, visual.colorScheme, visual.fontFamily, visual.fontPointSize,
                                                            visual.backgroundOpacity, visual.lightColorScheme, visual.darkColorScheme,
                                                            visual.cursorStyle, visual.cursorBlinking, visual.scrollbackLines,
                                                            visual.applicationTitleChanges, visual.titleReporting, visual.mouseReporting,
                                                            visual.mouseWheelReporting, visual.mouseClickReporting,
                                                            visual.mouseAlternateScreenOnly, visual.alternateScroll,
                                                            visual.automaticAlternateScroll, visual.restrictAlternateScrollToVertical,
                                                            visual.disableAlternateScreenDragAutoscroll, visual.interaction)));
    return review;
}
QByteArray TerminalPresets::portablePreset(const QString &name, bool command, bool directory, bool container, bool appearance) const
{
    const auto entry=preset(name);
    if (!entry || name == builtinPresetName()) return {};
    const auto visual = selectedAppearance(*entry, appearance);
    return portable(name, selectedLaunch(entry->launch, command, directory, container), visual.colorScheme, visual.fontFamily,
                    visual.fontPointSize, visual.backgroundOpacity, visual.lightColorScheme, visual.darkColorScheme,
                    visual.cursorStyle, visual.cursorBlinking, visual.scrollbackLines, visual.applicationTitleChanges,
                    visual.titleReporting, visual.mouseReporting, visual.mouseWheelReporting, visual.mouseClickReporting,
                    visual.mouseAlternateScreenOnly, visual.alternateScroll, visual.automaticAlternateScroll,
                    visual.restrictAlternateScrollToVertical, visual.disableAlternateScreenDragAutoscroll,
                    visual.interaction);
}
QVariantMap TerminalPresets::reviewPortablePreset(const QByteArray &bytes) const
{
    // Team imports are JSON only. Never invoke the legacy on-disk snapshot parser.
    if(bytes.isEmpty()||bytes.size()>MaxImportBytes
        ||QJsonDocument::fromJson(bytes).object().value(QStringLiteral("format")).toString()!=QLatin1String("kwiNG-launch-preset"))
        return {{QStringLiteral("valid"),false}};
    const auto incoming=decodeImport(bytes);
    if(!incoming)return {{QStringLiteral("valid"),false}};
    auto review=summary(incoming->name,incoming->launch,incoming->environmentCount,
                        incoming->colorScheme,incoming->fontFamily,incoming->fontPointSize,incoming->backgroundOpacity,
                        incoming->lightColorScheme,incoming->darkColorScheme,incoming->cursorStyle,incoming->cursorBlinking,
                        incoming->scrollbackLines,incoming->applicationTitleChanges,incoming->titleReporting,
                        incoming->mouseReporting,incoming->mouseWheelReporting,incoming->mouseClickReporting,
                        incoming->mouseAlternateScreenOnly,incoming->alternateScroll,incoming->automaticAlternateScroll,
                        incoming->restrictAlternateScrollToVertical,incoming->disableAlternateScreenDragAutoscroll,
                        incoming->interaction);
    review.insert(QStringLiteral("revision"),hash(bytes));
    review.insert(QStringLiteral("conflict"),preset(incoming->name).has_value());
    return review;
}
bool TerminalPresets::importPortablePreset(const QByteArray &bytes, const QString &revision, const QString &name,
                                           bool command, bool directory, bool container, bool appearance)
{
    const auto review=reviewPortablePreset(bytes);
    if(!review.value(QStringLiteral("valid")).toBool()||revision.isEmpty()||hash(bytes)!=revision
        ||!validName(name)||!WorkflowStore::validName(name)||name==builtinPresetName()) return false;
    const auto imported=decodeImport(bytes);
    refresh();
    if (!imported || preset(name)) return false;
    const AppearanceSettings visual{appearance ? imported->colorScheme : QString{}, appearance ? imported->fontFamily : QString{},
                                    appearance ? imported->fontPointSize : 0, appearance ? imported->backgroundOpacity : -1,
                                    appearance ? imported->lightColorScheme : QString{}, appearance ? imported->darkColorScheme : QString{},
                                    appearance ? imported->cursorStyle : QString{}, appearance ? imported->cursorBlinking : -1,
                                    appearance ? imported->scrollbackLines : -2, appearance ? imported->applicationTitleChanges : -1,
                        appearance ? imported->titleReporting : -1, appearance ? imported->mouseReporting : -1,
                        appearance ? imported->mouseWheelReporting : -1, appearance ? imported->mouseClickReporting : -1,
                                    appearance ? imported->mouseAlternateScreenOnly : -1, appearance ? imported->alternateScroll : -1,
                                    appearance ? imported->automaticAlternateScroll : -1,
                                    appearance ? imported->restrictAlternateScrollToVertical : -1,
                                    appearance ? imported->disableAlternateScreenDragAutoscroll : -1,
                                    appearance ? imported->interaction : TerminalPresetInteraction{}};
    return savePreset(name, selectedLaunch(imported->launch, command, directory, container), false,
                      visual.colorScheme, visual.fontFamily, visual.fontPointSize, visual.backgroundOpacity,
                      visual.lightColorScheme, visual.darkColorScheme, visual.cursorStyle, visual.cursorBlinking, visual.scrollbackLines,
                      visual.applicationTitleChanges, visual.titleReporting, visual.mouseReporting, visual.mouseWheelReporting,
                      visual.mouseClickReporting, visual.mouseAlternateScreenOnly, visual.alternateScroll,
                      visual.automaticAlternateScroll, visual.restrictAlternateScrollToVertical,
                      visual.disableAlternateScreenDragAutoscroll, visual.interaction);
}

bool TerminalPresets::applySyncedPreset(const QString &name,const QByteArray &expected,const QByteArray &incoming)
{
    if(name==builtinPresetName()||!validName(name)||expected.isEmpty()||incoming.isEmpty())return false;
    const auto decoded=decodeImport(incoming);
    if(!decoded||decoded->name!=name||decoded->environmentCount!=0)return false;
    QLockFile lock(QDir(userDirectory()).filePath(QStringLiteral(".presets.lock")));
    if(!lock.tryLock(0))return false;
    refresh();
    const auto current=preset(name);
    if(!current||!current->editable||portablePreset(name,true,true,true,true)!=expected)return false;
    auto launch=decoded->launch;
    // The existing local environment is intentionally never transferred or erased.
    launch.environment=current->launch.environment;
    if(!validateLaunchSettings(launch)||!validAppearance(decoded->colorScheme,decoded->fontFamily,decoded->fontPointSize,decoded->backgroundOpacity,
                                                          decoded->lightColorScheme,decoded->darkColorScheme,decoded->cursorStyle,decoded->cursorBlinking,
                                                          decoded->scrollbackLines,decoded->applicationTitleChanges,decoded->titleReporting,
                                                          decoded->mouseReporting,decoded->mouseWheelReporting,decoded->mouseClickReporting,
                                                          decoded->mouseAlternateScreenOnly,decoded->alternateScroll,
                                                          decoded->automaticAlternateScroll,decoded->restrictAlternateScrollToVertical,
                                                          decoded->disableAlternateScreenDragAutoscroll,decoded->interaction)
        ||!writePreset(current->path,name,launch,decoded->colorScheme,decoded->fontFamily,decoded->fontPointSize,decoded->backgroundOpacity,
                       decoded->lightColorScheme,decoded->darkColorScheme,decoded->cursorStyle,decoded->cursorBlinking,
                       decoded->scrollbackLines,decoded->applicationTitleChanges,decoded->titleReporting,
                       decoded->mouseReporting,decoded->mouseWheelReporting,decoded->mouseClickReporting,
                       decoded->mouseAlternateScreenOnly,decoded->alternateScroll,decoded->automaticAlternateScroll,
                       decoded->restrictAlternateScrollToVertical,decoded->disableAlternateScreenDragAutoscroll,
                       decoded->interaction))return false;
    refresh();
    return true;
}

bool TerminalPresets::exportPreset(const QString &name, const QUrl &url, const QString &revision,
                                   bool command, bool directory, bool container, bool appearance)
{
    refresh();
    const auto entry = preset(name);
    if (!entry || name == builtinPresetName()) return setError(i18n("Choose an existing custom preset."));
    const auto visual = selectedAppearance(*entry, appearance);
    const auto bytes = portable(name, selectedLaunch(entry->launch, command, directory, container),
                                visual.colorScheme, visual.fontFamily, visual.fontPointSize, visual.backgroundOpacity,
                                visual.lightColorScheme, visual.darkColorScheme, visual.cursorStyle, visual.cursorBlinking,
                                visual.scrollbackLines, visual.applicationTitleChanges, visual.titleReporting, visual.mouseReporting,
                                visual.mouseWheelReporting, visual.mouseClickReporting, visual.mouseAlternateScreenOnly,
                                visual.alternateScroll, visual.automaticAlternateScroll, visual.restrictAlternateScrollToVertical,
                                visual.disableAlternateScreenDragAutoscroll, visual.interaction);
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
