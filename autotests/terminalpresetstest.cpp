// SPDX-FileCopyrightText: 2026 Eike Hein <hein@kde.org>
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

#include "settings/TerminalPresets.h"
#include "settings/ConfigSync_p.h"
#include "settings/TerminalSettings.h"

#include <KConfig>
#include <KConfigGroup>
#include <KSharedConfig>
#include <QByteArray>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QIODevice>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QObject>
#include <QStandardPaths>
#include <QString>
#include <QStringList>
#include <QStringLiteral>
#include <QTemporaryDir>
#include <QTest>
#include <QUrl>
#include <algorithm>

using namespace Kwi;

class TerminalPresetsTest : public QObject
{
    Q_OBJECT

public:
    using QObject::QObject;

private Q_SLOTS:
    void init();
    void presetPersistenceAndOwnership();
    void presetMenuOrdering();
    void rejectsOversizedPresetFiles();
    void reviewedPortablePresets();
    void reviewedWindowsTerminalProfiles();
    void reviewedWindowsTerminalNewTabMenu();
};

void TerminalPresetsTest::init()
{
    const auto config = KSharedConfig::openConfig(QStringLiteral("kwingterminalrc"), KConfig::NoGlobals);
    const auto groups = config->groupList();

    for (const QString &group : groups) {
        config->deleteGroup(group);
    }

    QVERIFY(Kwi::syncConfig(*config));
    QDir(QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + QStringLiteral("/kwi/presets")).removeRecursively();
    QDir(qEnvironmentVariable("XDG_DATA_DIRS") + QStringLiteral("/kwi/presets")).removeRecursively();
}

