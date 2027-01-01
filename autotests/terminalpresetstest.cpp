// SPDX-FileCopyrightText: 2026 Eike Hein <hein@kde.org>
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

#include "settings/TerminalPresets.h"
#include "settings/ConfigSync_p.h"
#include "settings/TerminalSettings.h"
#include "ProfileSync.h"

#include <KConfig>
#include <KConfigGroup>
#include <KSharedConfig>
#include <QByteArray>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFileInfo>
#include <QGuiApplication>
#include <QIODevice>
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

using namespace Kwi;

namespace {
void removeInteractionPolicies(QJsonObject &appearance)
{
    for (const auto &key : {QStringLiteral("showScrollbar"), QStringLiteral("autoHideScrollbar"), QStringLiteral("visualBell"),
                            QStringLiteral("boldFont"), QStringLiteral("boldBrightColors"), QStringLiteral("sixelScrollsRight"),
                            QStringLiteral("confirmMultilinePaste"), QStringLiteral("copyOnSelect"), QStringLiteral("requireCtrlForLinks"),
                            QStringLiteral("allowBracketedPaste"), QStringLiteral("allowTerminalClipboardWrites"),
                            QStringLiteral("allowTerminalClipboardReads"), QStringLiteral("allowTerminalPrimaryReads"),
                            QStringLiteral("confirmControlCodePaste"), QStringLiteral("confirmLargePaste")}) {
        appearance.remove(key);
    }
}
}

class TerminalPresetsTest : public QObject
{
    Q_OBJECT

public:
    using QObject::QObject;

private Q_SLOTS:
    void init();
    void presetPersistenceAndOwnership();
    void defersPresetDiscoveryUntilNeeded();
    void rejectsOversizedPresetFiles();
    void reviewedPortablePresets();
    void presetCursorAppearance();
    void presetScrollbackRetention();
    void presetApplicationTitlePolicy();
    void presetMouseReportingPolicy();
    void presetAlternateScrollPolicy();
    void presetTerminalInteractionPolicies();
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
    QVERIFY(presets.savePreset(QStringLiteral("Shell"), recipe));
    const auto saved = presets.preset(QStringLiteral("Shell"));
    QVERIFY(saved);
    TerminalSettings otherSettings;
    TerminalPresets reopened{&otherSettings};
    const auto loaded = reopened.preset(QStringLiteral("Shell"));
    QVERIFY(loaded);
    QCOMPARE(loaded->launch, recipe);
    QVERIFY(presets.setDefaultPreset(QStringLiteral("Shell")));
    TerminalSettings defaultSettings;
    TerminalPresets customDefault{&defaultSettings};
    QCOMPARE(customDefault.defaultPresetName(), QStringLiteral("Shell"));
    QVERIFY(customDefault.isLoaded());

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

// The built-in default stays available without scanning custom preset directories.
void TerminalPresetsTest::defersPresetDiscoveryUntilNeeded()
{
    TerminalSettings settings;
    TerminalPresets presets{&settings};
    QVERIFY(!presets.isLoaded());
    QCOMPARE(presets.defaultPresetName(), TerminalPresets::builtinPresetName());
    QVERIFY(!presets.isLoaded());

    const QString directory{QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation)
                            + QStringLiteral("/kwi/presets")};
    QVERIFY(!QFileInfo::exists(directory));
    QVERIFY(presets.names().contains(TerminalPresets::builtinPresetName()));
    QVERIFY(presets.isLoaded());

    QVERIFY(QDir{}.mkpath(directory));
    KConfig latePreset{directory + QStringLiteral("/late.preset"), KConfig::SimpleConfig};
    KConfigGroup general{&latePreset, QStringLiteral("General")};
    general.writeEntry("Format", QStringLiteral("KwiLaunchPreset"));
    general.writeEntry("Version", 1);
    general.writeEntry("Name", QStringLiteral("Late"));
    KConfigGroup launch{&latePreset, QStringLiteral("Launch")};
    launch.writeEntry("DirectoryMode", QStringLiteral("Current"));
    QVERIFY(Kwi::syncConfig(latePreset));
    QTRY_VERIFY_WITH_TIMEOUT(presets.names().contains(QStringLiteral("Late")), 5000);

    TerminalSettings lateSettings;
    TerminalPresets latePresets{&lateSettings};
    QVERIFY(!latePresets.isLoaded());
    const auto loaded = latePresets.preset(QStringLiteral("Late"));
    QVERIFY(loaded);
    QVERIFY(latePresets.isLoaded());
    QCOMPARE(loaded->name, QStringLiteral("Late"));

    KConfig watchedPreset{directory + QStringLiteral("/watched.preset"), KConfig::SimpleConfig};
    KConfigGroup watchedGeneral{&watchedPreset, QStringLiteral("General")};
    watchedGeneral.writeEntry("Format", QStringLiteral("KwiLaunchPreset"));
    watchedGeneral.writeEntry("Version", 1);
    watchedGeneral.writeEntry("Name", QStringLiteral("Watched"));
    KConfigGroup watchedLaunch{&watchedPreset, QStringLiteral("Launch")};
    watchedLaunch.writeEntry("DirectoryMode", QStringLiteral("Current"));
    QVERIFY(Kwi::syncConfig(watchedPreset));
    QTRY_VERIFY_WITH_TIMEOUT(presets.names().contains(QStringLiteral("Watched")), 5000);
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
        .directoryMode = LaunchSettings::DirectoryMode::Custom, .directory = QDir::tempPath(),
        .environment = {QStringLiteral("TOKEN=secret-value")}, .container = QStringLiteral("toolbox:dev"), .inheritContainerContext = true};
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
    QVERIFY(presets.importReviewedPreset(file, incoming.value(QStringLiteral("revision")).toString(), QStringLiteral("Safe shell"), false, false, false, false));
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
    QVERIFY(presets.importReviewedPreset(QUrl::fromLocalFile(original->path), legacy.value(QStringLiteral("revision")).toString(), QStringLiteral("Legacy safe"), true, false, false, false));
    QCOMPARE(presets.preset(QStringLiteral("Legacy safe"))->launch.command, recipe.command);
    QVERIFY(presets.preset(QStringLiteral("Legacy safe"))->launch.environment.isEmpty());
}