// Preset files preserve literal launch recipes and installed presets remain protected from edits and removal.
void TerminalPresetsTest::presetPersistenceAndOwnership()
{
    TerminalSettings settings;
    TerminalPresets presets{&settings};
    const LaunchSettings recipe{.command = {QStringLiteral("/bin/sh"), QStringLiteral("-l"), QStringLiteral("literal $HOME"), QString{}},
                                .directoryMode = LaunchSettings::DirectoryMode::Custom,
                                .directory = QDir::tempPath(),
                                .environment = {QStringLiteral("ONE=value"),
                                                QStringLiteral("EMPTY="),
                                                QStringLiteral("MANY=a=b"),
                                                QStringLiteral("LITERAL=$HOME"),
                                                QStringLiteral("ONE=last")}};
    const TerminalBackgroundImage backgroundImage{QDir(QDir::tempPath()).filePath(QStringLiteral("kwing-profile.png")), 0.4,
                                                   QStringLiteral("bottomRight"), QStringLiteral("uniform")};
    const TerminalBackgroundImage unfocusedBackgroundImage{QDir(QDir::tempPath()).filePath(QStringLiteral("kwing-inactive.png")), 0.65,
                                                           QStringLiteral("topLeft"), QStringLiteral("fill")};
    QVERIFY(presets.savePreset(QStringLiteral("Shell"),
                               recipe,
                               true,
                               QStringLiteral("konsole:Focused.colorscheme"),
                               QStringLiteral("Cascadia Mono"),
                               13,
                               0.85,
                               {},
                               {},
                               QStringLiteral("user:Unfocused.colorscheme"),
                               QStringLiteral("user:Unfocused-Light.colorscheme"),
                               QStringLiteral("user:Unfocused-Dark.colorscheme"),
                               750,
                               {{QStringLiteral("liga"), 0}, {QStringLiteral("ss01"), 1}},
                               {{QStringLiteral("wght"), 750.0}, {QStringLiteral("wdth"), 95.0}},
                               0.65,
                               QStringLiteral("2, 4"),
                               QStringLiteral("always"),
                               backgroundImage,
                               true,
                               unfocusedBackgroundImage,
                               QStringLiteral("all"),
                               QStringLiteral("vintage"),
                               73,
                               QStringLiteral("emptyBox"),
                               41,
                               QStringLiteral("#1a2b3c"),
                               QStringLiteral("Build shell"),
                               true,
                               true,
                               QStringLiteral("🧭"),
                               1,
                               0,
                               1,
                               0));
    const auto saved = presets.preset(QStringLiteral("Shell"));
    QVERIFY(saved);
    QVERIFY(presets.setMenuFolderForPreset(QStringLiteral("System Shell"), QStringLiteral("Development")));
    QCOMPARE(presets.menuFolders(), QStringList{QStringLiteral("Development")});
    QCOMPARE(presets.entries().first().toMap().value(QStringLiteral("menuFolder")).toString(), QStringLiteral("Development"));
    QVERIFY(!presets.setMenuFolderForPreset(QStringLiteral("System Shell"), QStringLiteral("Bad//Folder")));
    QCOMPARE(presets.entries().first().toMap().value(QStringLiteral("menuFolder")).toString(), QStringLiteral("Development"));
    TerminalSettings otherSettings;
    TerminalPresets reopened{&otherSettings};
    const auto loaded = reopened.preset(QStringLiteral("Shell"));
    QVERIFY(loaded);
    QCOMPARE(reopened.menuFolders(), QStringList{QStringLiteral("Development")});
    QCOMPARE(reopened.entries().first().toMap().value(QStringLiteral("menuFolder")).toString(), QStringLiteral("Development"));
    QCOMPARE(loaded->launch, recipe);
    QCOMPARE(loaded->unfocusedColorScheme, QStringLiteral("user:Unfocused.colorscheme"));
    QCOMPARE(loaded->unfocusedLightColorScheme, QStringLiteral("user:Unfocused-Light.colorscheme"));
    QCOMPARE(loaded->unfocusedDarkColorScheme, QStringLiteral("user:Unfocused-Dark.colorscheme"));
    QCOMPARE(loaded->fontWeight, 750);
    QCOMPARE(loaded->fontFeatures.value(QStringLiteral("liga")).toInt(), 0);
    QCOMPARE(loaded->fontAxes.value(QStringLiteral("wdth")).toDouble(), 95.0);
    QCOMPARE(loaded->unfocusedBackgroundOpacity, 0.65);
    QCOMPARE(loaded->padding, QStringLiteral("2, 4, 2, 4"));
    QCOMPARE(loaded->scrollbarState, QStringLiteral("always"));
    QCOMPARE(loaded->backgroundImage, backgroundImage);
    QCOMPARE(loaded->intenseTextStyle, QStringLiteral("all"));
    QCOMPARE(loaded->cursorShape, QStringLiteral("vintage"));
    QCOMPARE(loaded->cursorHeight, 73);
    QCOMPARE(loaded->unfocusedCursorShape, QStringLiteral("emptyBox"));
    QCOMPARE(loaded->unfocusedCursorHeight, 41);
    QCOMPARE(loaded->tabColor, QStringLiteral("#1a2b3c"));
    QCOMPARE(loaded->tabTitle, QStringLiteral("Build shell"));
    QVERIFY(loaded->suppressApplicationTitle);
    QVERIFY(loaded->hidden);
    QCOMPARE(loaded->icon, QStringLiteral("🧭"));
    QCOMPARE(loaded->useAcrylic, 1);
    QCOMPARE(loaded->unfocusedUseAcrylic, 0);
    QCOMPARE(loaded->retroTerminalEffect, 1);
    QCOMPARE(loaded->unfocusedRetroTerminalEffect, 0);
    QCOMPARE(QJsonDocument::fromJson(presets.portablePreset(QStringLiteral("Shell"), true, true, true, true)).object()
                 .value(QStringLiteral("appearance")).toObject().value(QStringLiteral("hidden")).toBool(), true);
    QVERIFY(loaded->unfocusedBackgroundImageOverride);
    QCOMPARE(loaded->unfocusedBackgroundImage, unfocusedBackgroundImage);
    const QVariantList shellMappings{
        QVariantMap{{QStringLiteral("presetName"), QStringLiteral("Shell")},
                    {QStringLiteral("shortcut"), QStringLiteral("Ctrl+Alt+I")},
                    {QStringLiteral("actionId"), QStringLiteral("terminal_send_text")},
                    {QStringLiteral("text"), QStringLiteral("ssh build-host.example")}},
        QVariantMap{{QStringLiteral("presetName"), QStringLiteral("Shell")},
                    {QStringLiteral("shortcut"), QStringLiteral("Ctrl+Alt+P")},
                    {QStringLiteral("matchMode"), QStringLiteral("physical")},
                    {QStringLiteral("nativeScanCode"), 30},
                    {QStringLiteral("modifiers"), (Qt::ControlModifier | Qt::AltModifier).toInt()},
                    {QStringLiteral("actionId"), QStringLiteral("terminal_send_key")},
                    {QStringLiteral("forwardKey"), QStringLiteral("Shift+F1")}}};
    QVERIFY(settings.saveProfileKeyboardMappings(shellMappings).isEmpty());
    const auto portable = presets.portablePreset(QStringLiteral("Shell"), true, true, true, true);
    QCOMPARE(QJsonDocument::fromJson(portable).object().value(QStringLiteral("version")).toInt(), 17);
    QVERIFY(!QJsonDocument::fromJson(portable).object().contains(QStringLiteral("profileKeyboardMappings")));
    const auto portableWithMappings = presets.portablePreset(QStringLiteral("Shell"), true, true, true, true, true);
    const auto portableWithMappingsDocument = QJsonDocument::fromJson(portableWithMappings).object();
    QCOMPARE(portableWithMappingsDocument.value(QStringLiteral("version")).toInt(), 18);
    QCOMPARE(portableWithMappingsDocument.value(QStringLiteral("profileKeyboardMappings")).toArray().size(), 2);
    const auto exportReview = presets.reviewPresetExport(QStringLiteral("Shell"), true, true, true, true, true);
    QVERIFY(exportReview.value(QStringLiteral("valid")).toBool());
    QCOMPARE(exportReview.value(QStringLiteral("profileKeyboardMappingCount")).toInt(), 2);
    QCOMPARE(exportReview.value(QStringLiteral("revision")).toString().toLatin1(),
             QCryptographicHash::hash(portableWithMappings, QCryptographicHash::Sha256).toHex());
    auto version14 = QJsonDocument::fromJson(portable).object();
    auto version14Appearance = version14.value(QStringLiteral("appearance")).toObject();
    version14Appearance.remove(QStringLiteral("icon"));
    version14Appearance.remove(QStringLiteral("useAcrylic"));
    version14Appearance.remove(QStringLiteral("unfocusedUseAcrylic"));
    version14Appearance.remove(QStringLiteral("retroTerminalEffect"));
    version14Appearance.remove(QStringLiteral("unfocusedRetroTerminalEffect"));
    version14.insert(QStringLiteral("appearance"), version14Appearance);
    version14.insert(QStringLiteral("version"), 14);
    const auto oldPortableReview = presets.reviewPortablePreset(QJsonDocument(version14).toJson());
    QVERIFY(oldPortableReview.value(QStringLiteral("valid")).toBool());
    QVERIFY(oldPortableReview.value(QStringLiteral("icon")).toString().isEmpty());
    QCOMPARE(oldPortableReview.value(QStringLiteral("useAcrylic")).toInt(), -1);
    QCOMPARE(oldPortableReview.value(QStringLiteral("unfocusedUseAcrylic")).toInt(), -1);
    QCOMPARE(oldPortableReview.value(QStringLiteral("retroTerminalEffect")).toInt(), -1);
    QCOMPARE(oldPortableReview.value(QStringLiteral("unfocusedRetroTerminalEffect")).toInt(), -1);
    const auto portableReview = presets.reviewPortablePreset(portableWithMappings);
    QVERIFY(portableReview.value(QStringLiteral("hasProfileKeyboardMappings")).toBool());
    QCOMPARE(portableReview.value(QStringLiteral("profileKeyboardMappingCount")).toInt(), 2);
    QCOMPARE(portableReview.value(QStringLiteral("unfocusedColorScheme")).toString(), QStringLiteral("user:Unfocused.colorscheme"));
    QCOMPARE(portableReview.value(QStringLiteral("fontWeight")).toInt(), 750);
    QCOMPARE(portableReview.value(QStringLiteral("fontFeatures")).toMap().value(QStringLiteral("ss01")).toInt(), 1);
    QCOMPARE(portableReview.value(QStringLiteral("unfocusedBackgroundOpacity")).toDouble(), 0.65);
    QCOMPARE(portableReview.value(QStringLiteral("padding")).toString(), QStringLiteral("2, 4, 2, 4"));
    QCOMPARE(portableReview.value(QStringLiteral("scrollbarState")).toString(), QStringLiteral("always"));
    QCOMPARE(portableReview.value(QStringLiteral("backgroundImageSource")).toString(), backgroundImage.source);
    QCOMPARE(portableReview.value(QStringLiteral("backgroundImageOpacity")).toDouble(), 0.4);
    QCOMPARE(portableReview.value(QStringLiteral("backgroundImageAlignment")).toString(), QStringLiteral("bottomRight"));
    QCOMPARE(portableReview.value(QStringLiteral("backgroundImageStretchMode")).toString(), QStringLiteral("uniform"));
    QVERIFY(portableReview.value(QStringLiteral("unfocusedBackgroundImageOverride")).toBool());
    QCOMPARE(portableReview.value(QStringLiteral("unfocusedBackgroundImageSource")).toString(), unfocusedBackgroundImage.source);
    QCOMPARE(portableReview.value(QStringLiteral("unfocusedBackgroundImageOpacity")).toDouble(), 0.65);
    QCOMPARE(portableReview.value(QStringLiteral("unfocusedBackgroundImageAlignment")).toString(), QStringLiteral("topLeft"));
    QCOMPARE(portableReview.value(QStringLiteral("unfocusedBackgroundImageStretchMode")).toString(), QStringLiteral("fill"));
    QCOMPARE(portableReview.value(QStringLiteral("intenseTextStyle")).toString(), QStringLiteral("all"));
    QCOMPARE(portableReview.value(QStringLiteral("cursorShape")).toString(), QStringLiteral("vintage"));
    QCOMPARE(portableReview.value(QStringLiteral("cursorHeight")).toInt(), 73);
    QCOMPARE(portableReview.value(QStringLiteral("unfocusedCursorShape")).toString(), QStringLiteral("emptyBox"));
    QCOMPARE(portableReview.value(QStringLiteral("unfocusedCursorHeight")).toInt(), 41);
    QCOMPARE(portableReview.value(QStringLiteral("tabColor")).toString(), QStringLiteral("#1a2b3c"));
    QCOMPARE(portableReview.value(QStringLiteral("tabTitle")).toString(), QStringLiteral("Build shell"));
    QVERIFY(portableReview.value(QStringLiteral("suppressApplicationTitle")).toBool());
    QVERIFY(portableReview.value(QStringLiteral("hidden")).toBool());
    QCOMPARE(portableReview.value(QStringLiteral("icon")).toString(), QStringLiteral("🧭"));
    QCOMPARE(portableReview.value(QStringLiteral("useAcrylic")).toInt(), 1);
    QCOMPARE(portableReview.value(QStringLiteral("unfocusedUseAcrylic")).toInt(), 0);
    QCOMPARE(portableReview.value(QStringLiteral("retroTerminalEffect")).toInt(), 1);
    QCOMPARE(portableReview.value(QStringLiteral("unfocusedRetroTerminalEffect")).toInt(), 0);
    const auto visibleEntries = presets.visibleEntries();
    QVERIFY(std::none_of(visibleEntries.cbegin(), visibleEntries.cend(), [](const QVariant &entry) {
        return entry.toMap().value(QStringLiteral("name")).toString() == QLatin1String("Shell");
    }));

    QVERIFY(presets.importPortablePreset(portableWithMappings, portableReview.value(QStringLiteral("revision")).toString(),
                                         QStringLiteral("Image copy"), true, true, true, true, true));
    const auto importedMappings = QJsonDocument::fromJson(settings.profileKeyboardMappings().toUtf8()).array();
    const auto imageCopyMappings = std::count_if(importedMappings.cbegin(), importedMappings.cend(), [](const QJsonValue &value) {
        return value.toObject().value(QStringLiteral("presetName")).toString() == QLatin1String("Image copy");
    });
    QCOMPARE(static_cast<int>(imageCopyMappings), 2);
    QVERIFY(std::any_of(importedMappings.cbegin(), importedMappings.cend(), [](const QJsonValue &value) {
        const auto mapping = value.toObject();
        return mapping.value(QStringLiteral("presetName")).toString() == QLatin1String("Image copy")
            && mapping.value(QStringLiteral("matchMode")).toString() == QLatin1String("physical")
            && mapping.value(QStringLiteral("nativeScanCode")).toInt() == 30;
    }));
    QVERIFY(presets.importPortablePreset(portableWithMappings, portableReview.value(QStringLiteral("revision")).toString(),
                                         QStringLiteral("Image copy without mappings"), true, true, true, true, false));
    const auto mappingsAfterOptOut = QJsonDocument::fromJson(settings.profileKeyboardMappings().toUtf8()).array();
    QVERIFY(std::none_of(mappingsAfterOptOut.cbegin(), mappingsAfterOptOut.cend(), [](const QJsonValue &value) {
        return value.toObject().value(QStringLiteral("presetName")).toString() == QLatin1String("Image copy without mappings");
    }));
    QCOMPARE(presets.preset(QStringLiteral("Image copy"))->unfocusedBackgroundImage, unfocusedBackgroundImage);
    QCOMPARE(presets.preset(QStringLiteral("Image copy"))->intenseTextStyle, QStringLiteral("all"));
    QCOMPARE(presets.preset(QStringLiteral("Image copy"))->cursorShape, QStringLiteral("vintage"));
    QCOMPARE(presets.preset(QStringLiteral("Image copy"))->cursorHeight, 73);
    QCOMPARE(presets.preset(QStringLiteral("Image copy"))->unfocusedCursorShape, QStringLiteral("emptyBox"));
    QCOMPARE(presets.preset(QStringLiteral("Image copy"))->unfocusedCursorHeight, 41);
    QCOMPARE(presets.preset(QStringLiteral("Image copy"))->tabColor, QStringLiteral("#1a2b3c"));
    QCOMPARE(presets.preset(QStringLiteral("Image copy"))->tabTitle, QStringLiteral("Build shell"));
    QVERIFY(presets.preset(QStringLiteral("Image copy"))->suppressApplicationTitle);
    QVERIFY(presets.preset(QStringLiteral("Image copy"))->hidden);
    QCOMPARE(presets.preset(QStringLiteral("Image copy"))->icon, QStringLiteral("🧭"));
    QCOMPARE(presets.preset(QStringLiteral("Image copy"))->useAcrylic, 1);
    QCOMPARE(presets.preset(QStringLiteral("Image copy"))->unfocusedUseAcrylic, 0);
    QCOMPARE(presets.preset(QStringLiteral("Image copy"))->retroTerminalEffect, 1);
    QCOMPARE(presets.preset(QStringLiteral("Image copy"))->unfocusedRetroTerminalEffect, 0);

    const QString installedDirectory{qEnvironmentVariable("XDG_DATA_DIRS") + QStringLiteral("/kwi/presets")};
    QVERIFY(QDir{}.mkpath(installedDirectory));
    const QString installedPath{installedDirectory + QStringLiteral("/installed.preset")};
    QVERIFY(QFile::copy(saved->path, installedPath));
    KConfig installed{installedPath, KConfig::SimpleConfig};
    installed.group(QStringLiteral("General")).writeEntry("Name", QStringLiteral("Installed"));
    QVERIFY(Kwi::syncConfig(installed));
    QFile file{installedPath};
    QVERIFY(file.open(QIODevice::ReadOnly));
    const QByteArray original{file.readAll()};
    file.close();
    presets.refresh();
    QVERIFY(presets.preset(QStringLiteral("Installed")));
    QVERIFY(!presets.savePreset(QStringLiteral("Installed"), {}));
    QVERIFY(!presets.removePreset(QStringLiteral("Installed")));
    QVERIFY(file.open(QIODevice::ReadOnly));
    QCOMPARE(file.readAll(), original);
}

void TerminalPresetsTest::presetMenuOrdering()
{
    TerminalSettings settings;
    TerminalPresets presets{&settings};
    const LaunchSettings recipe{.command = {QStringLiteral("/bin/sh")}};
    QVERIFY(presets.savePreset(QStringLiteral("Order Alpha"), recipe));
    QVERIFY(presets.savePreset(QStringLiteral("Order Beta"), recipe));

    const auto names = [](const QVariantList &entries) {
        QStringList result{};
        for (const auto &entry : entries)
            result.append(entry.toMap().value(QStringLiteral("name")).toString());
        return result;
    };
    const auto before = names(presets.visibleEntries());
    const auto betaIndex = before.indexOf(QStringLiteral("Order Beta"));
    QVERIFY(betaIndex > 0);
    const auto precedingName = before.at(betaIndex - 1);
    QVERIFY(presets.setMenuFolderForPreset(QStringLiteral("Order Beta"), QStringLiteral("Zulu/Nested")));
    QVERIFY(presets.setMenuFolderOptionsForPreset(QStringLiteral("Order Beta"), false, true));
    QVERIFY(presets.setMenuFolderForPreset(precedingName, QStringLiteral("Alpha")));
    QVERIFY(presets.setMenuSeparatorBeforePreset(QStringLiteral("Order Beta"), true));
    QVERIFY(presets.setMenuIconForPreset(QStringLiteral("Order Beta"), QStringLiteral("🧭")));
    QVERIFY(presets.setMenuFolderIconForPreset(QStringLiteral("Order Beta"), QStringLiteral("folder-development")));
    QVERIFY(!presets.setMenuFolderIconForPreset(QStringLiteral("Order Beta"), QStringLiteral("https://example.test/icon.png")));
    QVERIFY(!presets.setMenuIconForPreset(QStringLiteral("Order Beta"), QStringLiteral("https://example.test/icon.png")));
    const auto betaEntries = presets.entries();
    const auto betaEntry = std::find_if(betaEntries.cbegin(), betaEntries.cend(), [](const QVariant &entry) {
        return entry.toMap().value(QStringLiteral("name")).toString() == QLatin1String("Order Beta");
    });
    QVERIFY(betaEntry != betaEntries.cend());
    QVERIFY(betaEntry->toMap().value(QStringLiteral("menuSeparatorBefore")).toBool());
    QCOMPARE(betaEntry->toMap().value(QStringLiteral("menuFolderIcon")).toString(), QStringLiteral("folder-development"));
    QVERIFY(!betaEntry->toMap().value(QStringLiteral("menuFolderIconIsImage")).toBool());
    QVERIFY(!betaEntry->toMap().value(QStringLiteral("menuFolderAllowEmpty")).toBool());
    QVERIFY(betaEntry->toMap().value(QStringLiteral("menuFolderInline")).toBool());
    QCOMPARE(betaEntry->toMap().value(QStringLiteral("menuIcon")).toString(), QStringLiteral("🧭"));
    QVERIFY(!betaEntry->toMap().value(QStringLiteral("menuIconIsImage")).toBool());

    QVERIFY(presets.movePresetMenuEntry(QStringLiteral("Order Beta"), -1));
    const auto reordered = names(presets.visibleEntries());
    QCOMPARE(reordered.at(betaIndex - 1), QStringLiteral("Order Beta"));
    QCOMPARE(reordered.at(betaIndex), precedingName);
    QCOMPARE(presets.menuFolders(), QStringList({QStringLiteral("Zulu"), QStringLiteral("Zulu/Nested"), QStringLiteral("Alpha")}));
    QVERIFY(!presets.movePresetMenuEntry(reordered.first(), -1));

    QVERIFY(presets.savePreset(QStringLiteral("Order Later"), recipe));
    const auto afterAdd = names(presets.visibleEntries());
    QCOMPARE(afterAdd.last(), QStringLiteral("Order Later"));
    QVERIFY(presets.addMenuFolder(QStringLiteral("Empty/Standalone")));
    QVERIFY(!presets.addMenuFolder(QStringLiteral("Invalid//Path")));
    QVERIFY(presets.setMenuFolderIcon(QStringLiteral("Empty/Standalone"), QStringLiteral("folder-development")));
    QVERIFY(presets.setMenuFolderOptions(QStringLiteral("Empty/Standalone"), false, true));
    QVERIFY(!presets.removeMenuFolder(QStringLiteral("Empty")));

    TerminalSettings reopenedSettings;
    TerminalPresets reopened{&reopenedSettings};
    QCOMPARE(names(reopened.visibleEntries()), afterAdd);
    QCOMPARE(reopened.menuFolders(), QStringList({QStringLiteral("Zulu"), QStringLiteral("Zulu/Nested"), QStringLiteral("Alpha"),
                                                   QStringLiteral("Empty"), QStringLiteral("Empty/Standalone")}));
    const auto folderEntries = reopened.menuFolderEntries();
    const auto standaloneFolder = std::find_if(folderEntries.cbegin(), folderEntries.cend(), [](const QVariant &entry) {
        return entry.toMap().value(QStringLiteral("path")).toString() == QLatin1String("Empty/Standalone");
    });
    QVERIFY(standaloneFolder != folderEntries.cend());
    QCOMPARE(standaloneFolder->toMap().value(QStringLiteral("icon")).toString(), QStringLiteral("folder-development"));
    QVERIFY(!standaloneFolder->toMap().value(QStringLiteral("allowEmpty")).toBool());
    QVERIFY(standaloneFolder->toMap().value(QStringLiteral("inlineSingleEntry")).toBool());
    const auto reopenedEntries = reopened.entries();
    const auto reopenedBeta = std::find_if(reopenedEntries.cbegin(), reopenedEntries.cend(), [](const QVariant &entry) {
        return entry.toMap().value(QStringLiteral("name")).toString() == QLatin1String("Order Beta");
    });
    QVERIFY(reopenedBeta != reopenedEntries.cend());
    QVERIFY(reopenedBeta->toMap().value(QStringLiteral("menuSeparatorBefore")).toBool());
    QCOMPARE(reopenedBeta->toMap().value(QStringLiteral("menuFolderIcon")).toString(), QStringLiteral("folder-development"));
    QVERIFY(!reopenedBeta->toMap().value(QStringLiteral("menuFolderAllowEmpty")).toBool());
    QVERIFY(reopenedBeta->toMap().value(QStringLiteral("menuFolderInline")).toBool());
    QCOMPARE(reopenedBeta->toMap().value(QStringLiteral("menuIcon")).toString(), QStringLiteral("🧭"));
    QVERIFY(reopened.removeMenuFolder(QStringLiteral("Empty/Standalone")));
    QVERIFY(reopened.removeMenuFolder(QStringLiteral("Empty")));
}