void TerminalPresetsTest::presetCursorAppearance()
{
    TerminalSettings settings;
    TerminalPresets presets{&settings};
    const LaunchSettings recipe{.command = {QStringLiteral("/bin/sh")}};
    QVERIFY(!presets.savePreset(QStringLiteral("Invalid style"), recipe, true, {}, {}, 0, -1, {}, {}, QStringLiteral("beam-cursor"), 1));
    QVERIFY(!presets.savePreset(QStringLiteral("Invalid blink"), recipe, true, {}, {}, 0, -1, {}, {}, {}, 2));
    QVERIFY(presets.savePreset(QStringLiteral("Cursor profile"), recipe, true, {}, {}, 0, -1, {}, {}, QStringLiteral("underline"), 1));
    const auto saved = presets.preset(QStringLiteral("Cursor profile"));
    QVERIFY(saved);
    QCOMPARE(saved->cursorStyle, QStringLiteral("underline"));
    QCOMPARE(saved->cursorBlinking, 1);

    TerminalSettings reopenedSettings;
    TerminalPresets reopened{&reopenedSettings};
    const auto loaded = reopened.preset(QStringLiteral("Cursor profile"));
    QVERIFY(loaded);
    QCOMPARE(loaded->cursorStyle, QStringLiteral("underline"));
    QCOMPARE(loaded->cursorBlinking, 1);

    const QByteArray portable = reopened.portablePreset(QStringLiteral("Cursor profile"), true, true, true, true);
    const auto document = QJsonDocument::fromJson(portable).object();
    QCOMPARE(document.value(QStringLiteral("version")).toInt(), 14);
    const auto review = reopened.reviewPortablePreset(portable);
    QVERIFY(review.value(QStringLiteral("valid")).toBool());
    QCOMPARE(review.value(QStringLiteral("cursorStyle")).toString(), QStringLiteral("underline"));
    QCOMPARE(review.value(QStringLiteral("cursorBlinking")).toInt(), 1);
    QVERIFY(reopened.importPortablePreset(portable, review.value(QStringLiteral("revision")).toString(),
                                          QStringLiteral("Imported cursor"), true, true, true, true));
    QCOMPARE(reopened.preset(QStringLiteral("Imported cursor"))->cursorStyle, QStringLiteral("underline"));
    QCOMPARE(reopened.preset(QStringLiteral("Imported cursor"))->cursorBlinking, 1);
    QVERIFY(reopened.importPortablePreset(portable, review.value(QStringLiteral("revision")).toString(),
                                          QStringLiteral("Application cursor"), true, true, true, false));
    QCOMPARE(reopened.preset(QStringLiteral("Application cursor"))->cursorStyle, QString{});
    QCOMPARE(reopened.preset(QStringLiteral("Application cursor"))->cursorBlinking, -1);

    auto legacy = document;
    legacy.insert(QStringLiteral("version"), 4);
    auto legacyAppearance = legacy.value(QStringLiteral("appearance")).toObject();
    legacyAppearance.remove(QStringLiteral("cursorStyle"));
    legacyAppearance.remove(QStringLiteral("cursorBlinking"));
    legacyAppearance.remove(QStringLiteral("scrollbackLines"));
    legacyAppearance.remove(QStringLiteral("applicationTitleChanges"));
    legacyAppearance.remove(QStringLiteral("titleReporting"));
    legacyAppearance.remove(QStringLiteral("mouseReporting"));
    legacyAppearance.remove(QStringLiteral("mouseWheelReporting"));
    legacyAppearance.remove(QStringLiteral("mouseClickReporting"));
    legacyAppearance.remove(QStringLiteral("mouseAlternateScreenOnly"));
    legacyAppearance.remove(QStringLiteral("alternateScroll"));
    legacyAppearance.remove(QStringLiteral("automaticAlternateScroll"));
    legacyAppearance.remove(QStringLiteral("restrictAlternateScrollToVertical"));
    legacyAppearance.remove(QStringLiteral("disableAlternateScreenDragAutoscroll"));
    removeInteractionPolicies(legacyAppearance);
    legacy.insert(QStringLiteral("appearance"), legacyAppearance);
    const auto legacyBytes = QJsonDocument(legacy).toJson(QJsonDocument::Compact);
    const auto legacyReview = reopened.reviewPortablePreset(legacyBytes);
    QVERIFY(legacyReview.value(QStringLiteral("valid")).toBool());
    QCOMPARE(legacyReview.value(QStringLiteral("cursorBlinking")).toInt(), -1);
    QVERIFY(reopened.importPortablePreset(legacyBytes, legacyReview.value(QStringLiteral("revision")).toString(),
                                          QStringLiteral("Legacy cursor"), true, true, true, true));
    QCOMPARE(reopened.preset(QStringLiteral("Legacy cursor"))->cursorStyle, QString{});
    QCOMPARE(reopened.preset(QStringLiteral("Legacy cursor"))->cursorBlinking, -1);

    auto remote = document;
    auto remoteAppearance = remote.value(QStringLiteral("appearance")).toObject();
    remoteAppearance.insert(QStringLiteral("cursorStyle"), QStringLiteral("beam"));
    remote.insert(QStringLiteral("appearance"), remoteAppearance);
    auto local = document;
    auto localAppearance = local.value(QStringLiteral("appearance")).toObject();
    localAppearance.insert(QStringLiteral("cursorBlinking"), 0);
    local.insert(QStringLiteral("appearance"), localAppearance);
    const auto merged = ProfileSync::merge(document, {remote, local});
    QVERIFY(merged.ok);
    const auto mergedAppearance = merged.document.value(QStringLiteral("appearance")).toObject();
    QCOMPARE(mergedAppearance.value(QStringLiteral("cursorStyle")).toString(), QStringLiteral("beam"));
    QCOMPARE(mergedAppearance.value(QStringLiteral("cursorBlinking")).toInt(), 0);
}

void TerminalPresetsTest::presetScrollbackRetention()
{
    TerminalSettings settings;
    TerminalPresets presets{&settings};
    const LaunchSettings recipe{.command = {QStringLiteral("/bin/sh")}};
    QVERIFY(!presets.savePreset(QStringLiteral("Too little history"), recipe, true, {}, {}, 0, -1, {}, {}, {}, -1, -3));
    QVERIFY(!presets.savePreset(QStringLiteral("Too much history"), recipe, true, {}, {}, 0, -1, {}, {}, {}, -1, 100001));

    QVERIFY(presets.savePreset(QStringLiteral("Long build"), recipe, true, {}, {}, 0, -1, {}, {}, {}, -1, 42000));
    QVERIFY(presets.savePreset(QStringLiteral("No history"), recipe, true, {}, {}, 0, -1, {}, {}, {}, -1, 0));
    QVERIFY(presets.savePreset(QStringLiteral("Unlimited history"), recipe, true, {}, {}, 0, -1, {}, {}, {}, -1, -1));
    QVERIFY(presets.savePreset(QStringLiteral("Maximum history"), recipe, true, {}, {}, 0, -1, {}, {}, {}, -1, 100000));
    QCOMPARE(presets.preset(QStringLiteral("No history"))->scrollbackLines, 0);
    QCOMPARE(presets.preset(QStringLiteral("Unlimited history"))->scrollbackLines, -1);
    QCOMPARE(presets.preset(QStringLiteral("Maximum history"))->scrollbackLines, 100000);
    const auto saved = presets.preset(QStringLiteral("Long build"));
    QVERIFY(saved);
    QCOMPARE(saved->scrollbackLines, 42000);
    const KConfig config{saved->path, KConfig::SimpleConfig};
    QCOMPARE(KConfigGroup(&config, QStringLiteral("General")).readEntry("Version", 0), 14);
    QCOMPARE(KConfigGroup(&config, QStringLiteral("Appearance")).readEntry("ScrollbackLines", -2), 42000);

    const QString legacyPath = QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation)
        + QStringLiteral("/kwi/presets/legacy-v5.preset");
    QVERIFY(QDir().mkpath(QFileInfo(legacyPath).absolutePath()));
    KConfig legacyConfig{legacyPath, KConfig::SimpleConfig};
    KConfigGroup legacyGeneral{&legacyConfig, QStringLiteral("General")};
    legacyGeneral.writeEntry("Format", QStringLiteral("KwiLaunchPreset"));
    legacyGeneral.writeEntry("Version", 5);
    legacyGeneral.writeEntry("Name", QStringLiteral("Legacy local"));
    QVERIFY(Kwi::syncConfig(legacyConfig));
    presets.refresh();
    QCOMPARE(presets.preset(QStringLiteral("Legacy local"))->scrollbackLines, -2);

    TerminalSettings reopenedSettings;
    TerminalPresets reopened{&reopenedSettings};
    QCOMPARE(reopened.preset(QStringLiteral("Long build"))->scrollbackLines, 42000);
    const QByteArray portable = reopened.portablePreset(QStringLiteral("Long build"), true, true, true, true);
    const auto document = QJsonDocument::fromJson(portable).object();
    QCOMPARE(document.value(QStringLiteral("version")).toInt(), 14);
    const auto review = reopened.reviewPortablePreset(portable);
    QVERIFY(review.value(QStringLiteral("valid")).toBool());
    QCOMPARE(review.value(QStringLiteral("scrollbackLines")).toInt(), 42000);
    auto invalid = document;
    auto invalidAppearance = invalid.value(QStringLiteral("appearance")).toObject();
    invalidAppearance.insert(QStringLiteral("scrollbackLines"), -3);
    invalid.insert(QStringLiteral("appearance"), invalidAppearance);
    QVERIFY(!reopened.reviewPortablePreset(QJsonDocument(invalid).toJson(QJsonDocument::Compact)).value(QStringLiteral("valid")).toBool());
    QVERIFY(reopened.importPortablePreset(portable, review.value(QStringLiteral("revision")).toString(),
                                          QStringLiteral("Imported long build"), true, true, true, true));
    QCOMPARE(reopened.preset(QStringLiteral("Imported long build"))->scrollbackLines, 42000);
    QVERIFY(reopened.importPortablePreset(portable, review.value(QStringLiteral("revision")).toString(),
                                          QStringLiteral("Inherited history"), true, true, true, false));
    QCOMPARE(reopened.preset(QStringLiteral("Inherited history"))->scrollbackLines, -2);

    auto legacy = document;
    legacy.insert(QStringLiteral("version"), 5);
    auto legacyAppearance = legacy.value(QStringLiteral("appearance")).toObject();
    legacyAppearance.remove(QStringLiteral("scrollbackLines"));
    legacyAppearance.remove(QStringLiteral("applicationTitleChanges"));
    legacyAppearance.remove(QStringLiteral("titleReporting"));
    legacyAppearance.remove(QStringLiteral("mouseReporting"));
    legacyAppearance.remove(QStringLiteral("mouseWheelReporting"));
    legacyAppearance.remove(QStringLiteral("mouseClickReporting"));
    legacyAppearance.remove(QStringLiteral("mouseAlternateScreenOnly"));
    legacyAppearance.remove(QStringLiteral("alternateScroll"));
    legacyAppearance.remove(QStringLiteral("automaticAlternateScroll"));
    legacyAppearance.remove(QStringLiteral("restrictAlternateScrollToVertical"));
    legacyAppearance.remove(QStringLiteral("disableAlternateScreenDragAutoscroll"));
    removeInteractionPolicies(legacyAppearance);
    legacy.insert(QStringLiteral("appearance"), legacyAppearance);
    const auto legacyBytes = QJsonDocument(legacy).toJson(QJsonDocument::Compact);
    const auto legacyReview = reopened.reviewPortablePreset(legacyBytes);
    QVERIFY(legacyReview.value(QStringLiteral("valid")).toBool());
    QCOMPARE(legacyReview.value(QStringLiteral("scrollbackLines")).toInt(), -2);

    auto remote = document;
    auto remoteAppearance = remote.value(QStringLiteral("appearance")).toObject();
    remoteAppearance.insert(QStringLiteral("scrollbackLines"), 9000);
    remote.insert(QStringLiteral("appearance"), remoteAppearance);
    auto local = document;
    auto localAppearance = local.value(QStringLiteral("appearance")).toObject();
    localAppearance.insert(QStringLiteral("cursorBlinking"), 0);
    local.insert(QStringLiteral("appearance"), localAppearance);
    const auto merged = ProfileSync::merge(document, {remote, local});
    QVERIFY(merged.ok);
    const auto mergedAppearance = merged.document.value(QStringLiteral("appearance")).toObject();
    QCOMPARE(mergedAppearance.value(QStringLiteral("scrollbackLines")).toInt(), 9000);
    QCOMPARE(mergedAppearance.value(QStringLiteral("cursorBlinking")).toInt(), 0);
}