// Oversized preset files are excluded from discovery and rejected on import.
void TerminalPresetsTest::rejectsOversizedPresetFiles()
{
    TerminalSettings settings;
    TerminalPresets presets{&settings};
    QVERIFY(presets.savePreset(QStringLiteral("Oversized"), {}));
    const auto saved = presets.preset(QStringLiteral("Oversized"));
    QVERIFY(saved);
    QFile file{saved->path};
    QVERIFY(file.open(QIODevice::Append));
    const QByteArray extra{"\n#" + QByteArray(1024 * 1024, 'x')};
    QCOMPARE(file.write(extra), extra.size());
    file.close();
    presets.refresh();
    QVERIFY(!presets.preset(QStringLiteral("Oversized")));
    QVERIFY(!presets.importPreset(QUrl::fromLocalFile(saved->path)));
}

void TerminalPresetsTest::reviewedPortablePresets()
{
    TerminalSettings settings;
    TerminalPresets presets{&settings};
    QTemporaryDir output;
    QVERIFY(output.isValid());
    const LaunchSettings recipe{.command = {QStringLiteral("/bin/sh"), QStringLiteral("-i")},
                                .directoryMode = LaunchSettings::DirectoryMode::Custom,
                                .directory = QDir::tempPath(),
                                .environment = {QStringLiteral("TOKEN=secret-value")},
                                .container = QStringLiteral("toolbox:dev"),
                                .inheritContainerContext = true};
    QVERIFY(presets.savePreset(QStringLiteral("Project"), recipe));
    const auto original = presets.preset(QStringLiteral("Project"));
    QVERIFY(original);
    const auto permissions = QFileInfo(original->path).permissions();
    QVERIFY(!(permissions & (QFileDevice::ReadGroup | QFileDevice::ReadOther)));
    const auto review = presets.reviewPresetExport(original->name, true, true, true, false);
    QVERIFY(review.value(QStringLiteral("valid")).toBool());
    QCOMPARE(review.value(QStringLiteral("omittedEnvironment")).toInt(), 1);
    const QUrl file = QUrl::fromLocalFile(output.filePath(QStringLiteral("project.kwipreset.json")));
    QVERIFY(presets.exportPreset(original->name, file, review.value(QStringLiteral("revision")).toString(), true, true, true, false));
    QFile exported(file.toLocalFile());
    QVERIFY(exported.open(QIODevice::ReadOnly));
    const auto bytes = exported.readAll();
    QVERIFY(!bytes.contains("secret-value"));
    QVERIFY(!bytes.contains("TOKEN"));
    exported.close();
    QVERIFY(!presets.exportPreset(original->name, file, review.value(QStringLiteral("revision")).toString(), true, true, true, false));
    const auto incoming = presets.reviewPresetImport(file);
    QVERIFY(incoming.value(QStringLiteral("conflict")).toBool());
    QVERIFY(!presets.importReviewedPreset(file, incoming.value(QStringLiteral("revision")).toString(), original->name, true, true, true, false));
    QVERIFY(
        presets.importReviewedPreset(file, incoming.value(QStringLiteral("revision")).toString(), QStringLiteral("Safe shell"), false, false, false, false));
    QCOMPARE(presets.preset(QStringLiteral("Safe shell"))->launch, LaunchSettings{});
    QVERIFY(presets.importReviewedPreset(file, incoming.value(QStringLiteral("revision")).toString(), QStringLiteral("Reviewed"), true, true, true, false));
    auto expected = recipe;
    expected.environment.clear();
    QCOMPARE(presets.preset(QStringLiteral("Reviewed"))->launch, expected);
    QVERIFY(exported.open(QIODevice::Append));
    QCOMPARE(exported.write("\n"), 1);
    exported.close();
    QVERIFY(!presets.importReviewedPreset(file, incoming.value(QStringLiteral("revision")).toString(), QStringLiteral("Stale"), true, true, true, false));
    QVERIFY(!presets.preset(QStringLiteral("Stale")));
    const auto legacy = presets.reviewPresetImport(QUrl::fromLocalFile(original->path));
    QVERIFY(legacy.value(QStringLiteral("valid")).toBool());
    QCOMPARE(legacy.value(QStringLiteral("omittedEnvironment")).toInt(), 1);
    QVERIFY(presets.importReviewedPreset(QUrl::fromLocalFile(original->path),
                                         legacy.value(QStringLiteral("revision")).toString(),
                                         QStringLiteral("Legacy safe"),
                                         true,
                                         false,
                                         false,
                                         false));
    QCOMPARE(presets.preset(QStringLiteral("Legacy safe"))->launch.command, recipe.command);
    QVERIFY(presets.preset(QStringLiteral("Legacy safe"))->launch.environment.isEmpty());
}