void TerminalPresetsTest::presetApplicationTitlePolicy()
{
    TerminalSettings settings;
    TerminalPresets presets{&settings};
    const LaunchSettings recipe{.command = {QStringLiteral("/bin/sh")}};
    QVERIFY(!presets.savePreset(QStringLiteral("Invalid title mode"), recipe, true, {}, {}, 0, -1, {}, {}, {}, -1, -2, -2));
    QVERIFY(!presets.savePreset(QStringLiteral("Invalid title mode"), recipe, true, {}, {}, 0, -1, {}, {}, {}, -1, -2, 2));
    QVERIFY(!presets.savePreset(QStringLiteral("Invalid reporting mode"), recipe, true, {}, {}, 0, -1, {}, {}, {}, -1, -2, 0, 2));
    QVERIFY(presets.savePreset(QStringLiteral("Quiet title"), recipe, true, {}, {}, 0, -1, {}, {}, {}, -1, -2, 0, 1));
    const auto saved = presets.preset(QStringLiteral("Quiet title"));
    QVERIFY(saved);
    QCOMPARE(saved->applicationTitleChanges, 0);
    QCOMPARE(saved->titleReporting, 1);
    const KConfig local{saved->path, KConfig::SimpleConfig};
    QCOMPARE(KConfigGroup(&local, QStringLiteral("General")).readEntry("Version", 0), 14);
    QCOMPARE(KConfigGroup(&local, QStringLiteral("Appearance")).readEntry("ApplicationTitleChanges", -1), 0);
    QCOMPARE(KConfigGroup(&local, QStringLiteral("Appearance")).readEntry("TitleReporting", -1), 1);

    const QString legacyPath = QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation)
        + QStringLiteral("/kwi/presets/legacy-title-v6.preset");
    QVERIFY(QDir().mkpath(QFileInfo(legacyPath).absolutePath()));
    KConfig legacyConfig{legacyPath, KConfig::SimpleConfig};
    KConfigGroup legacyGeneral{&legacyConfig, QStringLiteral("General")};
    legacyGeneral.writeEntry("Format", QStringLiteral("KwiLaunchPreset"));
    legacyGeneral.writeEntry("Version", 6);
    legacyGeneral.writeEntry("Name", QStringLiteral("Legacy title v6"));
    QVERIFY(Kwi::syncConfig(legacyConfig));
    presets.refresh();
    QCOMPARE(presets.preset(QStringLiteral("Legacy title v6"))->applicationTitleChanges, -1);
    QCOMPARE(presets.preset(QStringLiteral("Legacy title v6"))->titleReporting, -1);

    TerminalSettings reopenedSettings;
    TerminalPresets reopened{&reopenedSettings};
    const QByteArray portable = reopened.portablePreset(QStringLiteral("Quiet title"), true, true, true, true);
    const auto document = QJsonDocument::fromJson(portable).object();
    QCOMPARE(document.value(QStringLiteral("version")).toInt(), 14);
    const auto review = reopened.reviewPortablePreset(portable);
    QVERIFY(review.value(QStringLiteral("valid")).toBool());
    QCOMPARE(review.value(QStringLiteral("applicationTitleChanges")).toInt(), 0);
    QCOMPARE(review.value(QStringLiteral("titleReporting")).toInt(), 1);
    QVERIFY(reopened.importPortablePreset(portable, review.value(QStringLiteral("revision")).toString(),
                                          QStringLiteral("Imported title policy"), true, true, true, true));
    QCOMPARE(reopened.preset(QStringLiteral("Imported title policy"))->applicationTitleChanges, 0);
    QCOMPARE(reopened.preset(QStringLiteral("Imported title policy"))->titleReporting, 1);
    QVERIFY(reopened.importPortablePreset(portable, review.value(QStringLiteral("revision")).toString(),
                                          QStringLiteral("Inherited title policy"), true, true, true, false));
    QCOMPARE(reopened.preset(QStringLiteral("Inherited title policy"))->applicationTitleChanges, -1);
    QCOMPARE(reopened.preset(QStringLiteral("Inherited title policy"))->titleReporting, -1);

    auto legacy = document;
    legacy.insert(QStringLiteral("version"), 6);
    auto legacyAppearance = legacy.value(QStringLiteral("appearance")).toObject();
    legacyAppearance.remove(QStringLiteral("applicationTitleChanges"));
    legacyAppearance.remove(QStringLiteral("titleReporting"));
    legacyAppearance.remove(QStringLiteral("mouseReporting"));
    legacyAppearance.remove(QStringLiteral("mouseWheelReporting"));
    legacyAppearance.remove(QStringLiteral("mouseClickReporting"));
    legacyAppearance.remove(QStringLiteral("mouseAlternateScreenOnly"));
    legacyAppearance.remove(QStringLiteral("alternateScroll"));
    legacyAppearance.remove(QStringLiteral("automaticAlternateScroll"));
    legacyAppearance.remove(QStringLiteral("restrictAlternateScrollToVertical"));
    legacyAppearance.remove(QStringLiteral("disableAlternateScreenDragAutoscroll"));
    removeInteractionPolicies(legacyAppearance);
    legacy.insert(QStringLiteral("appearance"), legacyAppearance);
    const auto legacyReview = reopened.reviewPortablePreset(QJsonDocument(legacy).toJson(QJsonDocument::Compact));
    QVERIFY(legacyReview.value(QStringLiteral("valid")).toBool());
    QCOMPARE(legacyReview.value(QStringLiteral("applicationTitleChanges")).toInt(), -1);
    QCOMPARE(legacyReview.value(QStringLiteral("titleReporting")).toInt(), -1);

    auto legacyV7 = document;
    legacyV7.insert(QStringLiteral("version"), 7);
    auto legacyV7Appearance = legacyV7.value(QStringLiteral("appearance")).toObject();
    legacyV7Appearance.remove(QStringLiteral("titleReporting"));
    legacyV7Appearance.remove(QStringLiteral("mouseReporting"));
    legacyV7Appearance.remove(QStringLiteral("mouseWheelReporting"));
    legacyV7Appearance.remove(QStringLiteral("mouseClickReporting"));
    legacyV7Appearance.remove(QStringLiteral("mouseAlternateScreenOnly"));
    legacyV7Appearance.remove(QStringLiteral("alternateScroll"));
    legacyV7Appearance.remove(QStringLiteral("automaticAlternateScroll"));
    legacyV7Appearance.remove(QStringLiteral("restrictAlternateScrollToVertical"));
    legacyV7Appearance.remove(QStringLiteral("disableAlternateScreenDragAutoscroll"));
    removeInteractionPolicies(legacyV7Appearance);
    legacyV7.insert(QStringLiteral("appearance"), legacyV7Appearance);
    const auto legacyV7Review = reopened.reviewPortablePreset(QJsonDocument(legacyV7).toJson(QJsonDocument::Compact));
    QVERIFY(legacyV7Review.value(QStringLiteral("valid")).toBool());
    QCOMPARE(legacyV7Review.value(QStringLiteral("applicationTitleChanges")).toInt(), 0);
    QCOMPARE(legacyV7Review.value(QStringLiteral("titleReporting")).toInt(), -1);
    const auto legacyV7Merge = ProfileSync::merge(legacyV7, {legacyV7});
    QVERIFY(legacyV7Merge.ok);
    QCOMPARE(legacyV7Merge.document.value(QStringLiteral("version")).toInt(), 14);
    QCOMPARE(legacyV7Merge.document.value(QStringLiteral("appearance")).toObject().value(QStringLiteral("titleReporting")).toInt(), -1);

    auto invalid = document;
    auto invalidAppearance = invalid.value(QStringLiteral("appearance")).toObject();
    invalidAppearance.insert(QStringLiteral("applicationTitleChanges"), 2);
    invalid.insert(QStringLiteral("appearance"), invalidAppearance);
    QVERIFY(!reopened.reviewPortablePreset(QJsonDocument(invalid).toJson(QJsonDocument::Compact)).value(QStringLiteral("valid")).toBool());

    auto remote = document;
    auto remoteAppearance = remote.value(QStringLiteral("appearance")).toObject();
    remoteAppearance.insert(QStringLiteral("applicationTitleChanges"), 1);
    remote.insert(QStringLiteral("appearance"), remoteAppearance);
    auto localDocument = document;
    auto localAppearance = localDocument.value(QStringLiteral("appearance")).toObject();
    localAppearance.insert(QStringLiteral("scrollbackLines"), 12000);
    localDocument.insert(QStringLiteral("appearance"), localAppearance);
    const auto merged = ProfileSync::merge(document, {remote, localDocument});
    QVERIFY(merged.ok);
    const auto mergedAppearance = merged.document.value(QStringLiteral("appearance")).toObject();
    QCOMPARE(mergedAppearance.value(QStringLiteral("applicationTitleChanges")).toInt(), 1);
    QCOMPARE(mergedAppearance.value(QStringLiteral("scrollbackLines")).toInt(), 12000);

    auto remoteReporting = document;
    auto remoteReportingAppearance = remoteReporting.value(QStringLiteral("appearance")).toObject();
    remoteReportingAppearance.insert(QStringLiteral("titleReporting"), 0);
    remoteReporting.insert(QStringLiteral("appearance"), remoteReportingAppearance);
    auto localTitleChanges = document;
    auto localTitleChangesAppearance = localTitleChanges.value(QStringLiteral("appearance")).toObject();
    localTitleChangesAppearance.insert(QStringLiteral("applicationTitleChanges"), 1);
    localTitleChanges.insert(QStringLiteral("appearance"), localTitleChangesAppearance);
    const auto independentMerge = ProfileSync::merge(document, {remoteReporting, localTitleChanges});
    QVERIFY(independentMerge.ok);
    const auto independentAppearance = independentMerge.document.value(QStringLiteral("appearance")).toObject();
    QCOMPARE(independentAppearance.value(QStringLiteral("titleReporting")).toInt(), 0);
    QCOMPARE(independentAppearance.value(QStringLiteral("applicationTitleChanges")).toInt(), 1);

    auto invalidReporting = document;
    auto invalidReportingAppearance = invalidReporting.value(QStringLiteral("appearance")).toObject();
    invalidReportingAppearance.insert(QStringLiteral("titleReporting"), 3);
    invalidReporting.insert(QStringLiteral("appearance"), invalidReportingAppearance);
    QVERIFY(!reopened.reviewPortablePreset(QJsonDocument(invalidReporting).toJson(QJsonDocument::Compact))
                 .value(QStringLiteral("valid")).toBool());
}

void TerminalPresetsTest::presetMouseReportingPolicy()
{
    TerminalSettings settings;
    TerminalPresets presets{&settings};
    const LaunchSettings recipe{.command = {QStringLiteral("/bin/sh")}};
    QVERIFY(!presets.savePreset(QStringLiteral("Invalid mouse policy"), recipe, true, {}, {}, 0, -1, {}, {}, {}, -1, -2, -1, -1,
                                2, 0, 0, 0));
    QVERIFY(!presets.savePreset(QStringLiteral("Invalid mouse wheel policy"), recipe, true, {}, {}, 0, -1, {}, {}, {}, -1, -2, -1, -1,
                                0, -2, 0, 0));
    QVERIFY(!presets.savePreset(QStringLiteral("Invalid mouse clicks policy"), recipe, true, {}, {}, 0, -1, {}, {}, {}, -1, -2, -1, -1,
                                0, 0, -2, 0));
    QVERIFY(!presets.savePreset(QStringLiteral("Invalid alternate screen policy"), recipe, true, {}, {}, 0, -1, {}, {}, {}, -1, -2, -1, -1,
                                0, 0, 0, 2));

    QVERIFY(presets.savePreset(QStringLiteral("Mouse profile"), recipe, true, {}, {}, 0, -1, {}, {}, {}, -1, -2, -1, -1,
                                0, 1, 0, 1, 0, 1, 0, 1));
    const auto saved = presets.preset(QStringLiteral("Mouse profile"));
    QVERIFY(saved);
    QCOMPARE(saved->mouseReporting, 0);
    QCOMPARE(saved->mouseWheelReporting, 1);
    QCOMPARE(saved->mouseClickReporting, 0);
    QCOMPARE(saved->mouseAlternateScreenOnly, 1);
    QCOMPARE(saved->alternateScroll, 0);
    QCOMPARE(saved->automaticAlternateScroll, 1);
    QCOMPARE(saved->restrictAlternateScrollToVertical, 0);
    QCOMPARE(saved->disableAlternateScreenDragAutoscroll, 1);
    const KConfig local{saved->path, KConfig::SimpleConfig};
    QCOMPARE(KConfigGroup(&local, QStringLiteral("General")).readEntry("Version", 0), 14);
    const auto appearance = KConfigGroup(&local, QStringLiteral("Appearance"));
    QCOMPARE(appearance.readEntry("MouseReporting", -1), 0);
    QCOMPARE(appearance.readEntry("MouseWheelReporting", -1), 1);
    QCOMPARE(appearance.readEntry("MouseClickReporting", -1), 0);
    QCOMPARE(appearance.readEntry("MouseAlternateScreenOnly", -1), 1);
    QCOMPARE(appearance.readEntry("AlternateScroll", -1), 0);
    QCOMPARE(appearance.readEntry("AutomaticAlternateScroll", -1), 1);
    QCOMPARE(appearance.readEntry("RestrictAlternateScrollToVertical", -1), 0);
    QCOMPARE(appearance.readEntry("DisableAlternateScreenDragAutoscroll", -1), 1);

    TerminalSettings reopenedSettings;
    TerminalPresets reopened{&reopenedSettings};
    const QByteArray portable = reopened.portablePreset(QStringLiteral("Mouse profile"), true, true, true, true);
    const auto document = QJsonDocument::fromJson(portable).object();
    QCOMPARE(document.value(QStringLiteral("version")).toInt(), 14);
    const auto review = reopened.reviewPortablePreset(portable);
    QVERIFY(review.value(QStringLiteral("valid")).toBool());
    QCOMPARE(review.value(QStringLiteral("mouseReporting")).toInt(), 0);
    QCOMPARE(review.value(QStringLiteral("mouseWheelReporting")).toInt(), 1);
    QCOMPARE(review.value(QStringLiteral("mouseClickReporting")).toInt(), 0);
    QCOMPARE(review.value(QStringLiteral("mouseAlternateScreenOnly")).toInt(), 1);
    QCOMPARE(review.value(QStringLiteral("alternateScroll")).toInt(), 0);
    QCOMPARE(review.value(QStringLiteral("automaticAlternateScroll")).toInt(), 1);
    QCOMPARE(review.value(QStringLiteral("restrictAlternateScrollToVertical")).toInt(), 0);
    QCOMPARE(review.value(QStringLiteral("disableAlternateScreenDragAutoscroll")).toInt(), 1);
    QVERIFY(reopened.importPortablePreset(portable, review.value(QStringLiteral("revision")).toString(),
                                          QStringLiteral("Imported mouse profile"), true, true, true, true));
    const auto imported = reopened.preset(QStringLiteral("Imported mouse profile"));
    QVERIFY(imported);
    QCOMPARE(imported->mouseReporting, 0);
    QCOMPARE(imported->mouseWheelReporting, 1);
    QCOMPARE(imported->mouseClickReporting, 0);
    QCOMPARE(imported->mouseAlternateScreenOnly, 1);
    QCOMPARE(imported->alternateScroll, 0);
    QCOMPARE(imported->automaticAlternateScroll, 1);
    QCOMPARE(imported->restrictAlternateScrollToVertical, 0);
    QCOMPARE(imported->disableAlternateScreenDragAutoscroll, 1);
    QVERIFY(reopened.importPortablePreset(portable, review.value(QStringLiteral("revision")).toString(),
                                          QStringLiteral("Inherited mouse profile"), true, true, true, false));
    const auto inherited = reopened.preset(QStringLiteral("Inherited mouse profile"));
    QVERIFY(inherited);
    QCOMPARE(inherited->mouseReporting, -1);
    QCOMPARE(inherited->mouseWheelReporting, -1);
    QCOMPARE(inherited->mouseClickReporting, -1);
    QCOMPARE(inherited->mouseAlternateScreenOnly, -1);
    QCOMPARE(inherited->alternateScroll, -1);
    QCOMPARE(inherited->automaticAlternateScroll, -1);
    QCOMPARE(inherited->restrictAlternateScrollToVertical, -1);
    QCOMPARE(inherited->disableAlternateScreenDragAutoscroll, -1);

    auto legacyV8 = document;
    legacyV8.insert(QStringLiteral("version"), 8);
    auto legacyAppearance = legacyV8.value(QStringLiteral("appearance")).toObject();
    legacyAppearance.remove(QStringLiteral("mouseReporting"));
    legacyAppearance.remove(QStringLiteral("mouseWheelReporting"));
    legacyAppearance.remove(QStringLiteral("mouseClickReporting"));
    legacyAppearance.remove(QStringLiteral("mouseAlternateScreenOnly"));
    legacyAppearance.remove(QStringLiteral("alternateScroll"));
    legacyAppearance.remove(QStringLiteral("automaticAlternateScroll"));
    legacyAppearance.remove(QStringLiteral("restrictAlternateScrollToVertical"));
    legacyAppearance.remove(QStringLiteral("disableAlternateScreenDragAutoscroll"));
    removeInteractionPolicies(legacyAppearance);
    legacyV8.insert(QStringLiteral("appearance"), legacyAppearance);
    const auto legacyReview = reopened.reviewPortablePreset(QJsonDocument(legacyV8).toJson(QJsonDocument::Compact));
    QVERIFY(legacyReview.value(QStringLiteral("valid")).toBool());
    QCOMPARE(legacyReview.value(QStringLiteral("mouseReporting")).toInt(), -1);
    QCOMPARE(legacyReview.value(QStringLiteral("mouseWheelReporting")).toInt(), -1);
    QCOMPARE(legacyReview.value(QStringLiteral("mouseClickReporting")).toInt(), -1);
    QCOMPARE(legacyReview.value(QStringLiteral("mouseAlternateScreenOnly")).toInt(), -1);
    const auto legacyMerge = ProfileSync::merge(legacyV8, {legacyV8});
    QVERIFY(legacyMerge.ok);
    QCOMPARE(legacyMerge.document.value(QStringLiteral("version")).toInt(), 14);

    auto wheelChange = document;
    auto wheelAppearance = wheelChange.value(QStringLiteral("appearance")).toObject();
    wheelAppearance.insert(QStringLiteral("mouseWheelReporting"), 0);
    wheelChange.insert(QStringLiteral("appearance"), wheelAppearance);
    auto clickChange = document;
    auto clickAppearance = clickChange.value(QStringLiteral("appearance")).toObject();
    clickAppearance.insert(QStringLiteral("mouseClickReporting"), 1);
    clickChange.insert(QStringLiteral("appearance"), clickAppearance);
    const auto merged = ProfileSync::merge(document, {wheelChange, clickChange});
    QVERIFY(merged.ok);
    const auto mergedAppearance = merged.document.value(QStringLiteral("appearance")).toObject();
    QCOMPARE(mergedAppearance.value(QStringLiteral("mouseWheelReporting")).toInt(), 0);
    QCOMPARE(mergedAppearance.value(QStringLiteral("mouseClickReporting")).toInt(), 1);

    for (const auto &key : {QStringLiteral("mouseReporting"), QStringLiteral("mouseWheelReporting"),
                            QStringLiteral("mouseClickReporting"), QStringLiteral("mouseAlternateScreenOnly"),
                            QStringLiteral("alternateScroll"), QStringLiteral("automaticAlternateScroll"),
                            QStringLiteral("restrictAlternateScrollToVertical"), QStringLiteral("disableAlternateScreenDragAutoscroll")}) {
        auto invalid = document;
        auto invalidAppearance = invalid.value(QStringLiteral("appearance")).toObject();
        invalidAppearance.insert(key, 2);
        invalid.insert(QStringLiteral("appearance"), invalidAppearance);
        QVERIFY(!reopened.reviewPortablePreset(QJsonDocument(invalid).toJson(QJsonDocument::Compact))
                     .value(QStringLiteral("valid")).toBool());
        QVERIFY(!ProfileSync::merge(invalid, {invalid}).ok);
    }
}