void TerminalPresetsTest::reviewedWindowsTerminalProfiles()
{
    TerminalSettings settings;
    TerminalPresets presets{&settings};
    QTemporaryDir source;
    QVERIFY(source.isValid());
    const auto marker = source.filePath(QStringLiteral("must-not-run"));
    const auto command = QStringLiteral("\"/bin/sh\" -c \"touch %1\"").arg(marker);
    const auto encodedCommand = QJsonDocument(QJsonArray{command}).toJson(QJsonDocument::Compact).mid(1);
    const auto commandJson = QString::fromUtf8(encodedCommand.left(encodedCommand.size() - 1));
    const auto jsonc = QStringLiteral(R"JSON({
  // Windows Terminal settings support comments and trailing commas.
  "tabWidthMode": "titleLength",
  "newTabPosition": "afterCurrentTab",
  "showTabsInTitlebar": false,
  "showTabsFullscreen": true,
  "showTerminalTitleInTitlebar": false,
  "useAcrylicInTabRow": true,
  "alwaysShowTabs": false,
  "confirmCloseAllTabs": false,
  "alwaysOnTop": true,
  "profiles": {
    "defaults": {
      "environment": { "DEFAULT_TOKEN": "default-secret", },
      "font": { "face": "Cascadia Mono", "size": 12, "weight": "bold", "features": { "liga": 0, "ss01": 1, }, "axes": { "wdth": 90, }, },
      "acrylicOpacity": 0.65,
      "useAcrylic": true,
      "padding": 8,
      "scrollbarState": "always",
      "colorScheme": "Campbell",
      "experimental": { "retroTerminalEffect": true, },
      "unfocusedAppearance": { "background": "#222222", "useAcrylic": true,
        "experimental": { "retroTerminalEffect": true, }, },
    },
    "list": [
      {
        "guid": "{11111111-1111-1111-1111-111111111111}",
        "name": "Reviewed Shell",
        "commandline": %2,
        "startingDirectory": "%1",
        "environment": { "PROFILE_TOKEN": "profile-secret", },
        "font": { "size": 15, "axes": { "wght": 650, }, },
        "opacity": 78,
        "padding": "1, 2, 3, 4",
        "scrollbarState": "hidden",
        "colorScheme": "Test Scheme",
        "foreground": "#123456",
        "background": "#234567",
        "selectionBackground": "#345678",
        "cursorColor": "#456789",
        "unfocusedAppearance": { "foreground": "#654321", "cursorColor": "#fedcba", "opacity": 50, "useAcrylic": false,
          "experimental": { "retroTerminalEffect": false, }, },
        "useAcrylic": true,
        "experimental": { "retroTerminalEffect": true, "useAtlasEngine": true, },
      },
      { "name": "Default Command", "colorScheme": { "light": "Test Scheme", "dark": "Test Scheme" }, },
      { "name": "Terminal Default" },
      { "name": "Shader Profile", "experimental": { "retroTerminalEffect": true, "pixelShaderPath": "shader.hlsl" } },
    ],
  },
  "schemes": [
    {
      "name": "Test Scheme",
      "foreground": "#f0f0f0",
      "background": "#101010",
      "selectionBackground": "#404040",
      "cursorColor": "#ffffff",
      "black": "#000000", "red": "#800000", "green": "#008000", "yellow": "#808000",
      "blue": "#000080", "purple": "#800080", "cyan": "#008080", "white": "#c0c0c0",
      "brightBlack": "#808080", "brightRed": "#ff0000", "brightGreen": "#00ff00", "brightYellow": "#ffff00",
      "brightBlue": "#0000ff", "brightPurple": "#ff00ff", "brightCyan": "#00ffff", "brightWhite": "#ffffff",
    },
  ],
})JSON")
                           .arg(QDir::tempPath(), commandJson);
    const QUrl file = QUrl::fromLocalFile(source.filePath(QStringLiteral("settings.json")));
    QFile settingsFile{file.toLocalFile()};
    QVERIFY(settingsFile.open(QIODevice::WriteOnly));
    QCOMPARE(settingsFile.write(jsonc.toUtf8()), jsonc.toUtf8().size());
    settingsFile.close();

    const auto selection = presets.reviewPresetImport(file);
    QVERIFY(!selection.value(QStringLiteral("valid")).toBool());
    QCOMPARE(selection.value(QStringLiteral("sourceFormat")).toString(), QStringLiteral("Windows Terminal"));
    const auto profiles = selection.value(QStringLiteral("profiles")).toList();
    QCOMPARE(profiles.size(), 4);
    const auto shellId = profiles.first().toMap().value(QStringLiteral("id")).toString();
    const auto review = presets.reviewWindowsTerminalProfile(file, shellId);
    QVERIFY(review.value(QStringLiteral("valid")).toBool());
    QCOMPARE(review.value(QStringLiteral("tabWidthMode")).toInt(), 1);
    QCOMPARE(review.value(QStringLiteral("newTabPosition")).toInt(), 0);
    QCOMPARE(review.value(QStringLiteral("showTabsInTitlebar")).toInt(), 0);
    QCOMPARE(review.value(QStringLiteral("showTabsFullscreen")).toInt(), 1);
    QCOMPARE(review.value(QStringLiteral("showTerminalTitleInTitlebar")).toInt(), 0);
    QCOMPARE(review.value(QStringLiteral("useAcrylicInTabRow")).toInt(), 1);
    QCOMPARE(review.value(QStringLiteral("alwaysShowTabs")).toInt(), 0);
    QCOMPARE(review.value(QStringLiteral("confirmCloseAllTabs")).toInt(), 0);
    QCOMPARE(review.value(QStringLiteral("alwaysOnTop")).toInt(), 1);
    auto unsupportedSettings = jsonc;
    unsupportedSettings.replace(QStringLiteral("\"tabWidthMode\": \"titleLength\""), QStringLiteral("\"tabWidthMode\": \"widest\""));
    unsupportedSettings.replace(QStringLiteral("\"newTabPosition\": \"afterCurrentTab\""), QStringLiteral("\"newTabPosition\": \"afterFocusedTab\""));
    unsupportedSettings.replace(QStringLiteral("\"showTabsInTitlebar\": false"), QStringLiteral("\"showTabsInTitlebar\": \"no\""));
    unsupportedSettings.replace(QStringLiteral("\"showTabsFullscreen\": true"), QStringLiteral("\"showTabsFullscreen\": \"yes\""));
    unsupportedSettings.replace(QStringLiteral("\"showTerminalTitleInTitlebar\": false"), QStringLiteral("\"showTerminalTitleInTitlebar\": \"no\""));
    unsupportedSettings.replace(QStringLiteral("\"useAcrylicInTabRow\": true"), QStringLiteral("\"useAcrylicInTabRow\": \"yes\""));
    unsupportedSettings.replace(QStringLiteral("\"alwaysShowTabs\": false"), QStringLiteral("\"alwaysShowTabs\": \"no\""));
    unsupportedSettings.replace(QStringLiteral("\"confirmCloseAllTabs\": false"), QStringLiteral("\"confirmCloseAllTabs\": \"no\""));
    unsupportedSettings.replace(QStringLiteral("\"alwaysOnTop\": true"), QStringLiteral("\"alwaysOnTop\": \"yes\""));
    const auto unsupportedPath = source.filePath(QStringLiteral("unsupported-root-settings.json"));
    QFile unsupportedFile{unsupportedPath};
    QVERIFY(unsupportedFile.open(QIODevice::WriteOnly));
    QCOMPARE(unsupportedFile.write(unsupportedSettings.toUtf8()), unsupportedSettings.toUtf8().size());
    unsupportedFile.close();
    const auto unsupportedReview = presets.reviewWindowsTerminalProfile(QUrl::fromLocalFile(unsupportedPath), shellId);
    QCOMPARE(unsupportedReview.value(QStringLiteral("tabWidthMode")).toInt(), -1);
    QCOMPARE(unsupportedReview.value(QStringLiteral("newTabPosition")).toInt(), -1);
    QCOMPARE(unsupportedReview.value(QStringLiteral("showTabsInTitlebar")).toInt(), -1);
    QCOMPARE(unsupportedReview.value(QStringLiteral("showTabsFullscreen")).toInt(), -1);
    QCOMPARE(unsupportedReview.value(QStringLiteral("showTerminalTitleInTitlebar")).toInt(), -1);
    QCOMPARE(unsupportedReview.value(QStringLiteral("useAcrylicInTabRow")).toInt(), -1);
    QCOMPARE(unsupportedReview.value(QStringLiteral("alwaysShowTabs")).toInt(), -1);
    QCOMPARE(unsupportedReview.value(QStringLiteral("confirmCloseAllTabs")).toInt(), -1);
    QCOMPARE(unsupportedReview.value(QStringLiteral("alwaysOnTop")).toInt(), -1);
    QVERIFY(unsupportedReview.value(QStringLiteral("omittedFields")).toStringList().contains(
        QStringLiteral("tabWidthMode (expected equal, titleLength, or compact)")));
    QVERIFY(unsupportedReview.value(QStringLiteral("omittedFields")).toStringList().contains(
        QStringLiteral("newTabPosition (expected afterCurrentTab or afterLastTab)")));
    QVERIFY(unsupportedReview.value(QStringLiteral("omittedFields")).toStringList().contains(
        QStringLiteral("showTabsInTitlebar (expected true or false)")));
    QVERIFY(unsupportedReview.value(QStringLiteral("omittedFields")).toStringList().contains(
        QStringLiteral("showTabsFullscreen (expected true or false)")));
    QVERIFY(unsupportedReview.value(QStringLiteral("omittedFields")).toStringList().contains(
        QStringLiteral("showTerminalTitleInTitlebar (expected true or false)")));
    QVERIFY(unsupportedReview.value(QStringLiteral("omittedFields")).toStringList().contains(
        QStringLiteral("useAcrylicInTabRow (expected true or false)")));
    QVERIFY(unsupportedReview.value(QStringLiteral("omittedFields")).toStringList().contains(
        QStringLiteral("alwaysShowTabs (expected true or false)")));
    QVERIFY(unsupportedReview.value(QStringLiteral("omittedFields")).toStringList().contains(
        QStringLiteral("confirmCloseAllTabs (expected true or false)")));
    QVERIFY(unsupportedReview.value(QStringLiteral("omittedFields")).toStringList().contains(
        QStringLiteral("alwaysOnTop (expected true or false)")));
    auto defaultSettings = jsonc;
    defaultSettings.replace(QStringLiteral("  \"tabWidthMode\": \"titleLength\",\n"), QString{});
    defaultSettings.replace(QStringLiteral("  \"newTabPosition\": \"afterCurrentTab\",\n"), QString{});
    defaultSettings.replace(QStringLiteral("  \"showTabsInTitlebar\": false,\n"), QString{});
    defaultSettings.replace(QStringLiteral("  \"showTabsFullscreen\": true,\n"), QString{});
    defaultSettings.replace(QStringLiteral("  \"showTerminalTitleInTitlebar\": false,\n"), QString{});
    defaultSettings.replace(QStringLiteral("  \"useAcrylicInTabRow\": true,\n"), QString{});
    defaultSettings.replace(QStringLiteral("  \"alwaysShowTabs\": false,\n"), QString{});
    defaultSettings.replace(QStringLiteral("  \"confirmCloseAllTabs\": false,\n"), QString{});
    defaultSettings.replace(QStringLiteral("  \"alwaysOnTop\": true,\n"), QString{});
    const auto defaultPath = source.filePath(QStringLiteral("default-root-settings.json"));
    QFile defaultFile{defaultPath};
    QVERIFY(defaultFile.open(QIODevice::WriteOnly));
    QCOMPARE(defaultFile.write(defaultSettings.toUtf8()), defaultSettings.toUtf8().size());
    defaultFile.close();
    const auto defaultRootReview = presets.reviewWindowsTerminalProfile(QUrl::fromLocalFile(defaultPath), shellId);
    QCOMPARE(defaultRootReview.value(QStringLiteral("tabWidthMode")).toInt(), TerminalSettings::Equal);
    QCOMPARE(defaultRootReview.value(QStringLiteral("newTabPosition")).toInt(), TerminalSettings::AtEnd);
    QCOMPARE(defaultRootReview.value(QStringLiteral("showTabsInTitlebar")).toInt(), 1);
    QCOMPARE(defaultRootReview.value(QStringLiteral("showTabsFullscreen")).toInt(), 0);
    QCOMPARE(defaultRootReview.value(QStringLiteral("showTerminalTitleInTitlebar")).toInt(), 1);
    QCOMPARE(defaultRootReview.value(QStringLiteral("useAcrylicInTabRow")).toInt(), 0);
    QCOMPARE(defaultRootReview.value(QStringLiteral("alwaysShowTabs")).toInt(), 1);
    QCOMPARE(defaultRootReview.value(QStringLiteral("confirmCloseAllTabs")).toInt(), 1);
    QCOMPARE(defaultRootReview.value(QStringLiteral("alwaysOnTop")).toInt(), 0);
    QCOMPARE(review.value(QStringLiteral("command")).toStringList(),
             QStringList({QStringLiteral("/bin/sh"), QStringLiteral("-c"), QStringLiteral("touch %1").arg(marker)}));
    QCOMPARE(review.value(QStringLiteral("directoryMode")).toInt(), static_cast<int>(LaunchSettings::DirectoryMode::Custom));
    QCOMPARE(review.value(QStringLiteral("directory")).toString(), QDir::tempPath());
    QCOMPARE(review.value(QStringLiteral("fontFamily")).toString(), QStringLiteral("Cascadia Mono"));
    QCOMPARE(review.value(QStringLiteral("fontPointSize")).toDouble(), 15.0);
    QCOMPARE(review.value(QStringLiteral("fontWeight")).toInt(), 700);
    QCOMPARE(review.value(QStringLiteral("fontFeatures")).toMap().value(QStringLiteral("liga")).toDouble(), 0.0);
    QCOMPARE(review.value(QStringLiteral("fontFeatures")).toMap().value(QStringLiteral("ss01")).toDouble(), 1.0);
    QCOMPARE(review.value(QStringLiteral("fontAxes")).toMap().value(QStringLiteral("wght")).toDouble(), 650.0);
    QCOMPARE(review.value(QStringLiteral("backgroundOpacity")).toDouble(), 0.78);
    QCOMPARE(review.value(QStringLiteral("unfocusedBackgroundOpacity")).toDouble(), 0.5);
    QCOMPARE(review.value(QStringLiteral("useAcrylic")).toInt(), 1);
    QCOMPARE(review.value(QStringLiteral("unfocusedUseAcrylic")).toInt(), 0);
    QCOMPARE(review.value(QStringLiteral("retroTerminalEffect")).toInt(), 1);
    QCOMPARE(review.value(QStringLiteral("unfocusedRetroTerminalEffect")).toInt(), 0);
    QCOMPARE(review.value(QStringLiteral("padding")).toString(), QStringLiteral("1, 2, 3, 4"));
    QCOMPARE(review.value(QStringLiteral("scrollbarState")).toString(), QStringLiteral("hidden"));
    QCOMPARE(review.value(QStringLiteral("omittedEnvironment")).toInt(), 1);
    const auto omitted = review.value(QStringLiteral("omittedFields")).toStringList();
    QVERIFY(!omitted.contains(QStringLiteral("useAcrylic")));
    QVERIFY(!omitted.contains(QStringLiteral("unfocusedAppearance.useAcrylic")));
    QVERIFY(omitted.contains(QStringLiteral("experimental.useAtlasEngine")));
    const auto palettes = review.value(QStringLiteral("windowsTerminalPalettes")).toMap();
    QVERIFY(palettes.contains(QStringLiteral("default")));
    const auto focused = palettes.value(QStringLiteral("default")).toMap();
    QCOMPARE(focused.value(QStringLiteral("name")).toString(), QStringLiteral("Test Scheme · Reviewed Shell overrides"));
    QCOMPARE(focused.value(QStringLiteral("foreground")).toString(), QStringLiteral("#123456"));
    QCOMPARE(focused.value(QStringLiteral("background")).toString(), QStringLiteral("#234567"));
    QCOMPARE(focused.value(QStringLiteral("selectionBackground")).toString(), QStringLiteral("#345678"));
    QCOMPARE(focused.value(QStringLiteral("cursorColor")).toString(), QStringLiteral("#456789"));
    const auto unfocused = palettes.value(QStringLiteral("unfocused")).toMap();
    QCOMPARE(unfocused.value(QStringLiteral("foreground")).toString(), QStringLiteral("#654321"));
    QCOMPARE(unfocused.value(QStringLiteral("background")).toString(), QStringLiteral("#222222"));
    QCOMPARE(unfocused.value(QStringLiteral("cursorColor")).toString(), QStringLiteral("#fedcba"));
    QVERIFY(!review.value(QStringLiteral("omittedFields")).toStringList().contains(QStringLiteral("unfocusedAppearance.opacity")));
    QVERIFY(!QJsonDocument::fromVariant(review).toJson().contains("profile-secret"));
    QVERIFY(!QJsonDocument::fromVariant(review).toJson().contains("default-secret"));

    QVERIFY(presets.importReviewedWindowsTerminalProfile(file,
                                                         review.value(QStringLiteral("revision")).toString(),
                                                         shellId,
                                                         QStringLiteral("Imported Shell"),
                                                         true,
                                                         true,
                                                         true,
                                                         {},
                                                         {},
                                                         {}));
    const auto imported = presets.preset(QStringLiteral("Imported Shell"));
    QVERIFY(imported);
    QCOMPARE(imported->launch.command, review.value(QStringLiteral("command")).toStringList());
    QCOMPARE(imported->launch.directory, QDir::tempPath());
    QVERIFY(imported->launch.environment.isEmpty());
    QCOMPARE(imported->fontFamily, QStringLiteral("Cascadia Mono"));
    QCOMPARE(imported->fontPointSize, 15.0);
    QCOMPARE(imported->fontWeight, 700);
    QCOMPARE(imported->fontFeatures.value(QStringLiteral("ss01")).toDouble(), 1.0);
    QCOMPARE(imported->fontAxes.value(QStringLiteral("wght")).toDouble(), 650.0);
    QCOMPARE(imported->backgroundOpacity, 0.78);
    QCOMPARE(imported->unfocusedBackgroundOpacity, 0.5);
    QCOMPARE(imported->useAcrylic, 1);
    QCOMPARE(imported->unfocusedUseAcrylic, 0);
    QCOMPARE(imported->retroTerminalEffect, 1);
    QCOMPARE(imported->unfocusedRetroTerminalEffect, 0);
    QCOMPARE(imported->padding, QStringLiteral("1, 2, 3, 4"));
    QCOMPARE(imported->scrollbarState, QStringLiteral("hidden"));
    QVERIFY(imported->colorScheme.isEmpty());
    QVERIFY(!QFileInfo::exists(marker));

    const auto defaultId = profiles.at(1).toMap().value(QStringLiteral("id")).toString();
    const auto defaultReview = presets.reviewWindowsTerminalProfile(file, defaultId);
    QVERIFY(defaultReview.value(QStringLiteral("valid")).toBool());
    QCOMPARE(defaultReview.value(QStringLiteral("command")).toStringList(), QStringList{QStringLiteral("cmd.exe")});
    QVERIFY(defaultReview.value(QStringLiteral("omittedFields")).toStringList().contains(QStringLiteral("startingDirectory (launch-context default)")));
    QCOMPARE(defaultReview.value(QStringLiteral("backgroundOpacity")).toDouble(), 0.65);
    QCOMPARE(defaultReview.value(QStringLiteral("useAcrylic")).toInt(), 1);
    QCOMPARE(defaultReview.value(QStringLiteral("unfocusedUseAcrylic")).toInt(), 1);
    QCOMPARE(defaultReview.value(QStringLiteral("retroTerminalEffect")).toInt(), 1);
    QCOMPARE(defaultReview.value(QStringLiteral("unfocusedRetroTerminalEffect")).toInt(), 1);
    QCOMPARE(defaultReview.value(QStringLiteral("padding")).toString(), QStringLiteral("8, 8, 8, 8"));
    QCOMPARE(defaultReview.value(QStringLiteral("scrollbarState")).toString(), QStringLiteral("always"));
    const auto pairedPalettes = defaultReview.value(QStringLiteral("windowsTerminalPalettes")).toMap();
    QVERIFY(pairedPalettes.contains(QStringLiteral("light")));
    QVERIFY(pairedPalettes.contains(QStringLiteral("dark")));

    const auto terminalDefaultId = profiles.at(2).toMap().value(QStringLiteral("id")).toString();
    const auto terminalDefaultReview = presets.reviewWindowsTerminalProfile(file, terminalDefaultId);
    QCOMPARE(terminalDefaultReview.value(QStringLiteral("windowsTerminalSchemeNames")).toMap().value(QStringLiteral("default")).toString(),
             QStringLiteral("Campbell"));

    const auto shaderReview = presets.reviewWindowsTerminalProfile(
        file, profiles.at(3).toMap().value(QStringLiteral("id")).toString());
    QCOMPARE(shaderReview.value(QStringLiteral("retroTerminalEffect")).toInt(), -1);
    const auto shaderOmissions = shaderReview.value(QStringLiteral("omittedFields")).toStringList();
    QVERIFY(shaderOmissions.contains(QStringLiteral("experimental.pixelShaderPath")));
    QVERIFY(std::any_of(shaderOmissions.cbegin(), shaderOmissions.cend(), [](const QString &field) {
        return field.startsWith(QStringLiteral("experimental.retroTerminalEffect (overridden"));
    }));

    auto malformedCommand = QJsonDocument(QJsonArray{QStringLiteral("\"unterminated")}).toJson(QJsonDocument::Compact).mid(1);
    malformedCommand.chop(1);
    auto malformedSettings = jsonc;
    QVERIFY(malformedSettings.contains(commandJson));
    malformedSettings.replace(commandJson, QString::fromUtf8(malformedCommand));
    const auto malformedPath = source.filePath(QStringLiteral("malformed.json"));
    QFile malformedFile{malformedPath};
    QVERIFY(malformedFile.open(QIODevice::WriteOnly));
    QCOMPARE(malformedFile.write(malformedSettings.toUtf8()), malformedSettings.toUtf8().size());
    malformedFile.close();
    const auto malformedReview = presets.reviewWindowsTerminalProfile(QUrl::fromLocalFile(malformedPath), shellId);
    QVERIFY(!malformedReview.value(QStringLiteral("valid")).toBool());

    QVERIFY(settingsFile.open(QIODevice::Append));
    QCOMPARE(settingsFile.write("\n"), 1);
    settingsFile.close();
    QVERIFY(!presets.importReviewedWindowsTerminalProfile(file,
                                                          review.value(QStringLiteral("revision")).toString(),
                                                          shellId,
                                                          QStringLiteral("Stale Shell"),
                                                          true,
                                                          true,
                                                          true,
                                                          {},
                                                          {},
                                                          {}));
    QVERIFY(!presets.preset(QStringLiteral("Stale Shell")));
    QVERIFY(!QFileInfo::exists(marker));
}