void TerminalPresetsTest::presetAlternateScrollPolicy()
{
    TerminalSettings settings;
    TerminalPresets presets{&settings};
    const LaunchSettings recipe{.command = {QStringLiteral("/bin/sh")}};
    QVERIFY(!presets.savePreset(QStringLiteral("Invalid auto alternate scroll"), recipe, true, {}, {}, 0, -1, {}, {}, {}, -1, -2,
                                -1, -1, -1, -1, -1, -1, -1, 2));
    QVERIFY(!presets.savePreset(QStringLiteral("Invalid horizontal alternate scroll"), recipe, true, {}, {}, 0, -1, {}, {}, {}, -1, -2,
                                -1, -1, -1, -1, -1, -1, -1, 0, 2));

    const QString name = QStringLiteral("Scroll policy");
    QVERIFY(presets.savePreset(name, recipe, true, {}, {}, 0, -1, {}, {}, {}, -1, -2, -1, -1,
                               -1, -1, -1, -1, -1, 0, 1, 0, 1));
    const auto saved = presets.preset(name);
    QVERIFY(saved);
    QCOMPARE(saved->alternateScroll, 0);
    QCOMPARE(saved->automaticAlternateScroll, 1);
    QCOMPARE(saved->restrictAlternateScrollToVertical, 0);
    QCOMPARE(saved->disableAlternateScreenDragAutoscroll, 1);

    const auto document = QJsonDocument::fromJson(presets.portablePreset(name, true, true, true, true)).object();
    const auto merged = ProfileSync::merge(document, [&] {
        auto vertical = document;
        auto verticalAppearance = vertical.value(QStringLiteral("appearance")).toObject();
        verticalAppearance.insert(QStringLiteral("restrictAlternateScrollToVertical"), 1);
        vertical.insert(QStringLiteral("appearance"), verticalAppearance);
        auto drag = document;
        auto dragAppearance = drag.value(QStringLiteral("appearance")).toObject();
        dragAppearance.insert(QStringLiteral("disableAlternateScreenDragAutoscroll"), 0);
        drag.insert(QStringLiteral("appearance"), dragAppearance);
        return QList<QJsonObject>{vertical, drag};
    }());
    QVERIFY(merged.ok);
    const auto mergedAppearance = merged.document.value(QStringLiteral("appearance")).toObject();
    QCOMPARE(mergedAppearance.value(QStringLiteral("restrictAlternateScrollToVertical")).toInt(), 1);
    QCOMPARE(mergedAppearance.value(QStringLiteral("disableAlternateScreenDragAutoscroll")).toInt(), 0);

    auto legacy = document;
    legacy.insert(QStringLiteral("version"), 9);
    auto legacyAppearance = legacy.value(QStringLiteral("appearance")).toObject();
    legacyAppearance.remove(QStringLiteral("alternateScroll"));
    legacyAppearance.remove(QStringLiteral("automaticAlternateScroll"));
    legacyAppearance.remove(QStringLiteral("restrictAlternateScrollToVertical"));
    legacyAppearance.remove(QStringLiteral("disableAlternateScreenDragAutoscroll"));
    removeInteractionPolicies(legacyAppearance);
    legacy.insert(QStringLiteral("appearance"), legacyAppearance);
    const auto legacyReview = presets.reviewPortablePreset(QJsonDocument(legacy).toJson(QJsonDocument::Compact));
    QVERIFY(legacyReview.value(QStringLiteral("valid")).toBool());
    QCOMPARE(legacyReview.value(QStringLiteral("automaticAlternateScroll")).toInt(), -1);
}

void TerminalPresetsTest::presetTerminalInteractionPolicies()
{
    TerminalSettings settings;
    TerminalPresets presets{&settings};
    const LaunchSettings recipe{.command = {QStringLiteral("/bin/sh")}};
    const TerminalPresetInteraction policies{1, 0, 1, 0, 1, 0, 1, 0, 1, 0, 1, 1, 0, 1, 0};
    QVERIFY(!presets.savePreset(QStringLiteral("Invalid interaction"), recipe, true, {}, {}, 0, -1, {}, {}, {}, -1, -2,
                                -1, -1, -1, -1, -1, -1, -1, -1, -1, -1,
                                TerminalPresetInteraction{2, -1, -1, -1, -1, -1, -1, -1, -1}));
    const QString name = QStringLiteral("Interaction profile");
    QVERIFY(presets.savePreset(name, recipe, true, {}, {}, 0, -1, {}, {}, {}, -1, -2,
                               -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, policies));
    const auto saved = presets.preset(name);
    QVERIFY(saved);
    QCOMPARE(saved->interaction.showScrollbar, 1);
    QCOMPARE(saved->interaction.autoHideScrollbar, 0);
    QCOMPARE(saved->interaction.visualBell, 1);
    QCOMPARE(saved->interaction.boldFont, 0);
    QCOMPARE(saved->interaction.boldBrightColors, 1);
    QCOMPARE(saved->interaction.sixelScrollsRight, 0);
    QCOMPARE(saved->interaction.confirmMultilinePaste, 1);
    QCOMPARE(saved->interaction.copyOnSelect, 0);
    QCOMPARE(saved->interaction.requireCtrlForLinks, 1);
    QCOMPARE(saved->interaction.allowBracketedPaste, 0);
    QCOMPARE(saved->interaction.allowTerminalClipboardWrites, 1);
    QCOMPARE(saved->interaction.allowTerminalClipboardReads, 1);
    QCOMPARE(saved->interaction.allowTerminalPrimaryReads, 0);
    QCOMPARE(saved->interaction.confirmControlCodePaste, 1);
    QCOMPARE(saved->interaction.confirmLargePaste, 0);
    const KConfig local{saved->path, KConfig::SimpleConfig};
    QCOMPARE(KConfigGroup(&local, QStringLiteral("General")).readEntry("Version", 0), 14);
    const KConfigGroup appearance{&local, QStringLiteral("Appearance")};
    QCOMPARE(appearance.readEntry("ShowScrollbar", -1), 1);
    QCOMPARE(appearance.readEntry("AutoHideScrollbar", -1), 0);
    QCOMPARE(appearance.readEntry("VisualBell", -1), 1);
    QCOMPARE(appearance.readEntry("BoldFont", -1), 0);
    QCOMPARE(appearance.readEntry("BoldBrightColors", -1), 1);
    QCOMPARE(appearance.readEntry("SixelScrollsRight", -1), 0);
    QCOMPARE(appearance.readEntry("ConfirmMultilinePaste", -1), 1);
    QCOMPARE(appearance.readEntry("CopyOnSelect", -1), 0);
    QCOMPARE(appearance.readEntry("RequireCtrlForLinks", -1), 1);
    QCOMPARE(appearance.readEntry("AllowBracketedPaste", -1), 0);
    QCOMPARE(appearance.readEntry("AllowTerminalClipboardWrites", -1), 1);
    QCOMPARE(appearance.readEntry("AllowTerminalClipboardReads", -1), 1);
    QCOMPARE(appearance.readEntry("AllowTerminalPrimaryReads", -1), 0);
    QCOMPARE(appearance.readEntry("ConfirmControlCodePaste", -1), 1);
    QCOMPARE(appearance.readEntry("ConfirmLargePaste", -1), 0);

    TerminalSettings reopenedSettings;
    TerminalPresets reopened{&reopenedSettings};
    const auto persisted = reopened.preset(name);
    QVERIFY(persisted);
    QCOMPARE(persisted->interaction.showScrollbar, 1);
    QCOMPARE(persisted->interaction.autoHideScrollbar, 0);
    QCOMPARE(persisted->interaction.visualBell, 1);
    QCOMPARE(persisted->interaction.boldFont, 0);
    QCOMPARE(persisted->interaction.boldBrightColors, 1);
    QCOMPARE(persisted->interaction.sixelScrollsRight, 0);
    QCOMPARE(persisted->interaction.confirmMultilinePaste, 1);
    QCOMPARE(persisted->interaction.copyOnSelect, 0);
    QCOMPARE(persisted->interaction.requireCtrlForLinks, 1);
    QCOMPARE(persisted->interaction.allowBracketedPaste, 0);
    QCOMPARE(persisted->interaction.allowTerminalClipboardWrites, 1);
    QCOMPARE(persisted->interaction.allowTerminalClipboardReads, 1);
    QCOMPARE(persisted->interaction.allowTerminalPrimaryReads, 0);
    QCOMPARE(persisted->interaction.confirmControlCodePaste, 1);
    QCOMPARE(persisted->interaction.confirmLargePaste, 0);

    const auto document = QJsonDocument::fromJson(reopened.portablePreset(name, true, true, true, true)).object();
    QCOMPARE(document.value(QStringLiteral("version")).toInt(), 14);
    const auto jsonAppearance = document.value(QStringLiteral("appearance")).toObject();
    QCOMPARE(jsonAppearance.size(), 34);
    QCOMPARE(jsonAppearance.value(QStringLiteral("showScrollbar")).toInt(), 1);
    QCOMPARE(jsonAppearance.value(QStringLiteral("autoHideScrollbar")).toInt(), 0);
    QCOMPARE(jsonAppearance.value(QStringLiteral("visualBell")).toInt(), 1);
    QCOMPARE(jsonAppearance.value(QStringLiteral("boldFont")).toInt(), 0);
    QCOMPARE(jsonAppearance.value(QStringLiteral("boldBrightColors")).toInt(), 1);
    QCOMPARE(jsonAppearance.value(QStringLiteral("sixelScrollsRight")).toInt(), 0);
    QCOMPARE(jsonAppearance.value(QStringLiteral("confirmMultilinePaste")).toInt(), 1);
    QCOMPARE(jsonAppearance.value(QStringLiteral("copyOnSelect")).toInt(), 0);
    QCOMPARE(jsonAppearance.value(QStringLiteral("requireCtrlForLinks")).toInt(), 1);
    QCOMPARE(jsonAppearance.value(QStringLiteral("allowBracketedPaste")).toInt(), 0);
    QCOMPARE(jsonAppearance.value(QStringLiteral("allowTerminalClipboardWrites")).toInt(), 1);
    QCOMPARE(jsonAppearance.value(QStringLiteral("allowTerminalClipboardReads")).toInt(), 1);
    QCOMPARE(jsonAppearance.value(QStringLiteral("allowTerminalPrimaryReads")).toInt(), 0);
    QCOMPARE(jsonAppearance.value(QStringLiteral("confirmControlCodePaste")).toInt(), 1);
    QCOMPARE(jsonAppearance.value(QStringLiteral("confirmLargePaste")).toInt(), 0);
    const auto review = reopened.reviewPortablePreset(QJsonDocument(document).toJson(QJsonDocument::Compact));
    QVERIFY(review.value(QStringLiteral("valid")).toBool());
    auto legacyV11 = document;
    legacyV11.insert(QStringLiteral("version"), 11);
    auto legacyV11Appearance = legacyV11.value(QStringLiteral("appearance")).toObject();
    legacyV11Appearance.remove(QStringLiteral("allowBracketedPaste"));
    legacyV11Appearance.remove(QStringLiteral("allowTerminalClipboardWrites"));
    legacyV11Appearance.remove(QStringLiteral("allowTerminalClipboardReads"));
    legacyV11Appearance.remove(QStringLiteral("allowTerminalPrimaryReads"));
    legacyV11Appearance.remove(QStringLiteral("confirmControlCodePaste"));
    legacyV11Appearance.remove(QStringLiteral("confirmLargePaste"));
    legacyV11.insert(QStringLiteral("appearance"), legacyV11Appearance);
    const auto legacyV11Review = reopened.reviewPortablePreset(QJsonDocument(legacyV11).toJson(QJsonDocument::Compact));
    QVERIFY(legacyV11Review.value(QStringLiteral("valid")).toBool());
    QCOMPARE(legacyV11Review.value(QStringLiteral("allowBracketedPaste")).toInt(), -1);
    QCOMPARE(legacyV11Review.value(QStringLiteral("allowTerminalClipboardWrites")).toInt(), -1);
    QCOMPARE(legacyV11Review.value(QStringLiteral("allowTerminalClipboardReads")).toInt(), -1);
    QCOMPARE(legacyV11Review.value(QStringLiteral("allowTerminalPrimaryReads")).toInt(), -1);
    auto legacyV12 = document;
    legacyV12.insert(QStringLiteral("version"), 12);
    auto legacyV12Appearance = legacyV12.value(QStringLiteral("appearance")).toObject();
    legacyV12Appearance.remove(QStringLiteral("confirmControlCodePaste"));
    legacyV12Appearance.remove(QStringLiteral("confirmLargePaste"));
    legacyV12Appearance.remove(QStringLiteral("allowTerminalClipboardReads"));
    legacyV12Appearance.remove(QStringLiteral("allowTerminalPrimaryReads"));
    legacyV12.insert(QStringLiteral("appearance"), legacyV12Appearance);
    const auto legacyV12Review = reopened.reviewPortablePreset(QJsonDocument(legacyV12).toJson(QJsonDocument::Compact));
    QVERIFY(legacyV12Review.value(QStringLiteral("valid")).toBool());
    QCOMPARE(legacyV12Review.value(QStringLiteral("confirmControlCodePaste")).toInt(), -1);
    QCOMPARE(legacyV12Review.value(QStringLiteral("confirmLargePaste")).toInt(), -1);
    const auto legacyV12Merge = ProfileSync::merge(legacyV12, {legacyV12});
    QVERIFY(legacyV12Merge.ok);
    QCOMPARE(legacyV12Merge.document.value(QStringLiteral("version")).toInt(), 14);
    QCOMPARE(legacyV12Merge.document.value(QStringLiteral("appearance")).toObject().value(QStringLiteral("confirmLargePaste")).toInt(), -1);
    QCOMPARE(legacyV12Merge.document.value(QStringLiteral("appearance")).toObject().value(QStringLiteral("allowTerminalClipboardReads")).toInt(), -1);
    QCOMPARE(legacyV12Merge.document.value(QStringLiteral("appearance")).toObject().value(QStringLiteral("allowTerminalPrimaryReads")).toInt(), -1);
    auto legacyV13 = document;
    legacyV13.insert(QStringLiteral("version"), 13);
    auto legacyV13Appearance = legacyV13.value(QStringLiteral("appearance")).toObject();
    legacyV13Appearance.remove(QStringLiteral("allowTerminalClipboardReads"));
    legacyV13Appearance.remove(QStringLiteral("allowTerminalPrimaryReads"));
    legacyV13.insert(QStringLiteral("appearance"), legacyV13Appearance);
    const auto legacyV13Review = reopened.reviewPortablePreset(QJsonDocument(legacyV13).toJson(QJsonDocument::Compact));
    QVERIFY(legacyV13Review.value(QStringLiteral("valid")).toBool());
    QCOMPARE(legacyV13Review.value(QStringLiteral("allowTerminalClipboardReads")).toInt(), -1);
    QCOMPARE(legacyV13Review.value(QStringLiteral("allowTerminalPrimaryReads")).toInt(), -1);
    QVERIFY(reopened.importPortablePreset(QJsonDocument(document).toJson(QJsonDocument::Compact),
                                          review.value(QStringLiteral("revision")).toString(),
                                          QStringLiteral("Imported interaction"), true, true, true, true));
    const auto imported = reopened.preset(QStringLiteral("Imported interaction"));
    QVERIFY(imported);
    QCOMPARE(imported->interaction.showScrollbar, 1);
    QCOMPARE(imported->interaction.autoHideScrollbar, 0);
    QCOMPARE(imported->interaction.visualBell, 1);
    QCOMPARE(imported->interaction.boldFont, 0);
    QCOMPARE(imported->interaction.boldBrightColors, 1);
    QCOMPARE(imported->interaction.sixelScrollsRight, 0);
    QCOMPARE(imported->interaction.confirmMultilinePaste, 1);
    QCOMPARE(imported->interaction.copyOnSelect, 0);
    QCOMPARE(imported->interaction.requireCtrlForLinks, 1);
    QCOMPARE(imported->interaction.allowBracketedPaste, 0);
    QCOMPARE(imported->interaction.allowTerminalClipboardWrites, 1);
    QCOMPARE(imported->interaction.allowTerminalClipboardReads, 1);
    QCOMPARE(imported->interaction.allowTerminalPrimaryReads, 0);
    QCOMPARE(imported->interaction.confirmControlCodePaste, 1);
    QCOMPARE(imported->interaction.confirmLargePaste, 0);
    QVERIFY(reopened.importPortablePreset(QJsonDocument(document).toJson(QJsonDocument::Compact),
                                          review.value(QStringLiteral("revision")).toString(),
                                          QStringLiteral("Inherited interaction"), true, true, true, false));
    const auto inherited = reopened.preset(QStringLiteral("Inherited interaction"));
    QVERIFY(inherited);
    QCOMPARE(inherited->interaction.showScrollbar, -1);
    QCOMPARE(inherited->interaction.autoHideScrollbar, -1);
    QCOMPARE(inherited->interaction.visualBell, -1);
    QCOMPARE(inherited->interaction.boldFont, -1);
    QCOMPARE(inherited->interaction.boldBrightColors, -1);
    QCOMPARE(inherited->interaction.sixelScrollsRight, -1);
    QCOMPARE(inherited->interaction.confirmMultilinePaste, -1);
    QCOMPARE(inherited->interaction.confirmControlCodePaste, -1);
    QCOMPARE(inherited->interaction.confirmLargePaste, -1);
    QCOMPARE(inherited->interaction.copyOnSelect, -1);
    QCOMPARE(inherited->interaction.requireCtrlForLinks, -1);
    QCOMPARE(inherited->interaction.allowTerminalClipboardReads, -1);
    QCOMPARE(inherited->interaction.allowTerminalPrimaryReads, -1);

    auto legacyV10 = document;
    legacyV10.insert(QStringLiteral("version"), 10);
    auto legacyAppearance = legacyV10.value(QStringLiteral("appearance")).toObject();
    removeInteractionPolicies(legacyAppearance);
    legacyV10.insert(QStringLiteral("appearance"), legacyAppearance);
    const auto legacyBytes = QJsonDocument(legacyV10).toJson(QJsonDocument::Compact);
    const auto legacyReview = reopened.reviewPortablePreset(legacyBytes);
    QVERIFY(legacyReview.value(QStringLiteral("valid")).toBool());
    QCOMPARE(legacyReview.value(QStringLiteral("showScrollbar")).toInt(), -1);
    QCOMPARE(legacyReview.value(QStringLiteral("requireCtrlForLinks")).toInt(), -1);
    const auto legacyMerge = ProfileSync::merge(legacyV10, {legacyV10});
    QVERIFY(legacyMerge.ok);
    QCOMPARE(legacyMerge.document.value(QStringLiteral("version")).toInt(), 14);

    auto scrollbar = document;
    auto scrollbarAppearance = scrollbar.value(QStringLiteral("appearance")).toObject();
    scrollbarAppearance.insert(QStringLiteral("showScrollbar"), 0);
    scrollbar.insert(QStringLiteral("appearance"), scrollbarAppearance);
    auto copy = document;
    auto copyAppearance = copy.value(QStringLiteral("appearance")).toObject();
    copyAppearance.insert(QStringLiteral("copyOnSelect"), 1);
    copy.insert(QStringLiteral("appearance"), copyAppearance);
    auto bracketed = document;
    auto bracketedAppearance = bracketed.value(QStringLiteral("appearance")).toObject();
    bracketedAppearance.insert(QStringLiteral("allowBracketedPaste"), 0);
    bracketed.insert(QStringLiteral("appearance"), bracketedAppearance);
    auto clipboardWrites = document;
    auto clipboardAppearance = clipboardWrites.value(QStringLiteral("appearance")).toObject();
    clipboardAppearance.insert(QStringLiteral("allowTerminalClipboardWrites"), 0);
    clipboardWrites.insert(QStringLiteral("appearance"), clipboardAppearance);
    auto clipboardReads = document;
    auto clipboardReadAppearance = clipboardReads.value(QStringLiteral("appearance")).toObject();
    clipboardReadAppearance.insert(QStringLiteral("allowTerminalClipboardReads"), 0);
    clipboardReads.insert(QStringLiteral("appearance"), clipboardReadAppearance);
    auto primaryReads = document;
    auto primaryReadAppearance = primaryReads.value(QStringLiteral("appearance")).toObject();
    primaryReadAppearance.insert(QStringLiteral("allowTerminalPrimaryReads"), 1);
    primaryReads.insert(QStringLiteral("appearance"), primaryReadAppearance);
    auto controlCodes = document;
    auto controlCodesAppearance = controlCodes.value(QStringLiteral("appearance")).toObject();
    controlCodesAppearance.insert(QStringLiteral("confirmControlCodePaste"), 0);
    controlCodes.insert(QStringLiteral("appearance"), controlCodesAppearance);
    auto largePaste = document;
    auto largePasteAppearance = largePaste.value(QStringLiteral("appearance")).toObject();
    largePasteAppearance.insert(QStringLiteral("confirmLargePaste"), 1);
    largePaste.insert(QStringLiteral("appearance"), largePasteAppearance);
    const auto merged = ProfileSync::merge(document, {scrollbar, copy, bracketed, clipboardWrites, clipboardReads, primaryReads, controlCodes, largePaste});
    QVERIFY(merged.ok);
    const auto mergedAppearance = merged.document.value(QStringLiteral("appearance")).toObject();
    QCOMPARE(mergedAppearance.value(QStringLiteral("showScrollbar")).toInt(), 0);
    QCOMPARE(mergedAppearance.value(QStringLiteral("copyOnSelect")).toInt(), 1);
    QCOMPARE(mergedAppearance.value(QStringLiteral("allowBracketedPaste")).toInt(), 0);
    QCOMPARE(mergedAppearance.value(QStringLiteral("allowTerminalClipboardWrites")).toInt(), 0);
    QCOMPARE(mergedAppearance.value(QStringLiteral("allowTerminalClipboardReads")).toInt(), 0);
    QCOMPARE(mergedAppearance.value(QStringLiteral("allowTerminalPrimaryReads")).toInt(), 1);
    QCOMPARE(mergedAppearance.value(QStringLiteral("confirmControlCodePaste")).toInt(), 0);
    QCOMPARE(mergedAppearance.value(QStringLiteral("confirmLargePaste")).toInt(), 1);

    for (const auto &key : {QStringLiteral("showScrollbar"), QStringLiteral("autoHideScrollbar"), QStringLiteral("visualBell"),
                            QStringLiteral("boldFont"), QStringLiteral("boldBrightColors"), QStringLiteral("sixelScrollsRight"),
                            QStringLiteral("confirmMultilinePaste"), QStringLiteral("copyOnSelect"), QStringLiteral("requireCtrlForLinks"),
                            QStringLiteral("allowBracketedPaste"), QStringLiteral("allowTerminalClipboardWrites"),
                            QStringLiteral("allowTerminalClipboardReads"), QStringLiteral("allowTerminalPrimaryReads"),
                            QStringLiteral("confirmControlCodePaste"), QStringLiteral("confirmLargePaste")}) {
        auto invalid = document;
        auto invalidAppearance = invalid.value(QStringLiteral("appearance")).toObject();
        invalidAppearance.insert(key, 2);
        invalid.insert(QStringLiteral("appearance"), invalidAppearance);
        QVERIFY(!reopened.reviewPortablePreset(QJsonDocument(invalid).toJson(QJsonDocument::Compact))
                     .value(QStringLiteral("valid")).toBool());
        QVERIFY(!ProfileSync::merge(invalid, {invalid}).ok);
    }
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