void TerminalPresetsTest::reviewedWindowsTerminalNewTabMenu()
{
    TerminalSettings settings;
    TerminalPresets presets{&settings};
    LaunchSettings recipe;
    recipe.command = {QStringLiteral("/bin/sh")};
    QVERIFY(presets.savePreset(QStringLiteral("PowerShell"), recipe, false));
    QVERIFY(presets.savePreset(QStringLiteral("Ubuntu"), recipe, false));
    QVERIFY(presets.savePreset(QStringLiteral("Command Prompt"), recipe, false));

    QTemporaryDir source;
    QVERIFY(source.isValid());
    QVERIFY(QDir().mkpath(source.filePath(QStringLiteral("icons"))));
    const auto settingsPath = source.filePath(QStringLiteral("settings.json"));
    QFile file{settingsPath};
    QVERIFY(file.open(QIODevice::WriteOnly));
    const QByteArray menuJson = R"JSON({
      // The menu supports comments and trailing commas like the source settings file.
      "profiles": { "defaults": { "commandline": "pwsh.exe" }, "list": [
        { "guid": "{11111111-1111-1111-1111-111111111111}", "name": "PowerShell" },
        { "guid": "{22222222-2222-2222-2222-222222222222}", "name": "Ubuntu", "source": "Microsoft.Terminal.Wsl", "commandline": "wsl.exe" },
        { "guid": "{33333333-3333-3333-3333-333333333333}", "name": "Command Prompt" },
      ], },
      "actions": [ { "id": "User.OpenSettings", "name": "Open Settings", "command": "openSettings", "icon": "icons/settings.png" } ],
      "newTabMenu": [
        { "type": "profile", "profile": "{11111111-1111-1111-1111-111111111111}", "icon": "icons/shell.png" },
        { "type": "separator" },
        { "type": "folder", "name": "Linux", "icon": "🧭", "inline": true, "entries": [
          { "type": "matchProfiles", "name": "Ubuntu", "commandline": "wsl.exe", "source": "Microsoft.Terminal.Wsl" },
          { "type": "action", "id": "User.OpenSettings" },
        ] },
        { "type": "folder", "name": "Skipped empty", "allowEmpty": false, "entries": [] },
        { "type": "remainingProfiles" },
      ],
    })JSON";
    QCOMPARE(file.write(menuJson), menuJson.size());
    file.close();

    const auto url = QUrl::fromLocalFile(settingsPath);
    const auto review = presets.reviewWindowsTerminalMenu(url);
    QVERIFY(review.value(QStringLiteral("valid")).toBool());
    QVERIFY(review.value(QStringLiteral("importable")).toBool());
    const auto entries = review.value(QStringLiteral("entries")).toList();
    QCOMPARE(entries.size(), 5);
    QCOMPARE(entries.at(0).toMap().value(QStringLiteral("kind")).toString(), QStringLiteral("preset"));
    QCOMPARE(entries.at(0).toMap().value(QStringLiteral("icon")).toString(), source.filePath(QStringLiteral("icons/shell.png")));
    QCOMPARE(entries.at(1).toMap().value(QStringLiteral("kind")).toString(), QStringLiteral("separator"));
    const auto folder = entries.at(2).toMap();
    QCOMPARE(folder.value(QStringLiteral("kind")).toString(), QStringLiteral("folder"));
    QCOMPARE(folder.value(QStringLiteral("name")).toString(), QStringLiteral("Linux"));
    QCOMPARE(folder.value(QStringLiteral("icon")).toString(), QStringLiteral("🧭"));
    QCOMPARE(folder.value(QStringLiteral("inline")).toBool(), true);
    const auto folderEntries = folder.value(QStringLiteral("entries")).toList();
    QCOMPARE(folderEntries.size(), 2);
    QCOMPARE(folderEntries.at(0).toMap().value(QStringLiteral("name")).toString(), QStringLiteral("Ubuntu"));
    QCOMPARE(folderEntries.at(1).toMap().value(QStringLiteral("appAction")).toString(), QStringLiteral("settingsAction"));
    QCOMPARE(folderEntries.at(1).toMap().value(QStringLiteral("icon")).toString(), source.filePath(QStringLiteral("icons/settings.png")));
    const auto skippedEmpty = entries.at(3).toMap();
    QCOMPARE(skippedEmpty.value(QStringLiteral("name")).toString(), QStringLiteral("Skipped empty"));
    QCOMPARE(skippedEmpty.value(QStringLiteral("allowEmpty")).toBool(), false);
    QCOMPARE(entries.at(4).toMap().value(QStringLiteral("name")).toString(), QStringLiteral("Command Prompt"));

    const auto revision = review.value(QStringLiteral("revision")).toString();
    QVERIFY(presets.importReviewedWindowsTerminalMenu(url, revision));
    QVERIFY(presets.hasImportedWindowsTerminalMenu());
    QCOMPARE(presets.importedWindowsTerminalMenu(), entries);

    QVERIFY(presets.removePreset(QStringLiteral("Ubuntu")));
    QVERIFY(presets.savePreset(QStringLiteral("WSL Shell"), recipe, false));
    const auto unmappedReview = presets.reviewWindowsTerminalMenu(url);
    QVERIFY(unmappedReview.value(QStringLiteral("valid")).toBool());
    QVERIFY(!unmappedReview.value(QStringLiteral("importable")).toBool());
    const auto profileReferences = unmappedReview.value(QStringLiteral("profileReferences")).toList();
    const auto ubuntuReference = std::find_if(profileReferences.cbegin(), profileReferences.cend(), [](const QVariant &value) {
        return value.toMap().value(QStringLiteral("sourceName")).toString() == QLatin1String("Ubuntu");
    });
    QVERIFY(ubuntuReference != profileReferences.cend());
    const QVariantMap profileMappings{{ubuntuReference->toMap().value(QStringLiteral("id")).toString(),
                                       presets.preset(QStringLiteral("WSL Shell"))->id}};
    const auto mappedReview = presets.reviewWindowsTerminalMenu(url, profileMappings);
    QVERIFY(mappedReview.value(QStringLiteral("importable")).toBool());
    QVERIFY(presets.importReviewedWindowsTerminalMenu(url,
                                                      mappedReview.value(QStringLiteral("revision")).toString(),
                                                      profileMappings));
    const auto mappedTree = presets.importedWindowsTerminalMenu();
    const auto mappedFolderEntries = mappedTree.at(2).toMap().value(QStringLiteral("entries")).toList();
    QCOMPARE(mappedFolderEntries.at(0).toMap().value(QStringLiteral("id")).toString(),
             presets.preset(QStringLiteral("WSL Shell"))->id);

    auto unsupported = menuJson;
    unsupported.replace("\"command\": \"openSettings\"", "\"command\": \"wt\"");
    QVERIFY(file.open(QIODevice::WriteOnly | QIODevice::Truncate));
    QCOMPARE(file.write(unsupported), unsupported.size());
    file.close();
    const auto unsupportedReview = presets.reviewWindowsTerminalMenu(url, profileMappings);
    QVERIFY(unsupportedReview.value(QStringLiteral("valid")).toBool());
    QVERIFY(!unsupportedReview.value(QStringLiteral("importable")).toBool());
    QVERIFY(!presets.importReviewedWindowsTerminalMenu(url, unsupportedReview.value(QStringLiteral("revision")).toString(), profileMappings));
    QCOMPARE(presets.importedWindowsTerminalMenu(), mappedTree);

    QVERIFY(presets.clearImportedWindowsTerminalMenu());
    QVERIFY(!presets.hasImportedWindowsTerminalMenu());
    QVERIFY(presets.importedWindowsTerminalMenu().isEmpty());
}

int main(int argc, char **argv)
{
    QTemporaryDir directory;

    if (!directory.isValid()) {
        return 1;
    }

    qputenv("XDG_CONFIG_HOME", QFile::encodeName(directory.filePath(QStringLiteral("config"))));
    qputenv("XDG_CONFIG_DIRS", QFile::encodeName(directory.filePath(QStringLiteral("system-config"))));
    qputenv("XDG_DATA_HOME", QFile::encodeName(directory.filePath(QStringLiteral("data"))));
    qputenv("XDG_DATA_DIRS", QFile::encodeName(directory.filePath(QStringLiteral("system-data"))));
    QGuiApplication app{argc, argv};
    TerminalPresetsTest test;

    return QTest::qExec(&test, argc, argv);
}

#include "terminalpresetstest.moc"
