// SPDX-FileCopyrightText: 2026 Eike Hein <hein@kde.org>
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

#include "WindowManager.h"
#include "settings/ClipboardHistoryStore.h"
#include "WorkspaceHistorySearch.h"
#include "DesktopIntegration.h"
#include "PaneNode.h"
#include "SettingsTestSupport.h"
#include "TabModel.h"
#include "TerminalSession.h"
#include "TerminalTab.h"
#include "TerminalView.h"
#include "WorkflowStore.h"
#include "settings/TerminalPaletteModel.h"
#include "settings/PresetEditor.h"
#include "settings/TerminalPresets.h"
#include "settings/TerminalSettings.h"

#include <KLocalizedString>
#include <KirigamiAppDefaults>
#include <QAbstractItemModelTester>
#include <QAction>
#include <QStandardItemModel>
#include <QKeySequence>
#include <QApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QGuiApplication>
#include <QImage>
#include <QJSValue>
#include <QLatin1StringView>
#include <QMimeData>
#include <QObject>
#include <QPersistentModelIndex>
#include <QPointer>
#include <QQmlEngine>
#include <QQuickItem>
#include <QQuickWindow>
#include <QShortcutEvent>
#include <QScreen>
#include <QSignalSpy>
#include <QStandardPaths>
#include <QString>
#include <QStringLiteral>
#include <QTemporaryDir>
#include <QTest>
#include <QUuid>
#include <QUrl>
#include <QVariant>
#include <algorithm>

using namespace Kwi;

namespace
{
TerminalView *view(WindowManager &manager, PaneNode *pane)
{
    auto *content = manager.paneContent(pane);
    auto *terminalPane = content ? content->property("terminalPane").value<QObject *>() : nullptr;

    return terminalPane ? terminalPane->property("terminal").value<TerminalView *>() : nullptr;
}

QQuickItem *findVisualItem(QQuickItem *item, const QString &name)
{
    if (item->objectName() == name) {
        return item;
    }

    for (auto *child : item->childItems()) {
        if (auto *match = findVisualItem(child, name)) {
            return match;
        }
    }

    return nullptr;
}

class Windows
{
public:
    Windows()
        : clipboardHistoryStore{QDir{clipboardHistoryDirectory.path()}.filePath(QStringLiteral("clipboardrc"))}
    {
        resetSettingsDefaults(settings);
        settings.setConfirmCloseRunning(false);
    }

    ~Windows()
    {
        const auto windows = QGuiApplication::topLevelWindows();

        for (auto *window : windows) {
            if (auto *model = manager.sessions(qobject_cast<QQuickWindow *>(window))) {
                model->closeAll(true);
            }
        }

        if (!QTest::qWaitFor(
                [this] {
                    return manager.count() == 0;
                },
                5000)) {
            QTest::qFail("Terminal windows did not finish closing.", __FILE__, __LINE__);
        }
    }

    QQuickWindow *open()
    {
        if (!presets.savePreset(QStringLiteral("Transfer test"), {.command = {QStringLiteral("/bin/cat")}})) {
            return nullptr;
        }

        auto *window = manager.launch({.launch = {}, .presetName = QStringLiteral("Transfer test")});

        if (!window) {
            return nullptr;
        }

        window->resize(1100, 720);

        if (!QTest::qWaitForWindowExposed(window) || !QTest::qWaitFor([&] {
                return manager.sessions(window)->currentSession()->state() == Session::State::Running;
            })) {
            return nullptr;
        }

        return window;
    }

    TerminalSettings settings;
    TerminalPresets presets{&settings};
    TerminalPaletteModel palettes{&settings};
    QTemporaryDir clipboardHistoryDirectory;
    ClipboardHistoryStore clipboardHistoryStore;
    WindowManager manager{&settings, &presets, &palettes, nullptr, nullptr, &clipboardHistoryStore};
};
}

class WindowManagerTest : public QObject
{
    Q_OBJECT

public:
    using QObject::QObject;

private Q_SLOTS:
    void movesPaneWithinTab();
    void tabWidthModesAndCompactGeometry();
    void newTabPositionBehavior();
    void tabVisibilityInFullscreen();
    void multiTabCloseConfirmationDialog();
    void alwaysOnTopPreferenceAppliesToWindows();
    void activeTerminalWindowTitlePreference();
    void tabRowAcrylicMaterial();
    void newTabPresetMenuFolders();
    void workflowDialogs();
    void pasteTabConversionPrompt();
    void nativeMarkdownSelectionPreview();
    void terminalFileTransferQueue();
    void clipboardHistoryScopes();
    void workspaceSetRoundTrip();
    void workspaceSetPortableTemplate();
    void workspacePlanMultiplexerReattach();
    void workspaceLivePanePreview();
    void workspaceSetLiveSwitch();
    void workspaceSetCrashRecovery();
    void privatePaneAutomation();
    void attentionHistoryPrivacyAndNavigation();
    void commandDraftSnippetSearch();
    void commandDraftVaultSecretExpiry();
    void credentialVaultInactiveLock();
    void fullWorkspaceHistorySearch();
    void shortcutRouteDiagnostics();
    void applicationShortcutReleasePhase();
    void movesPaneBetweenTabs_data();
    void movesPaneBetweenTabs();
    void movesPaneToTabBar_data();
    void movesPaneToTabBar();
    void mergesWholeTab();
    void rejectsInvalidDrags();
    void sourcePaneCloses_data();
    void sourcePaneCloses();
    void destinationChanges_data();
    void destinationChanges();
    void splitTargetsPane_data();
    void splitTargetsPane();
    void splitLaunchOptions_data();
    void splitLaunchOptions();
    void launchTitlePolicyOverrides();
    void hiddenPresetsRemainExplicitlyLaunchable();
    void missingSplitTargets();
    void windowPopups();
    void traditionalMenuAutoHides();
    void applicationMenuStaysVisible_data();
    void applicationMenuStaysVisible();
    void splitPreservesDialogFocus();
};

void WindowManagerTest::tabWidthModesAndCompactGeometry()
{
    Windows fixture;
    fixture.settings.setTabBarPosition(TerminalSettings::Top);
    auto *window = fixture.open();
    QVERIFY(window);
    auto *model = fixture.manager.sessions(window);
    model->currentTab()->setCustomTitle(QStringLiteral("sh"));
    QVERIFY(model->launchTab({}, QStringLiteral("Transfer test"), false, QStringLiteral("project workspace: codex")));

    const auto tab = [window](int index) {
        return findVisualItem(window->contentItem(), QStringLiteral("terminalTab%1").arg(index));
    };
    QTRY_VERIFY(tab(0) && tab(1));
    QTRY_VERIFY(qFuzzyCompare(tab(0)->width(), tab(1)->width()));
    QVERIFY(tab(0)->height() > 0);
    fixture.settings.setTabWidthMode(TerminalSettings::TitleLength);
    QTRY_VERIFY(tab(0)->width() < tab(1)->width());
    QVERIFY(tab(0)->width() + tab(1)->width() < window->width() / 2.0);

    for (int i = 0; i < 5; ++i) {
        QVERIFY(model->launchTab({}, QStringLiteral("Transfer test"), false, QStringLiteral("another long workspace name: codex")));
    }
    fixture.settings.setTabWidthMode(TerminalSettings::Equal);
    window->setWidth(500);
    QTRY_VERIFY(qFuzzyCompare(tab(1)->width(), tab(5)->width()));
    const auto narrowEqualWidth = tab(1)->width();
    window->setWidth(1500);
    QTRY_VERIFY(tab(1)->width() > narrowEqualWidth);

    fixture.settings.setTabWidthMode(TerminalSettings::Compact);
    QTRY_VERIFY(tab(0)->width() < tab(6)->width());
    auto *compactLabel = findVisualItem(window->contentItem(), QStringLiteral("terminalTabLabel0"));
    QTRY_VERIFY(compactLabel && !compactLabel->isVisible());

    fixture.settings.setTabBarPosition(TerminalSettings::Left);
    QTRY_VERIFY(qFuzzyCompare(tab(0)->width(), tab(1)->width()));
    QVERIFY(tab(0)->height() > 0);
    const auto sidebarWidth = tab(0)->width();
    fixture.settings.setTabBarPosition(TerminalSettings::Bottom);
    fixture.settings.setTabWidthMode(TerminalSettings::TitleLength);
    QTRY_VERIFY(tab(0)->width() < sidebarWidth && tab(0)->width() < tab(1)->width());
    QVERIFY(tab(0)->height() > 0);
    QCOMPARE(tab(0)->height(), tab(1)->height());
}

void WindowManagerTest::newTabPositionBehavior()
{
    Windows fixture;
    QCOMPARE(fixture.settings.newTabPosition(), TerminalSettings::AfterCurrent);
    auto *window = fixture.open();
    QVERIFY(window);
    auto *model = fixture.manager.sessions(window);
    QVERIFY(model);
    QVERIFY(model->launchTab({}, QString{}, false, QStringLiteral("first")));
    QVERIFY(model->launchTab({}, QString{}, false, QStringLiteral("second")));
    QCOMPARE(model->count(), 3);

    model->setCurrentIndex(0);
    QVERIFY(model->launchTab({}, QString{}, false, QStringLiteral("after current")));
    QCOMPARE(model->currentIndex(), 1);
    QCOMPARE(model->tabAt(1)->title(), QStringLiteral("after current"));

    fixture.settings.setNewTabPosition(TerminalSettings::AtEnd);
    model->setCurrentIndex(0);
    QVERIFY(model->launchTab({}, QString{}, false, QStringLiteral("at end")));
    QCOMPARE(model->currentIndex(), model->count() - 1);
    QCOMPARE(model->currentTab()->title(), QStringLiteral("at end"));
}

void WindowManagerTest::tabVisibilityInFullscreen()
{
    Windows fixture;
    auto *window = fixture.open();
    QVERIFY(window);
    QTRY_VERIFY(window->property("tabBarVisible").toBool());

    window->showFullScreen();
    QTRY_VERIFY(window->visibility() == QWindow::FullScreen);
    QTRY_VERIFY(!window->property("tabBarVisible").toBool());

    fixture.settings.setAutoHideTabBar(true);
    fixture.settings.setShowTabsFullscreen(true);
    QTRY_VERIFY(window->property("tabBarVisible").toBool());
    fixture.settings.setShowTabsFullscreen(false);
    QTRY_VERIFY(!window->property("tabBarVisible").toBool());

    window->showNormal();
    QTRY_VERIFY(!window->property("tabBarVisible").toBool());
    fixture.settings.setAutoHideTabBar(false);
    QTRY_VERIFY(window->property("tabBarVisible").toBool());
}

void WindowManagerTest::multiTabCloseConfirmationDialog()
{
    Windows fixture;
    auto *window = fixture.open();
    QVERIFY(window);
    auto *model = fixture.manager.sessions(window);
    QVERIFY(model);
    fixture.settings.setConfirmCloseAllTabs(true);
    fixture.settings.setConfirmCloseRunning(false);
    QVERIFY(model->launchTab({}, QStringLiteral("Transfer test"), false));
    QCOMPARE(model->count(), 2);

    model->closeAll();
    QTRY_VERIFY(window->findChild<QObject *>(QStringLiteral("closeConfirmation")));
    auto *dialog = window->findChild<QObject *>(QStringLiteral("closeConfirmation"));
    QTRY_VERIFY(dialog->property("visible").toBool());
    QVERIFY(dialog->property("confirmsMultipleTabs").toBool());
    auto *message = dialog->findChild<QObject *>(QStringLiteral("closeConfirmationMessage"));
    QVERIFY(message);
    QVERIFY(message->property("text").toString().contains(QStringLiteral("all its tabs")));
    auto *doNotAskAgain = dialog->findChild<QObject *>(QStringLiteral("closeDoNotAskAgain"));
    QVERIFY(doNotAskAgain && doNotAskAgain->property("enabled").toBool());

    QVERIFY(QMetaObject::invokeMethod(dialog, "reject"));
    QTRY_VERIFY(!dialog->property("visible").toBool());
    QCOMPARE(model->count(), 2);

    model->closeAll();
    QTRY_VERIFY(dialog->property("visible").toBool());
    dialog->setProperty("doNotAskAgain", true);
    QVERIFY(QMetaObject::invokeMethod(dialog, "accept"));
    QTRY_VERIFY(!fixture.settings.confirmCloseAllTabs());
    QTRY_COMPARE(model->count(), 0);
}

void WindowManagerTest::alwaysOnTopPreferenceAppliesToWindows()
{
    Windows fixture;
    auto *window = fixture.open();
    QVERIFY(window);
    QVERIFY(!window->flags().testFlag(Qt::WindowStaysOnTopHint));

    fixture.settings.setAlwaysOnTop(true);
    QTRY_VERIFY(window->flags().testFlag(Qt::WindowStaysOnTopHint));

    auto *secondWindow = fixture.manager.launch({.launch = {}, .presetName = QStringLiteral("Transfer test")});
    QVERIFY(secondWindow);
    QTRY_VERIFY(secondWindow->flags().testFlag(Qt::WindowStaysOnTopHint));

    fixture.settings.setAlwaysOnTop(false);
    QTRY_VERIFY(!window->flags().testFlag(Qt::WindowStaysOnTopHint));
    QTRY_VERIFY(!secondWindow->flags().testFlag(Qt::WindowStaysOnTopHint));
}

void WindowManagerTest::activeTerminalWindowTitlePreference()
{
    Windows fixture;
    auto *window = fixture.open();
    QVERIFY(window);
    QVERIFY(fixture.settings.showTerminalTitleInTitlebar());
    QTRY_VERIFY(!window->title().isEmpty());

    fixture.settings.setShowTerminalTitleInTitlebar(false);
    QTRY_COMPARE(window->title(), QStringLiteral("kwiNG"));

    fixture.settings.setShowTerminalTitleInTitlebar(true);
    QTRY_VERIFY(window->title() != QStringLiteral("kwiNG"));
}

void WindowManagerTest::tabRowAcrylicMaterial()
{
    Windows fixture;
    auto *window = fixture.open();
    QVERIFY(window);
    QVERIFY(!fixture.settings.useAcrylicInTabRow());
    auto *background = window->findChild<QObject *>(QStringLiteral("terminalToolBarBackground"));
    QVERIFY(background);
    QVERIFY(qAbs(background->property("color").value<QColor>().alphaF() - 1.0) < 0.01);
    QCOMPARE(window->property("profileBlurState").toMap().value(QStringLiteral("rectangles")).toList().size(), 0);

    fixture.settings.setUseAcrylicInTabRow(true);
    QTRY_VERIFY(qAbs(background->property("color").value<QColor>().alphaF() - 0.5) < 0.01);
    QTRY_VERIFY(window->property("profileBlurState").toMap().value(QStringLiteral("overrideActive")).toBool());
    QTRY_COMPARE(window->property("profileBlurState").toMap().value(QStringLiteral("rectangles")).toList().size(), 1);

    fixture.settings.setUseAcrylicInTabRow(false);
    QTRY_VERIFY(qAbs(background->property("color").value<QColor>().alphaF() - 1.0) < 0.01);
    QTRY_VERIFY(!window->property("profileBlurState").toMap().value(QStringLiteral("overrideActive")).toBool());
    QTRY_COMPARE(window->property("profileBlurState").toMap().value(QStringLiteral("rectangles")).toList().size(), 0);
}

void WindowManagerTest::newTabPresetMenuFolders()
{
    Windows fixture;
    auto *window = fixture.open();
    QVERIFY(window);
    qsizetype originalIndex = -1;
    const auto entries = fixture.presets.visibleEntries();
    for (qsizetype index = 0; index < entries.size(); ++index) {
        if (entries.at(index).toMap().value(QStringLiteral("name")).toString() == QLatin1String("Transfer test")) {
            originalIndex = index;
            break;
        }
    }
    QVERIFY(originalIndex > 0);
    for (qsizetype index = originalIndex; index > 0; --index)
        QVERIFY(fixture.presets.movePresetMenuEntry(QStringLiteral("Transfer test"), -1));
    QVERIFY(fixture.presets.setMenuFolderForPreset(QStringLiteral("Transfer test"), QStringLiteral("Work/Build")));
    QVERIFY(fixture.presets.setMenuFolderForPreset(QStringLiteral("System Shell"), QStringLiteral("Work")));
    QVERIFY(fixture.presets.setMenuSeparatorBeforePreset(QStringLiteral("Transfer test"), true));
    QVERIFY(fixture.presets.setMenuSeparatorBeforePreset(QStringLiteral("System Shell"), true));

    auto *button = window->findChild<QObject *>(QStringLiteral("newTabPresetButton"));
    QVERIFY(button);
    QVERIFY(QMetaObject::invokeMethod(button, "openMenu"));
    auto *menu = button->findChild<QObject *>(QStringLiteral("newTabPresetMenu"));
    QTRY_VERIFY(menu);
    auto *folder = menu->findChild<QObject *>(QStringLiteral("newTabPresetFolder_Work"));
    QTRY_VERIFY(folder);
    QCOMPARE(folder->property("title").toString(), QStringLiteral("Work"));
    QCOMPARE(folder->property("rootMenuIndex").toInt(), 1);
    QVERIFY(QMetaObject::invokeMethod(folder, "open"));
    QTRY_COMPARE(folder->property("createdSubmenus").toList().size(), 1);
    const auto nestedMenus = folder->property("createdSubmenus").toList();
    QCOMPARE(nestedMenus.size(), 1);
    auto *nestedFolder = nestedMenus.first().value<QObject *>();
    QVERIFY(nestedFolder);
    QCOMPARE(nestedFolder->objectName(), QStringLiteral("newTabPresetFolder_Work_Build"));
    QCOMPARE(nestedFolder->property("title").toString(), QStringLiteral("Build"));
    QCOMPARE(nestedFolder->property("rootMenuIndex").toInt(), 0);
    const auto entriesWithIds = fixture.presets.entries();
    QString transferId;
    QString shellId;
    for (const auto &entry : entriesWithIds) {
        const auto map = entry.toMap();
        if (map.value(QStringLiteral("name")).toString() == QLatin1String("Transfer test"))
            transferId = map.value(QStringLiteral("id")).toString();
        else if (map.value(QStringLiteral("name")).toString() == QLatin1String("System Shell"))
            shellId = map.value(QStringLiteral("id")).toString();
    }
    auto *rootSeparator = menu->findChild<QObject *>(QStringLiteral("newTabPresetSeparator_") + transferId);
    QVERIFY(rootSeparator);
    QCOMPARE(rootSeparator->property("rootMenuIndex").toInt(), 0);
    auto *folderSeparator = folder->findChild<QObject *>(QStringLiteral("newTabPresetSeparator_") + shellId);
    QVERIFY(folderSeparator);
    QCOMPARE(folderSeparator->property("rootMenuIndex").toInt(), 1);

    QVERIFY(fixture.presets.setMenuFolderForPreset(QStringLiteral("Transfer test"), QString{}));
    QVERIFY(fixture.presets.setMenuFolderForPreset(QStringLiteral("System Shell"), QString{}));
    QVERIFY(fixture.presets.setMenuSeparatorBeforePreset(QStringLiteral("Transfer test"), false));
    QVERIFY(fixture.presets.setMenuSeparatorBeforePreset(QStringLiteral("System Shell"), false));
    for (qsizetype index = 0; index < originalIndex; ++index)
        QVERIFY(fixture.presets.movePresetMenuEntry(QStringLiteral("Transfer test"), 1));

    QVERIFY(fixture.presets.setMenuFolderForPreset(QStringLiteral("Transfer test"), QStringLiteral("Work/Build")));
    QVERIFY(fixture.presets.setMenuFolderOptionsForPreset(QStringLiteral("Transfer test"), true, true));
    const auto inlineRoots = window->property("presetMenuRoots").toList();
    const auto workFolder = std::find_if(inlineRoots.cbegin(), inlineRoots.cend(), [](const QVariant &entry) {
        const auto map = entry.toMap();
        return map.value(QStringLiteral("kind")).toString() == QLatin1String("folder")
            && map.value(QStringLiteral("path")).toString() == QLatin1String("Work");
    });
    QVERIFY(workFolder != inlineRoots.cend());
    const auto workChildren = workFolder->toMap().value(QStringLiteral("entries")).toList();
    QCOMPARE(workChildren.size(), 1);
    QCOMPARE(workChildren.first().toMap().value(QStringLiteral("kind")).toString(), QStringLiteral("preset"));
    QCOMPARE(workChildren.first().toMap().value(QStringLiteral("name")).toString(), QStringLiteral("Transfer test"));
    QVERIFY(fixture.presets.setMenuFolderOptionsForPreset(QStringLiteral("Transfer test"), true, false));
    QVERIFY(fixture.presets.setMenuFolderForPreset(QStringLiteral("Transfer test"), QString{}));
    QVERIFY(fixture.presets.removeMenuFolder(QStringLiteral("Work/Build")));
    QVERIFY(fixture.presets.removeMenuFolder(QStringLiteral("Work")));

    QVERIFY(fixture.presets.addMenuFolder(QStringLiteral("Empty/Folder")));

    const auto emptyFolderTree = window->property("presetMenuRoots").toList();
    const auto emptyParent = std::find_if(emptyFolderTree.cbegin(), emptyFolderTree.cend(), [](const QVariant &entry) {
        return entry.toMap().value(QStringLiteral("path")).toString() == QLatin1String("Empty");
    });
    QVERIFY(emptyParent != emptyFolderTree.cend());
    const auto emptyParentChildren = emptyParent->toMap().value(QStringLiteral("entries")).toList();
    QCOMPARE(emptyParentChildren.size(), 1);
    QCOMPARE(emptyParentChildren.first().toMap().value(QStringLiteral("path")).toString(), QStringLiteral("Empty/Folder"));
    QVERIFY(emptyParentChildren.first().toMap().value(QStringLiteral("entries")).toList().isEmpty());
    QVERIFY(fixture.presets.setMenuFolderOptions(QStringLiteral("Empty/Folder"), false, false));
    const auto omittedEmptyTree = window->property("presetMenuRoots").toList();
    const auto omittedEmptyParent = std::find_if(omittedEmptyTree.cbegin(), omittedEmptyTree.cend(), [](const QVariant &entry) {
        return entry.toMap().value(QStringLiteral("path")).toString() == QLatin1String("Empty");
    });
    QVERIFY(omittedEmptyParent != omittedEmptyTree.cend());
    QVERIFY(omittedEmptyParent->toMap().value(QStringLiteral("entries")).toList().isEmpty());
    QVERIFY(fixture.presets.removeMenuFolder(QStringLiteral("Empty/Folder")));
    QVERIFY(fixture.presets.removeMenuFolder(QStringLiteral("Empty")));

    QTemporaryDir importedSettings;
    QVERIFY(importedSettings.isValid());
    const auto importedPath = importedSettings.filePath(QStringLiteral("settings.json"));
    QFile importedFile{importedPath};
    QVERIFY(importedFile.open(QIODevice::WriteOnly));
    const QJsonObject importedMenu{{QStringLiteral("profiles"), QJsonObject{{QStringLiteral("list"),
        QJsonArray{QJsonObject{{QStringLiteral("name"), QStringLiteral("System Shell")}},
                   QJsonObject{{QStringLiteral("name"), QStringLiteral("Transfer test")}}}}}},
        {QStringLiteral("actions"), QJsonArray{QJsonObject{{QStringLiteral("id"), QStringLiteral("User.OpenSettings")},
                                                         {QStringLiteral("name"), QStringLiteral("Open settings")},
                                                         {QStringLiteral("command"), QStringLiteral("openSettings")}}}},
        {QStringLiteral("newTabMenu"), QJsonArray{
            QJsonObject{{QStringLiteral("type"), QStringLiteral("profile")}, {QStringLiteral("profile"), QStringLiteral("System Shell")}},
            QJsonObject{{QStringLiteral("type"), QStringLiteral("folder")}, {QStringLiteral("name"), QStringLiteral("Imported")},
                        {QStringLiteral("entries"), QJsonArray{
                            QJsonObject{{QStringLiteral("type"), QStringLiteral("profile")}, {QStringLiteral("profile"), QStringLiteral("Transfer test")}},
                            QJsonObject{{QStringLiteral("type"), QStringLiteral("action")}, {QStringLiteral("id"), QStringLiteral("User.OpenSettings")}}}}}}}};
    const auto importedBytes = QJsonDocument(importedMenu).toJson();
    QCOMPARE(importedFile.write(importedBytes), importedBytes.size());
    importedFile.close();
    const auto importedUrl = QUrl::fromLocalFile(importedPath);
    const auto importedReview = fixture.presets.reviewWindowsTerminalMenu(importedUrl);
    QVERIFY(importedReview.value(QStringLiteral("importable")).toBool());
    QVERIFY(fixture.presets.importReviewedWindowsTerminalMenu(importedUrl,
                                                              importedReview.value(QStringLiteral("revision")).toString()));
    const auto importedRoots = window->property("presetMenuRoots").toList();
    QCOMPARE(importedRoots.size(), 2);
    QCOMPARE(importedRoots.at(0).toMap().value(QStringLiteral("name")).toString(), QStringLiteral("System Shell"));
    QCOMPARE(importedRoots.at(1).toMap().value(QStringLiteral("kind")).toString(), QStringLiteral("folder"));
    auto *importedFolder = window->findChild<QObject *>(QStringLiteral("newTabPresetFolder_windows-terminal-1"));
    QTRY_VERIFY(importedFolder);
    QVERIFY(QMetaObject::invokeMethod(importedFolder, "open"));
    QTRY_VERIFY(importedFolder->findChild<QObject *>(QStringLiteral("windowsTerminalAction_User.OpenSettings")));
    QVERIFY(fixture.presets.clearImportedWindowsTerminalMenu());
}

void WindowManagerTest::workflowDialogs()
{
    Windows fixture;
    fixture.settings.setGettingStartedTourSeen(false);
    QVERIFY(!fixture.manager.launch({.presetName=QStringLiteral("not-an-existing-qualification-preset")}));
    QCOMPARE(fixture.manager.count(),0);
    QVERIFY(!fixture.manager.launch({.launch={.container=QStringLiteral("unknown-provider:missing")}}));
    QTRY_COMPARE(fixture.manager.count(),0);
    // Rejected initial launches must not retain hidden windows or affect
    // the successful subsequent launch.
    auto *commandWindow = fixture.manager.launch({.launch={.command=QStringList{QStringLiteral("/bin/cat")}}});
    QVERIFY(commandWindow);
    QTRY_COMPARE(fixture.manager.count(),1);
    QVERIFY(!commandWindow->property("gettingStartedHintEligible").toBool());
    auto *commandHintLoader = commandWindow->findChild<QObject *>(QStringLiteral("gettingStartedHintLoader"));
    QVERIFY(commandHintLoader);
    QVERIFY(!commandHintLoader->property("active").toBool());
    QVERIFY(!commandWindow->findChild<QObject *>(QStringLiteral("gettingStartedHint")));
    commandWindow->close();
    QTRY_COMPARE(fixture.manager.count(),0);

    auto *window = fixture.open();
    QVERIFY(window);
    auto *model = fixture.manager.sessions(window);
    QVERIFY(model && model->currentSession());
    auto *hint=findVisualItem(window->contentItem(),QStringLiteral("gettingStartedHint"));
    QVERIFY(hint);
    auto *hintLoader = window->findChild<QObject *>(QStringLiteral("gettingStartedHintLoader"));
    QVERIFY(hintLoader);
    QVERIFY(hintLoader->property("active").toBool());
    QTRY_VERIFY(hint->isVisible());
    QVERIFY(hint->height() > 0);
    QVERIFY(!window->findChild<QObject *>(QStringLiteral("gettingStartedDialog")));
    QVERIFY(!window->findChild<QObject *>(QStringLiteral("layoutError")));
    QTRY_VERIFY(window->property("terminalActionsEnabled").toBool());
    QVERIFY(QMetaObject::invokeMethod(window, "showLayoutError"));
    auto *layoutError = window->findChild<QObject *>(QStringLiteral("layoutError"));
    QVERIFY(layoutError);
    QTRY_VERIFY(layoutError->property("visible").toBool());
    QVERIFY(!window->property("terminalActionsEnabled").toBool());
    QVERIFY(QMetaObject::invokeMethod(layoutError, "close"));
    QTRY_VERIFY(window->property("terminalActionsEnabled").toBool());
    const QList<QPair<QString, QString>> dialogs{
        {QStringLiteral("actionPickerAction"), QStringLiteral("actionPicker")},
        {QStringLiteral("advancedPasteAction"), QStringLiteral("advancedPasteDialog")},
        {QStringLiteral("draftAction"), QStringLiteral("commandDraft")},
        {QStringLiteral("recordingsAction"), QStringLiteral("recordingDialog")},
        {QStringLiteral("paneMarksAction"), QStringLiteral("paneMarksDialog")},
        {QStringLiteral("outputWatchesAction"), QStringLiteral("outputWatchesDialog")},
        {QStringLiteral("localFilesAction"), QStringLiteral("localFilesDialog")},
        {QStringLiteral("localSystemAction"), QStringLiteral("localSystemDialog")},
        {QStringLiteral("workflowTransferAction"), QStringLiteral("workflowTransferDialog")},
        {QStringLiteral("workspacesAction"), QStringLiteral("workspacesDialog")},
        {QStringLiteral("sshAction"), QStringLiteral("sshConnections")},
        {QStringLiteral("consoleToolsAction"), QStringLiteral("consoleTools")},
        {QStringLiteral("commandTimelineAction"), QStringLiteral("commandTimelineDialog")},
        {QStringLiteral("sshAgentAction"), QStringLiteral("sshAgentDialog")},
        {QStringLiteral("credentialVaultAction"), QStringLiteral("credentialVaultDialog")},
        {QStringLiteral("teamTransferAction"), QStringLiteral("teamTransferDialog")},
        {QStringLiteral("projectToolsAction"), QStringLiteral("projectToolsDialog")},
        {QStringLiteral("sessionShareAction"), QStringLiteral("sessionShareDialog")},
        {QStringLiteral("remoteSystemAction"), QStringLiteral("remoteSystemDialog")},
        {QStringLiteral("remoteFilesAction"), QStringLiteral("remoteFilesDialog")},
        {QStringLiteral("managedTunnelAction"), QStringLiteral("managedTunnelDialog")},
        {QStringLiteral("organizeTabsAction"), QStringLiteral("tabOrganizer")},
        {QStringLiteral("workflowHelpAction"), QStringLiteral("workflowHelpDialog")},
        {QStringLiteral("groupInputAction"), QStringLiteral("groupInputDialog")},
        {QStringLiteral("saveRedactedOutputAction"), QStringLiteral("redactedOutputDialog")},
        {QStringLiteral("paneHistoryAction"), QStringLiteral("paneHistorySearch")},
        {QStringLiteral("sessionDetailsAction"), QStringLiteral("sessionDetails")},
        {QStringLiteral("gettingStartedAction"), QStringLiteral("gettingStartedDialog")},
    };
    QVERIFY(!model->parent()->findChild<PresetEditor *>(QString(),Qt::FindDirectChildrenOnly));
    auto *presetEditor=fixture.manager.presetEditorFor(model);
    QVERIFY(presetEditor);
    QCOMPARE(fixture.manager.presetEditorFor(model),presetEditor);
    QCOMPARE(model->parent()->findChild<PresetEditor *>(QString(),Qt::FindDirectChildrenOnly),presetEditor);
    for(const auto name : {"remoteFilesService","sessionSharingService","managedTunnelService","saveOutputDialog"})
        QVERIFY2(!window->findChild<QObject *>(QString::fromLatin1(name)),name);
    for(const auto &item:dialogs)QVERIFY2(!window->findChild<QObject *>(item.second),qPrintable(item.second));
    const QString macroName=QStringLiteral("Palette fixture ")+QUuid::createUuid().toString(QUuid::WithoutBraces);
    QVERIFY(model->saveMacroRecipe(macroName,{QVariantMap{{QStringLiteral("label"),QStringLiteral("Inspect")},{QStringLiteral("kind"),QStringLiteral("note")},{QStringLiteral("text"),QStringLiteral("Review only")}}},{}));
    QVariantMap savedMacro;
    for(const auto &recipe:model->macroRecipes())if(recipe.toMap().value(QStringLiteral("name")).toString()==macroName)savedMacro=recipe.toMap();
    QVERIFY(!savedMacro.isEmpty());
    const auto paletteId=savedMacro.value(QStringLiteral("paletteId")).toString();
    const auto macroRevision=savedMacro.value(QStringLiteral("revision")).toString();
    auto *clipboardMime = new QMimeData;
    clipboardMime->setText(QStringLiteral("plain representation"));
    clipboardMime->setHtml(QStringLiteral("<p>formatted <b>representation</b></p>"));
    QGuiApplication::clipboard()->setMimeData(clipboardMime);
    for (const auto &item : dialogs) {
        auto *action = window->findChild<QObject *>(item.first);
        QVERIFY2(action, qPrintable(item.first));
        QTRY_VERIFY(action->property("enabled").toBool());
        QVERIFY(QMetaObject::invokeMethod(action, "trigger"));
        auto *dialog = window->findChild<QObject *>(item.second);
        QVERIFY2(dialog, qPrintable(item.second));
        if (item.first == QLatin1String("recordingsAction")) {
            auto *redactionDialog = dialog->findChild<QObject *>(QStringLiteral("recordingRedactionDialog"));
            QVERIFY(redactionDialog);
            QVERIFY(!redactionDialog->property("visible").toBool());
            QVERIFY(dialog->findChild<QObject *>(QStringLiteral("reviewRedactedRecordingExportButton")));
        }
        if(item.first==QLatin1String("remoteFilesAction")) QVERIFY(window->findChild<QObject *>(QStringLiteral("remoteFilesService")));
        if(item.first==QLatin1String("sessionShareAction")) QVERIFY(window->findChild<QObject *>(QStringLiteral("sessionSharingService")));
        if(item.first==QLatin1String("managedTunnelAction")) QVERIFY(window->findChild<QObject *>(QStringLiteral("managedTunnelService")));
        QTRY_VERIFY(dialog->property("visible").toBool());
        if (item.first == QLatin1String("advancedPasteAction")) {
            auto *editor = dialog->findChild<QObject *>(QStringLiteral("advancedPasteText"));
            auto *representationCombo = dialog->findChild<QObject *>(QStringLiteral("advancedPasteRepresentationCombo"));
            auto *loadRepresentationButton = dialog->findChild<QObject *>(QStringLiteral("advancedPasteLoadRepresentationButton"));
            QVERIFY(editor);
            QVERIFY(representationCombo && loadRepresentationButton);
            dialog->setProperty("clipboardRepresentations", QVariantList{
                QVariantMap{{QStringLiteral("label"), QStringLiteral("Plain text")}, {QStringLiteral("mimeType"), QStringLiteral("text/plain")}, {QStringLiteral("text"), QStringLiteral("plain representation")}},
                QVariantMap{{QStringLiteral("label"), QStringLiteral("Formatted text as plain text")}, {QStringLiteral("mimeType"), QStringLiteral("text/html")}, {QStringLiteral("text"), QStringLiteral("formatted representation")}},
            });
            QVERIFY(representationCombo->property("visible").toBool());
            QVERIFY(loadRepresentationButton->property("visible").toBool());
            QVERIFY(QMetaObject::invokeMethod(dialog, "loadClipboardRepresentation", Q_ARG(int, 1)));
            QVERIFY(editor->property("text").toString().contains(QStringLiteral("formatted representation")));
            editor->setProperty("text", QStringLiteral("review this"));
            QVERIFY(QMetaObject::invokeMethod(dialog, "applyTransform", Q_ARG(QString, QStringLiteral("base64_encode"))));
            QCOMPARE(editor->property("text").toString(), QString::fromLatin1(QByteArrayLiteral("review this").toBase64()));
        }
        if (item.first == QLatin1String("sshAction")) {
            QVERIFY(dialog->findChild<QObject *>(QStringLiteral("sshInspectRoute")));
            QVERIFY(dialog->findChild<QObject *>(QStringLiteral("sshHostSearch")));
            QVERIFY(dialog->findChild<QObject *>(QStringLiteral("sshHostGroupPath")));
            QVERIFY(dialog->findChild<QObject *>(QStringLiteral("sshHostTags")));
            QVERIFY(dialog->findChild<QObject *>(QStringLiteral("sshIdentityFile")));
            QVERIFY(dialog->findChild<QObject *>(QStringLiteral("sshCertificateFile")));
            QVERIFY(dialog->findChild<QObject *>(QStringLiteral("sshIdentityAgent")));
            QVERIFY(dialog->findChild<QObject *>(QStringLiteral("sshSaveGroupDefaults")));
            QVERIFY(dialog->findChild<QObject *>(QStringLiteral("sshInspectKnownHost")));
            QVERIFY(dialog->findChild<QObject *>(QStringLiteral("sshKnownHostsPath")));
            QVERIFY(dialog->findChild<QObject *>(QStringLiteral("sshChooseKnownHosts")));
            QVERIFY(dialog->findChild<QObject *>(QStringLiteral("sshHostKeyAlias")));
            QVERIFY(dialog->findChild<QObject *>(QStringLiteral("sshKnownHostReview")));
            QVERIFY(dialog->findChild<QObject *>(QStringLiteral("sshRemoveKnownHost")));
            QVERIFY(dialog->findChild<QObject *>(QStringLiteral("sshInspectDefaultRouteTrust")));
            auto *routeReview = dialog->findChild<QObject *>(QStringLiteral("sshRouteReview"));
            QVERIFY(routeReview);
            QVERIFY(!routeReview->property("visible").toBool());
            const auto suffix = QUuid::createUuid().toString(QUuid::WithoutBraces);
            const QString bookmarkName = QStringLiteral("SSH filter fixture %1").arg(suffix);
            const QString searchTag = QStringLiteral("cross-group-%1").arg(suffix.left(12));
            QVERIFY(model->saveSshHost(bookmarkName, QStringLiteral("filter-fixture.example"),
                                       QStringLiteral("Production/West"), {searchTag}));
            QVERIFY(QMetaObject::invokeMethod(dialog, "refresh"));
            auto *hostSearch = dialog->findChild<QObject *>(QStringLiteral("sshHostSearch"));
            auto *savedHosts = dialog->findChild<QObject *>(QStringLiteral("sshSavedHostBox"));
            QVERIFY(hostSearch && savedHosts);
            hostSearch->setProperty("text", searchTag);
            QTRY_COMPARE(savedHosts->property("count").toInt(), 1);
            hostSearch->setProperty("text", QStringLiteral("no-match-%1").arg(suffix));
            QTRY_COMPARE(savedHosts->property("count").toInt(), 0);
            QVERIFY(model->removeSshHost(bookmarkName));
            QTemporaryDir source;
            QVERIFY(source.isValid());
            QFile config(source.filePath(QStringLiteral("config")));
            QVERIFY(config.open(QIODevice::WriteOnly));
            const QString trustFilePath = source.filePath(QStringLiteral("configured-known-hosts"));
            QFile trustFile(trustFilePath);
            QVERIFY(trustFile.open(QIODevice::WriteOnly));
            trustFile.close();
            const QString globalTrustFilePath = source.filePath(QStringLiteral("configured-global-known-hosts"));
            QFile globalTrustFile(globalTrustFilePath);
            QVERIFY(globalTrustFile.open(QIODevice::WriteOnly));
            globalTrustFile.close();
            const QString routeConfigText = QStringLiteral(
                "Host fixture-route\n  HostName target.example.test\n  User route-user\n  Port 2222\n"
                "  UserKnownHostsFile %1\n  GlobalKnownHostsFile %2\n  HostKeyAlias route-trust\n\n")
                    .arg(trustFilePath, globalTrustFilePath)
                + QStringLiteral("Host fixture-token-route\n  HostName target.example.test\n  User route-user\n  Port 2222\n"
                                 "  UserKnownHostsFile %d/kwing-%n-%h-%p-%r-%u-%%.known_hosts\n\n"
                                 "Host fixture-unknown-token\n  UserKnownHostsFile %d/kwing-%X.known_hosts\n");
            const QByteArray routeConfig = routeConfigText.toUtf8();
            QCOMPARE(config.write(routeConfig), routeConfig.size());
            config.close();
            const auto inspected = fixture.presets.inspectOpenSshAliasFrom(QUrl::fromLocalFile(config.fileName()),
                                                                            QStringLiteral("fixture-route"));
            QVERIFY(inspected.value(QStringLiteral("valid")).toBool());
            dialog->setProperty("routeReview", inspected);
            QTRY_VERIFY(routeReview->property("visible").toBool());
            QVERIFY(inspected.value(QStringLiteral("userKnownHostsConfigured")).toBool());
            QVERIFY(inspected.value(QStringLiteral("globalKnownHostsConfigured")).toBool());
            auto trustDetails = inspected.value(QStringLiteral("routeDetails")).toList();
            const auto configuredTrust = std::find_if(trustDetails.cbegin(), trustDetails.cend(), [](const QVariant &entry) {
                return entry.toMap().value(QStringLiteral("trustSetting")).toString() == QStringLiteral("userknownhostsfile")
                    && !entry.toMap().value(QStringLiteral("reviewPath")).toString().isEmpty();
            });
            QVERIFY(configuredTrust != trustDetails.cend());
            QCOMPARE(configuredTrust->toMap().value(QStringLiteral("reviewPath")).toString(), trustFilePath);
            QVERIFY(QMetaObject::invokeMethod(dialog, "inspectRouteTrustFile",
                                              Q_ARG(QString, configuredTrust->toMap().value(QStringLiteral("reviewPath")).toString())));
            const auto trustReview = dialog->property("trustReview").toMap();
            QVERIFY(trustReview.value(QStringLiteral("valid")).toBool());
            QCOMPARE(trustReview.value(QStringLiteral("target")).toString(), QStringLiteral("[route-trust]:2222"));
            QCOMPARE(trustReview.value(QStringLiteral("knownHostsFile")).toString(), trustFilePath);
            const auto configuredGlobalTrust = std::find_if(trustDetails.cbegin(), trustDetails.cend(), [](const QVariant &entry) {
                return entry.toMap().value(QStringLiteral("trustSetting")).toString() == QStringLiteral("globalknownhostsfile")
                    && !entry.toMap().value(QStringLiteral("reviewPath")).toString().isEmpty();
            });
            QVERIFY(configuredGlobalTrust != trustDetails.cend());
            QCOMPARE(configuredGlobalTrust->toMap().value(QStringLiteral("reviewPath")).toString(), globalTrustFilePath);

            const QString tokenAlias = QStringLiteral("fixture-token-route");
            const auto tokenInspected = fixture.presets.inspectOpenSshAliasFrom(QUrl::fromLocalFile(config.fileName()), tokenAlias);
            QVERIFY(tokenInspected.value(QStringLiteral("valid")).toBool());
            const auto tokenDetails = tokenInspected.value(QStringLiteral("routeDetails")).toList();
            const auto tokenTrust = std::find_if(tokenDetails.cbegin(), tokenDetails.cend(), [](const QVariant &entry) {
                return entry.toMap().value(QStringLiteral("trustSetting")).toString() == QStringLiteral("userknownhostsfile");
            });
            QVERIFY(tokenTrust != tokenDetails.cend());
            const QString tokenReviewPath = tokenTrust->toMap().value(QStringLiteral("reviewPath")).toString();
            QVERIFY(!tokenReviewPath.isEmpty());
            QVERIFY(QDir::isAbsolutePath(tokenReviewPath));
            const auto ssh = QStandardPaths::findExecutable(QStringLiteral("ssh"));
            if (!ssh.isEmpty()) {
                QProcess effective;
                effective.start(ssh, {QStringLiteral("-G"), QStringLiteral("-F"), config.fileName(), tokenAlias});
                QVERIFY(effective.waitForStarted(1000));
                QVERIFY(effective.waitForFinished(5000));
                QCOMPARE(effective.exitStatus(), QProcess::NormalExit);
                QCOMPARE(effective.exitCode(), 0);
                QString effectiveTrustPath;
                const auto outputLines = effective.readAllStandardOutput().split('\n');
                const QByteArray prefix = QByteArrayLiteral("userknownhostsfile ");
                for (const auto &line : outputLines) {
                    if (line.startsWith(prefix)) {
                        effectiveTrustPath = QString::fromLocal8Bit(line.mid(prefix.size())).trimmed();
                        break;
                    }
                }
                QVERIFY(!effectiveTrustPath.isEmpty());
                QCOMPARE(tokenReviewPath, QDir::cleanPath(effectiveTrustPath));
            }
            const auto unknownToken = fixture.presets.inspectOpenSshAliasFrom(QUrl::fromLocalFile(config.fileName()),
                                                                               QStringLiteral("fixture-unknown-token"));
            QVERIFY(unknownToken.value(QStringLiteral("valid")).toBool());
            const auto unknownDetails = unknownToken.value(QStringLiteral("routeDetails")).toList();
            const auto unknownTrust = std::find_if(unknownDetails.cbegin(), unknownDetails.cend(), [](const QVariant &entry) {
                return entry.toMap().value(QStringLiteral("trustSetting")).toString() == QStringLiteral("userknownhostsfile");
            });
            QVERIFY(unknownTrust != unknownDetails.cend());
            QVERIFY(unknownTrust->toMap().value(QStringLiteral("reviewPath")).toString().isEmpty());
            QCOMPARE(unknownTrust->toMap().value(QStringLiteral("value")).toString(),
                     QStringLiteral("Configured value omitted from preview"));
        }
        if (item.first == QLatin1String("groupInputAction")) {
            QVERIFY(dialog->findChild<QObject *>(QStringLiteral("groupSubmitButton")));
            auto *review = dialog->findChild<QObject *>(QStringLiteral("groupSubmitReview"));
            QVERIFY(review);
            QVERIFY(dialog->findChild<QObject *>(QStringLiteral("groupSubmitCommandPreview")));
            QVERIFY(dialog->findChild<QObject *>(QStringLiteral("groupSubmitRecipientsPreview")));
            QVERIFY(QMetaObject::invokeMethod(review, "open"));
            QTRY_VERIFY(review->property("visible").toBool());
            auto *confirm = review->findChild<QObject *>(QStringLiteral("groupSubmitConfirmButton"));
            QVERIFY(confirm);
            QVERIFY(!confirm->property("enabled").toBool());
            QVERIFY(QMetaObject::invokeMethod(review, "close"));
            QTRY_VERIFY(!review->property("visible").toBool());
        }
        QVERIFY(!window->property("terminalActionsEnabled").toBool());
        QVERIFY(!model->currentSession()->recording());
        QVERIFY(!model->currentSession()->commandTracking());
        QCOMPARE(model->count(), 1);
        if (item.first == QLatin1String("workspacesAction")) {
            auto *setDialog = window->findChild<QObject *>(QStringLiteral("workspaceSetDialog"));
            auto *manageSets = dialog->findChild<QObject *>(QStringLiteral("manageWorkspaceSets"));
            QVERIFY(setDialog && manageSets);
            QVERIFY(QMetaObject::invokeMethod(setDialog, "open"));
            QTRY_VERIFY(setDialog->property("visible").toBool());
            auto *exportTemplate = setDialog->findChild<QObject *>(QStringLiteral("exportWorkspaceSet"));
            auto *importTemplate = setDialog->findChild<QObject *>(QStringLiteral("importWorkspaceSet"));
            QVERIFY(exportTemplate && importTemplate);
            QVERIFY(!exportTemplate->property("visible").toBool());
            QVERIFY(importTemplate->property("visible").toBool());
            QVERIFY(QMetaObject::invokeMethod(setDialog, "close"));
            QTRY_VERIFY(!setDialog->property("visible").toBool());
        }
        if (item.first == QLatin1String("draftAction")) {
            auto *execution=window->findChild<QObject *>(QStringLiteral("runbookExecutionDialog"));
            QVERIFY(execution);
            QVERIFY(QMetaObject::invokeMethod(execution,"openNamed",Q_ARG(QString,macroName),Q_ARG(QString,macroRevision)));
            QTRY_VERIFY(execution->property("visible").toBool());
            const auto selected=execution->property("selected");
            const auto selectedMap=selected.metaType()==QMetaType::fromType<QJSValue>()?selected.value<QJSValue>().toVariant().toMap():selected.toMap();
            QCOMPARE(selectedMap.value(QStringLiteral("name")).toString(),macroName);
            auto *open=execution->findChild<QObject *>(QStringLiteral("openRunbook"));
            QVERIFY(open&&!open->property("enabled").toBool());
            QVERIFY(QMetaObject::invokeMethod(execution,"close"));
            QTRY_VERIFY(!execution->property("visible").toBool());
            QCOMPARE(model->count(),1);
            QVERIFY(model->removeMacroRecipe(macroName,macroRevision));
        }
        if (item.first == QLatin1String("actionPickerAction")) {
            QVERIFY(fixture.settings.clearPalettePins());
            QVERIFY(QMetaObject::invokeMethod(dialog, "togglePin", Q_ARG(QString, QStringLiteral("newTabAction"))));
            QTRY_VERIFY(fixture.settings.palettePins().contains(QStringLiteral("newTabAction")));
            QCOMPARE(model->count(),1); // pinning never dispatches an action
            QVERIFY(QMetaObject::invokeMethod(dialog, "togglePin", Q_ARG(QString, QStringLiteral("newTabAction"))));
            QTRY_VERIFY(fixture.settings.palettePins().isEmpty());
            QVERIFY(QMetaObject::invokeMethod(dialog,"togglePin",Q_ARG(QString,paletteId)));
            QTRY_VERIFY(fixture.settings.palettePins().contains(paletteId));
            QVERIFY(QMetaObject::invokeMethod(dialog,"togglePin",Q_ARG(QString,paletteId)));
            QTRY_VERIFY(fixture.settings.palettePins().isEmpty());
        }
        if (item.first == QLatin1String("outputWatchesAction")) {
            auto *session=model->currentSession();
            const auto name=QStringLiteral("Saved alert");
            const auto phrase=QStringLiteral("test-value");
            QVERIFY(session->saveOutputWatchRecipe(name, phrase, false, {}));
            QVERIFY(QMetaObject::invokeMethod(dialog, "refreshRecipes"));
            QVERIFY(QMetaObject::invokeMethod(dialog, "loadRecipe", Q_ARG(int, 0)));
            auto *editor=dialog->findChild<QObject *>(QStringLiteral("outputRecipePhrase"));
            QVERIFY(editor);
            QCOMPARE(editor->property("text").toString(),phrase);
            auto *jobGate=dialog->findChild<QObject *>(QStringLiteral("outputWatchJobGate"));
            QVERIFY(jobGate);
            QVERIFY(jobGate->property("text").toString().isEmpty());
            QVERIFY(session->outputRules().isEmpty());
            QVERIFY(session->removeOutputWatchRecipe(name,session->outputWatchRecipes().first().toMap().value(QStringLiteral("revision")).toString()));
            const auto regexName=QStringLiteral("Saved regex alert");
            const auto pattern=QStringLiteral(R"(failed:\s+\d{3})");
            const auto sendTextTemplate=QStringLiteral("inspect {0}");
            const auto titleTemplate=QStringLiteral("Failure {0}");
            const auto statusTemplate=QStringLiteral("Failed {0}");
            QVERIFY(session->saveRegexWatchRecipeWithJobFilter(regexName,pattern,false,true,{}, {},true,true,
                sendTextTemplate,QStringLiteral("line"),QStringLiteral("#e08020"),QStringLiteral("#201010"),titleTemplate,
                statusTemplate,QStringLiteral("#d21f3c"),QStringLiteral("#ffffff"),true,
                QStringLiteral("build.state"),QStringLiteral("Failed {2}")));
            QVERIFY(QMetaObject::invokeMethod(dialog,"refreshRecipes"));
            const auto rows=dialog->property("recipes").toList();
            auto regexIndex=-1;
            for(qsizetype i=0;i<rows.size();++i)if(rows.at(i).toMap().value(QStringLiteral("name")).toString()==regexName)regexIndex=int(i);
            QVERIFY(regexIndex>=0);
            QVERIFY(QMetaObject::invokeMethod(dialog,"loadRecipe",Q_ARG(int,regexIndex)));
            auto *watchType=dialog->findChild<QObject *>(QStringLiteral("outputWatchType"));
            QVERIFY(watchType);
            QCOMPARE(watchType->property("currentIndex").toInt(),1);
            QCOMPARE(editor->property("text").toString(),pattern);
            auto *condition=dialog->findChild<QObject *>(QStringLiteral("watchCondition"));
            QVERIFY(!condition||!condition->property("enabled").toBool());
            auto *instant=dialog->findChild<QObject *>(QStringLiteral("instantWatchOption"));
            QVERIFY(instant);
            QVERIFY(instant->property("checked").toBool());
            auto *captureOutput=dialog->findChild<QObject *>(QStringLiteral("outputWatchCaptureOutput"));
            QVERIFY(captureOutput);
            QVERIFY(captureOutput->property("visible").toBool());
            QVERIFY(captureOutput->property("checked").toBool());
            auto *regexMarkOnMatch=dialog->findChild<QObject *>(QStringLiteral("outputWatchMarkOnMatch"));
            QVERIFY(regexMarkOnMatch);
            QVERIFY(regexMarkOnMatch->property("visible").toBool());
            QVERIFY(regexMarkOnMatch->property("checked").toBool());
            auto *sendText=dialog->findChild<QObject *>(QStringLiteral("outputWatchSendTextTemplate"));
            QVERIFY(sendText);
            QVERIFY(sendText->property("visible").toBool());
            QCOMPARE(sendText->property("text").toString(),sendTextTemplate);
            auto *setTitle=dialog->findChild<QObject *>(QStringLiteral("outputWatchSetTitleTemplate"));
            QVERIFY(setTitle);
            QVERIFY(setTitle->property("visible").toBool());
            QCOMPARE(setTitle->property("text").toString(),titleTemplate);
            auto *setTabStatus=dialog->findChild<QObject *>(QStringLiteral("outputWatchSetTabStatusTemplate"));
            QVERIFY(setTabStatus);
            QVERIFY(setTabStatus->property("visible").toBool());
            QCOMPARE(setTabStatus->property("text").toString(),statusTemplate);
            auto *stopProcessing=dialog->findChild<QObject *>(QStringLiteral("outputWatchStopProcessing"));
            QVERIFY(stopProcessing);
            QVERIFY(stopProcessing->property("visible").toBool());
            QVERIFY(stopProcessing->property("checked").toBool());
            auto *userVariableName=dialog->findChild<QObject *>(QStringLiteral("outputWatchSetUserVariableName"));
            QVERIFY(userVariableName);
            QVERIFY(userVariableName->property("visible").toBool());
            QCOMPARE(userVariableName->property("text").toString(),QStringLiteral("build.state"));
            auto *userVariableTemplate=dialog->findChild<QObject *>(QStringLiteral("outputWatchSetUserVariableTemplate"));
            QVERIFY(userVariableTemplate);
            QVERIFY(userVariableTemplate->property("visible").toBool());
            QCOMPARE(userVariableTemplate->property("text").toString(),QStringLiteral("Failed {2}"));
            auto *statusDotColor=dialog->findChild<QObject *>(QStringLiteral("outputWatchStatusIndicatorColor"));
            QVERIFY(statusDotColor);
            QVERIFY(statusDotColor->property("visible").toBool());
            QVERIFY(statusDotColor->property("text").toString().contains(QStringLiteral("#d21f3c")));
            auto *highlightMode=dialog->findChild<QObject *>(QStringLiteral("outputWatchHighlightMode"));
            QVERIFY(highlightMode);
            QVERIFY(highlightMode->property("visible").toBool());
            QCOMPARE(highlightMode->property("currentIndex").toInt(),2);
            auto *highlightForegroundColor=dialog->findChild<QObject *>(QStringLiteral("outputWatchHighlightForegroundColor"));
            QVERIFY(highlightForegroundColor);
            QVERIFY(highlightForegroundColor->property("visible").toBool());
            QVERIFY(highlightForegroundColor->property("text").toString().contains(QStringLiteral("#e08020")));
            auto *highlightBackgroundColor=dialog->findChild<QObject *>(QStringLiteral("outputWatchHighlightBackgroundColor"));
            QVERIFY(highlightBackgroundColor);
            QVERIFY(highlightBackgroundColor->property("visible").toBool());
            QVERIFY(highlightBackgroundColor->property("text").toString().contains(QStringLiteral("#201010")));
            QVERIFY(QMetaObject::invokeMethod(dialog,"saveRecipe"));
            const auto savedRows=session->outputWatchRecipes();
            const auto regexRow=std::find_if(savedRows.cbegin(),savedRows.cend(),[&](const QVariant &row){return row.toMap().value(QStringLiteral("name")).toString()==regexName;});
            QVERIFY(regexRow!=savedRows.cend());
            QVERIFY(regexRow->toMap().value(QStringLiteral("captureOutput")).toBool());
            QVERIFY(regexRow->toMap().value(QStringLiteral("markOnMatch")).toBool());
            QCOMPARE(regexRow->toMap().value(QStringLiteral("sendTextTemplate")).toString(),sendTextTemplate);
            QCOMPARE(regexRow->toMap().value(QStringLiteral("highlightMode")).toString(),QStringLiteral("line"));
            QCOMPARE(regexRow->toMap().value(QStringLiteral("highlightForegroundColor")).toString(),QStringLiteral("#e08020"));
            QCOMPARE(regexRow->toMap().value(QStringLiteral("highlightBackgroundColor")).toString(),QStringLiteral("#201010"));
            QCOMPARE(regexRow->toMap().value(QStringLiteral("userVariableName")).toString(),QStringLiteral("build.state"));
            QCOMPARE(regexRow->toMap().value(QStringLiteral("userVariableTemplate")).toString(),QStringLiteral("Failed {2}"));
            QCOMPARE(regexRow->toMap().value(QStringLiteral("titleTemplate")).toString(),titleTemplate);
            QCOMPARE(regexRow->toMap().value(QStringLiteral("statusTemplate")).toString(),statusTemplate);
            QVERIFY(regexRow->toMap().value(QStringLiteral("stopProcessing")).toBool());
            QVERIFY(session->removeOutputWatchRecipe(regexName,regexRow->toMap().value(QStringLiteral("revision")).toString()));

            const auto eventName=QStringLiteral("Saved custom escape event");
            const auto eventFilter=QStringLiteral("^private-shared$");
            const auto notificationTemplate=QStringLiteral("Received {2} from {1}");
            const auto eventSendTextTemplate=QStringLiteral("respond to {1}");
            const auto eventTitleTemplate=QStringLiteral("Event {1}");
            const auto eventStatusTemplate=QStringLiteral("Waiting {1}");
            QVERIFY(session->saveEventWatchRecipeWithJobFilter(eventName,QStringLiteral("custom-escape-sequence"),
                eventFilter,false,{}, {},notificationTemplate,true,eventSendTextTemplate,eventTitleTemplate,eventStatusTemplate,
                QStringLiteral("#3584e4"),QStringLiteral("#eaeaea"),true));
            QVERIFY(QMetaObject::invokeMethod(dialog,"refreshRecipes"));
            const auto eventRows=dialog->property("recipes").toList();
            auto eventIndex=-1;
            for(qsizetype i=0;i<eventRows.size();++i)if(eventRows.at(i).toMap().value(QStringLiteral("name")).toString()==eventName)eventIndex=int(i);
            QVERIFY(eventIndex>=0);
            QVERIFY(QMetaObject::invokeMethod(dialog,"loadRecipe",Q_ARG(int,eventIndex)));
            QCOMPARE(watchType->property("currentIndex").toInt(),2);
            auto *eventType=dialog->findChild<QObject *>(QStringLiteral("eventWatchType"));
            QVERIFY(eventType);
            QCOMPARE(eventType->property("currentIndex").toInt(),17);
            QVERIFY(eventType->property("visible").toBool());
            QCOMPARE(editor->property("text").toString(),eventFilter);
            auto *notificationTemplateEditor=dialog->findChild<QObject *>(QStringLiteral("outputWatchNotificationTemplate"));
            QVERIFY(notificationTemplateEditor);
            QCOMPARE(notificationTemplateEditor->property("text").toString(),notificationTemplate);
            QVERIFY(notificationTemplateEditor->property("visible").toBool());
            auto *markOnMatch=dialog->findChild<QObject *>(QStringLiteral("outputWatchMarkOnMatch"));
            QVERIFY(markOnMatch);
            QVERIFY(markOnMatch->property("checked").toBool());
            QCOMPARE(sendText->property("visible").toBool(),true);
            QCOMPARE(sendText->property("text").toString(),eventSendTextTemplate);
            QCOMPARE(setTitle->property("visible").toBool(),true);
            QCOMPARE(setTitle->property("text").toString(),eventTitleTemplate);
            QCOMPARE(setTabStatus->property("visible").toBool(),true);
            QCOMPARE(setTabStatus->property("text").toString(),eventStatusTemplate);
            QVERIFY(session->outputRules().isEmpty()); // Loading a saved event never arms it.
            QVERIFY(QMetaObject::invokeMethod(dialog,"saveRecipe"));
            const auto currentRows=session->outputWatchRecipes();
            const auto eventRow=std::find_if(currentRows.cbegin(),currentRows.cend(),[&](const QVariant &row){return row.toMap().value(QStringLiteral("name")).toString()==eventName;});
            QVERIFY(eventRow!=currentRows.cend());
            QCOMPARE(eventRow->toMap().value(QStringLiteral("sendTextTemplate")).toString(),eventSendTextTemplate);
            QCOMPARE(eventRow->toMap().value(QStringLiteral("titleTemplate")).toString(),eventTitleTemplate);
            QCOMPARE(eventRow->toMap().value(QStringLiteral("statusTemplate")).toString(),eventStatusTemplate);
            QVERIFY(eventRow->toMap().value(QStringLiteral("stopProcessing")).toBool());
            QVERIFY(session->removeOutputWatchRecipe(eventName,eventRow->toMap().value(QStringLiteral("revision")).toString()));

            const auto longName=QStringLiteral("Saved long-running event");
            QVERIFY(session->saveEventWatchRecipe(longName,QStringLiteral("long-running-command"),QStringLiteral("2"),false,{}));
            QVERIFY(QMetaObject::invokeMethod(dialog,"refreshRecipes"));
            const auto longRows=dialog->property("recipes").toList();
            auto longIndex=-1;
            for(qsizetype i=0;i<longRows.size();++i)if(longRows.at(i).toMap().value(QStringLiteral("name")).toString()==longName)longIndex=int(i);
            QVERIFY(longIndex>=0);
            QVERIFY(QMetaObject::invokeMethod(dialog,"loadRecipe",Q_ARG(int,longIndex)));
            QCOMPARE(watchType->property("currentIndex").toInt(),2);
            QCOMPARE(eventType->property("currentIndex").toInt(),5);
            QCOMPARE(editor->property("text").toString(),QStringLiteral("2"));
            const auto latestRows=session->outputWatchRecipes();
            const auto longRow=std::find_if(latestRows.cbegin(),latestRows.cend(),[&](const QVariant &row){return row.toMap().value(QStringLiteral("name")).toString()==longName;});
            QVERIFY(longRow!=latestRows.cend());
            QVERIFY(session->removeOutputWatchRecipe(longName,longRow->toMap().value(QStringLiteral("revision")).toString()));

            const auto endName=QStringLiteral("Saved session-end event");
            QVERIFY(session->saveEventWatchRecipe(endName,QStringLiteral("session-ended"),QString{},false,{}));
            QVERIFY(QMetaObject::invokeMethod(dialog,"refreshRecipes"));
            const auto endRows=dialog->property("recipes").toList();
            auto endIndex=-1;
            for(qsizetype i=0;i<endRows.size();++i)if(endRows.at(i).toMap().value(QStringLiteral("name")).toString()==endName)endIndex=int(i);
            QVERIFY(endIndex>=0);
            QVERIFY(QMetaObject::invokeMethod(dialog,"loadRecipe",Q_ARG(int,endIndex)));
            QCOMPARE(watchType->property("currentIndex").toInt(),2);
            QCOMPARE(eventType->property("currentIndex").toInt(),6);
            QVERIFY(editor->property("text").toString().isEmpty());
            const auto finalRows=session->outputWatchRecipes();
            const auto endRow=std::find_if(finalRows.cbegin(),finalRows.cend(),[&](const QVariant &row){return row.toMap().value(QStringLiteral("name")).toString()==endName;});
            QVERIFY(endRow!=finalRows.cend());
            QVERIFY(session->removeOutputWatchRecipe(endName,endRow->toMap().value(QStringLiteral("revision")).toString()));

            const auto idleName=QStringLiteral("Saved idle event");
            QVERIFY(session->saveEventWatchRecipe(idleName,QStringLiteral("idle"),QStringLiteral("2"),false,{}));
            QVERIFY(QMetaObject::invokeMethod(dialog,"refreshRecipes"));
            const auto idleRows=dialog->property("recipes").toList();
            auto idleIndex=-1;
            for(qsizetype i=0;i<idleRows.size();++i)if(idleRows.at(i).toMap().value(QStringLiteral("name")).toString()==idleName)idleIndex=int(i);
            QVERIFY(idleIndex>=0);
            QVERIFY(QMetaObject::invokeMethod(dialog,"loadRecipe",Q_ARG(int,idleIndex)));
            QCOMPARE(watchType->property("currentIndex").toInt(),2);
            QCOMPARE(eventType->property("currentIndex").toInt(),7);
            QCOMPARE(editor->property("text").toString(),QStringLiteral("2"));
            const auto idleSavedRows=session->outputWatchRecipes();
            const auto idleRow=std::find_if(idleSavedRows.cbegin(),idleSavedRows.cend(),[&](const QVariant &row){return row.toMap().value(QStringLiteral("name")).toString()==idleName;});
            QVERIFY(idleRow!=idleSavedRows.cend());
            QVERIFY(session->removeOutputWatchRecipe(idleName,idleRow->toMap().value(QStringLiteral("revision")).toString()));

            const auto progressName=QStringLiteral("Saved progress event");
            QVERIFY(session->saveEventWatchRecipe(progressName,QStringLiteral("progress-changed"),QStringLiteral("either"),false,{}));
            QVERIFY(QMetaObject::invokeMethod(dialog,"refreshRecipes"));
            const auto progressRows=dialog->property("recipes").toList();
            auto progressIndex=-1;
            for(qsizetype i=0;i<progressRows.size();++i)if(progressRows.at(i).toMap().value(QStringLiteral("name")).toString()==progressName)progressIndex=int(i);
            QVERIFY(progressIndex>=0);
            QVERIFY(QMetaObject::invokeMethod(dialog,"loadRecipe",Q_ARG(int,progressIndex)));
            QCOMPARE(watchType->property("currentIndex").toInt(),2);
            QCOMPARE(eventType->property("currentIndex").toInt(),9);
            QCOMPARE(editor->property("text").toString(),QStringLiteral("either"));
            const auto progressSavedRows=session->outputWatchRecipes();
            const auto progressRow=std::find_if(progressSavedRows.cbegin(),progressSavedRows.cend(),[&](const QVariant &row){return row.toMap().value(QStringLiteral("name")).toString()==progressName;});
            QVERIFY(progressRow!=progressSavedRows.cend());
            QVERIFY(session->removeOutputWatchRecipe(progressName,progressRow->toMap().value(QStringLiteral("revision")).toString()));

            const auto notificationName=QStringLiteral("Saved notification event");
            QVERIFY(session->saveEventWatchRecipe(notificationName,QStringLiteral("notification-posted"),QStringLiteral("Build.*ready"),false,{}));
            QVERIFY(QMetaObject::invokeMethod(dialog,"refreshRecipes"));
            const auto notificationRows=dialog->property("recipes").toList();
            auto notificationIndex=-1;
            for(qsizetype i=0;i<notificationRows.size();++i)if(notificationRows.at(i).toMap().value(QStringLiteral("name")).toString()==notificationName)notificationIndex=int(i);
            QVERIFY(notificationIndex>=0);
            QVERIFY(QMetaObject::invokeMethod(dialog,"loadRecipe",Q_ARG(int,notificationIndex)));
            QCOMPARE(watchType->property("currentIndex").toInt(),2);
            QCOMPARE(eventType->property("currentIndex").toInt(),10);
            QCOMPARE(editor->property("text").toString(),QStringLiteral("Build.*ready"));
            const auto notificationSavedRows=session->outputWatchRecipes();
            const auto notificationRow=std::find_if(notificationSavedRows.cbegin(),notificationSavedRows.cend(),[&](const QVariant &row){return row.toMap().value(QStringLiteral("name")).toString()==notificationName;});
            QVERIFY(notificationRow!=notificationSavedRows.cend());
            QVERIFY(session->removeOutputWatchRecipe(notificationName,notificationRow->toMap().value(QStringLiteral("revision")).toString()));

            const auto customName=QStringLiteral("Saved custom OSC event");
            QVERIFY(session->saveEventWatchRecipe(customName,QStringLiteral("custom-osc-sequence"),QStringLiteral("^1337$"),false,{}));
            QVERIFY(QMetaObject::invokeMethod(dialog,"refreshRecipes"));
            const auto customRows=dialog->property("recipes").toList();
            auto customIndex=-1;
            for(qsizetype i=0;i<customRows.size();++i)if(customRows.at(i).toMap().value(QStringLiteral("name")).toString()==customName)customIndex=int(i);
            QVERIFY(customIndex>=0);
            QVERIFY(QMetaObject::invokeMethod(dialog,"loadRecipe",Q_ARG(int,customIndex)));
            QCOMPARE(watchType->property("currentIndex").toInt(),2);
            QCOMPARE(eventType->property("currentIndex").toInt(),11);
            QCOMPARE(editor->property("text").toString(),QStringLiteral("^1337$"));
            const auto customSavedRows=session->outputWatchRecipes();
            const auto customRow=std::find_if(customSavedRows.cbegin(),customSavedRows.cend(),[&](const QVariant &row){return row.toMap().value(QStringLiteral("name")).toString()==customName;});
            QVERIFY(customRow!=customSavedRows.cend());
            QVERIFY(session->removeOutputWatchRecipe(customName,customRow->toMap().value(QStringLiteral("revision")).toString()));

            const auto customEscapeName=QStringLiteral("Saved custom escape event");
            QVERIFY(session->saveEventWatchRecipeWithJobFilter(customEscapeName,QStringLiteral("custom-escape-sequence"),
                QStringLiteral("^watch-secret$"),false,{},QStringLiteral("sleep")));
            QVERIFY(QMetaObject::invokeMethod(dialog,"refreshRecipes"));
            const auto customEscapeRows=dialog->property("recipes").toList();
            auto customEscapeIndex=-1;
            for(qsizetype i=0;i<customEscapeRows.size();++i)if(customEscapeRows.at(i).toMap().value(QStringLiteral("name")).toString()==customEscapeName)customEscapeIndex=int(i);
            QVERIFY(customEscapeIndex>=0);
            QVERIFY(QMetaObject::invokeMethod(dialog,"loadRecipe",Q_ARG(int,customEscapeIndex)));
            QCOMPARE(watchType->property("currentIndex").toInt(),2);
            QCOMPARE(eventType->property("currentIndex").toInt(),17);
            QCOMPARE(editor->property("text").toString(),QStringLiteral("^watch-secret$"));
            QCOMPARE(jobGate->property("text").toString(),QStringLiteral("sleep"));
            const auto customEscapeSavedRows=session->outputWatchRecipes();
            const auto customEscapeRow=std::find_if(customEscapeSavedRows.cbegin(),customEscapeSavedRows.cend(),[&](const QVariant &row){return row.toMap().value(QStringLiteral("name")).toString()==customEscapeName;});
            QVERIFY(customEscapeRow!=customEscapeSavedRows.cend());
            QCOMPARE(customEscapeRow->toMap().value(QStringLiteral("jobFilter")).toString(),QStringLiteral("sleep"));
            QVERIFY(session->removeOutputWatchRecipe(customEscapeName,customEscapeRow->toMap().value(QStringLiteral("revision")).toString()));

            const auto jobStartName=QStringLiteral("Saved job-start event");
            QVERIFY(session->saveEventWatchRecipe(jobStartName,QStringLiteral("job-started"),QStringLiteral("sleep"),false,{}));
            QVERIFY(QMetaObject::invokeMethod(dialog,"refreshRecipes"));
            const auto jobStartRows=dialog->property("recipes").toList();
            auto jobStartIndex=-1;
            for(qsizetype i=0;i<jobStartRows.size();++i)if(jobStartRows.at(i).toMap().value(QStringLiteral("name")).toString()==jobStartName)jobStartIndex=int(i);
            QVERIFY(jobStartIndex>=0);
            QVERIFY(QMetaObject::invokeMethod(dialog,"loadRecipe",Q_ARG(int,jobStartIndex)));
            QCOMPARE(watchType->property("currentIndex").toInt(),2);
            QCOMPARE(eventType->property("currentIndex").toInt(),12);
            QCOMPARE(editor->property("text").toString(),QStringLiteral("sleep"));
            const auto jobStartSavedRows=session->outputWatchRecipes();
            const auto jobStartRow=std::find_if(jobStartSavedRows.cbegin(),jobStartSavedRows.cend(),[&](const QVariant &row){return row.toMap().value(QStringLiteral("name")).toString()==jobStartName;});
            QVERIFY(jobStartRow!=jobStartSavedRows.cend());
            QVERIFY(session->removeOutputWatchRecipe(jobStartName,jobStartRow->toMap().value(QStringLiteral("revision")).toString()));

            const auto jobEndName=QStringLiteral("Saved job-end event");
            QVERIFY(session->saveEventWatchRecipe(jobEndName,QStringLiteral("job-ended"),QStringLiteral("sleep"),false,{}));
            QVERIFY(QMetaObject::invokeMethod(dialog,"refreshRecipes"));
            const auto jobEndRows=dialog->property("recipes").toList();
            auto jobEndIndex=-1;
            for(qsizetype i=0;i<jobEndRows.size();++i)if(jobEndRows.at(i).toMap().value(QStringLiteral("name")).toString()==jobEndName)jobEndIndex=int(i);
            QVERIFY(jobEndIndex>=0);
            QVERIFY(QMetaObject::invokeMethod(dialog,"loadRecipe",Q_ARG(int,jobEndIndex)));
            QCOMPARE(watchType->property("currentIndex").toInt(),2);
            QCOMPARE(eventType->property("currentIndex").toInt(),13);
            QCOMPARE(editor->property("text").toString(),QStringLiteral("sleep"));
            const auto jobEndSavedRows=session->outputWatchRecipes();
            const auto jobEndRow=std::find_if(jobEndSavedRows.cbegin(),jobEndSavedRows.cend(),[&](const QVariant &row){return row.toMap().value(QStringLiteral("name")).toString()==jobEndName;});
            QVERIFY(jobEndRow!=jobEndSavedRows.cend());
            QVERIFY(session->removeOutputWatchRecipe(jobEndName,jobEndRow->toMap().value(QStringLiteral("revision")).toString()));

            const auto variableName=QStringLiteral("Saved variable-change event");
            QVERIFY(session->saveEventWatchRecipe(variableName,QStringLiteral("variable-changed"),QStringLiteral("user.branch"),false,{}));
            QVERIFY(QMetaObject::invokeMethod(dialog,"refreshRecipes"));
            const auto variableRows=dialog->property("recipes").toList();
            auto variableIndex=-1;
            for(qsizetype i=0;i<variableRows.size();++i)if(variableRows.at(i).toMap().value(QStringLiteral("name")).toString()==variableName)variableIndex=int(i);
            QVERIFY(variableIndex>=0);
            QVERIFY(QMetaObject::invokeMethod(dialog,"loadRecipe",Q_ARG(int,variableIndex)));
            QCOMPARE(watchType->property("currentIndex").toInt(),2);
            QCOMPARE(eventType->property("currentIndex").toInt(),14);
            QCOMPARE(editor->property("text").toString(),QStringLiteral("user.branch"));
            const auto variableSavedRows=session->outputWatchRecipes();
            const auto variableRow=std::find_if(variableSavedRows.cbegin(),variableSavedRows.cend(),[&](const QVariant &row){return row.toMap().value(QStringLiteral("name")).toString()==variableName;});
            QVERIFY(variableRow!=variableSavedRows.cend());
            QVERIFY(session->removeOutputWatchRecipe(variableName,variableRow->toMap().value(QStringLiteral("revision")).toString()));

            const auto hostName=QStringLiteral("Saved host-change event");
            QVERIFY(session->saveEventWatchRecipe(hostName,QStringLiteral("host-changed"),QStringLiteral("^build-.*$"),false,{}));
            QVERIFY(QMetaObject::invokeMethod(dialog,"refreshRecipes"));
            const auto hostRows=dialog->property("recipes").toList();
            auto hostIndex=-1;
            for(qsizetype i=0;i<hostRows.size();++i)if(hostRows.at(i).toMap().value(QStringLiteral("name")).toString()==hostName)hostIndex=int(i);
            QVERIFY(hostIndex>=0);
            QVERIFY(QMetaObject::invokeMethod(dialog,"loadRecipe",Q_ARG(int,hostIndex)));
            QCOMPARE(watchType->property("currentIndex").toInt(),2);
            QCOMPARE(eventType->property("currentIndex").toInt(),15);
            QCOMPARE(editor->property("text").toString(),QStringLiteral("^build-.*$"));
            const auto hostSavedRows=session->outputWatchRecipes();
            const auto hostRow=std::find_if(hostSavedRows.cbegin(),hostSavedRows.cend(),[&](const QVariant &row){return row.toMap().value(QStringLiteral("name")).toString()==hostName;});
            QVERIFY(hostRow!=hostSavedRows.cend());
            QVERIFY(session->removeOutputWatchRecipe(hostName,hostRow->toMap().value(QStringLiteral("revision")).toString()));

            const auto userName=QStringLiteral("Saved user-change event");
            QVERIFY(session->saveEventWatchRecipe(userName,QStringLiteral("user-changed"),QStringLiteral("^root$"),false,{}));
            QVERIFY(QMetaObject::invokeMethod(dialog,"refreshRecipes"));
            const auto userRows=dialog->property("recipes").toList();
            auto userIndex=-1;
            for(qsizetype i=0;i<userRows.size();++i)if(userRows.at(i).toMap().value(QStringLiteral("name")).toString()==userName)userIndex=int(i);
            QVERIFY(userIndex>=0);
            QVERIFY(QMetaObject::invokeMethod(dialog,"loadRecipe",Q_ARG(int,userIndex)));
            QCOMPARE(watchType->property("currentIndex").toInt(),2);
            QCOMPARE(eventType->property("currentIndex").toInt(),16);
            QCOMPARE(editor->property("text").toString(),QStringLiteral("^root$"));
            const auto userSavedRows=session->outputWatchRecipes();
            const auto userRow=std::find_if(userSavedRows.cbegin(),userSavedRows.cend(),[&](const QVariant &row){return row.toMap().value(QStringLiteral("name")).toString()==userName;});
            QVERIFY(userRow!=userSavedRows.cend());
            QVERIFY(session->removeOutputWatchRecipe(userName,userRow->toMap().value(QStringLiteral("revision")).toString()));
        }
        if (item.first == QLatin1String("consoleToolsAction")) {
            const auto name=QStringLiteral("Test framing");
            QVERIFY(model->saveSerialProfile(name, 9600, 7, 2, QStringLiteral("e"), QStringLiteral("x"), {}));
            auto *mode=dialog->findChild<QObject *>(QStringLiteral("consoleMode"));
            auto *baud=dialog->findChild<QObject *>(QStringLiteral("serialBaud"));
            auto *device=dialog->findChild<QObject *>(QStringLiteral("serialDevice"));
            QVERIFY(mode && baud && device);
            QVERIFY(mode->setProperty("currentIndex", 1));
            QVERIFY(QMetaObject::invokeMethod(dialog, "refreshProfiles"));
            QVERIFY(QMetaObject::invokeMethod(dialog, "loadProfile", Q_ARG(int, 0)));
            QCOMPARE(baud->property("value").toInt(),9600);
            QVERIFY(device->property("text").toString().isEmpty());
            QCOMPARE(model->count(),1);
            QVERIFY(model->removeSerialProfile(name, model->serialProfiles().first().toMap().value(QStringLiteral("revision")).toString()));
        }
        if (item.first == QLatin1String("draftAction")) {
            auto *macro=dialog->findChild<QObject *>(QStringLiteral("reviewedMacroDialog"));
            QVERIFY(macro);
            QVERIFY(QMetaObject::invokeMethod(macro,"open"));
            QTRY_VERIFY(macro->property("visible").toBool());
            QVERIFY(QMetaObject::invokeMethod(macro,"close"));
            QTRY_VERIFY(!macro->property("visible").toBool());
            auto *editor = dialog->findChild<QObject *>(QStringLiteral("draftEditor"));
            QVERIFY(editor);
            QVERIFY(editor->setProperty("text", QStringLiteral("printf %s {{value}}")));
            QTRY_VERIFY(dialog->property("unresolved").toBool());
            QVERIFY(QMetaObject::invokeMethod(dialog, "beginParameters"));
            QTRY_VERIFY(dialog->property("filling").toBool());
            QVERIFY(QMetaObject::invokeMethod(dialog, "setParameter", Q_ARG(int, 0), Q_ARG(QString, QStringLiteral("a b"))));
            QTRY_VERIFY(dialog->property("reviewed").toBool());
            QCOMPARE(dialog->property("finalText").toString(), QStringLiteral("printf %s 'a b'"));
        }
        if (item.first == QLatin1String("projectToolsAction")) {
            auto *control=window->findChild<QObject *>(QStringLiteral("tmuxControlDialog"));
            QVERIFY(control);
            QVERIFY(control->setProperty("sessionId",QStringLiteral("$0")));
            QVERIFY(QMetaObject::invokeMethod(control,"open"));
            QTRY_VERIFY(control->property("visible").toBool());
            auto *client=control->findChild<QObject *>(QStringLiteral("tmuxControl"));
            QVERIFY(client && !client->property("active").toBool()); // no connection without review
            QVERIFY(QMetaObject::invokeMethod(control,"close"));
            QTRY_VERIFY(!control->property("visible").toBool());
        }
        if(item.first==QLatin1String("teamTransferAction")){
            auto *relay=window->findChild<QObject *>(QStringLiteral("teamSyncDialog"));
            QVERIFY(relay);
            QVERIFY(QMetaObject::invokeMethod(relay,"open"));
            QTRY_VERIFY(relay->property("visible").toBool());
            QTRY_VERIFY(relay->property("width").toReal()>0);
            QVERIFY(QMetaObject::invokeMethod(relay,"close"));
            QTRY_VERIFY(!relay->property("visible").toBool());
        }
        QVERIFY(QMetaObject::invokeMethod(dialog, "close"));
        QTRY_VERIFY(!dialog->property("visible").toBool());
    }
    QTRY_VERIFY(!hint->isVisible());
    QTRY_VERIFY(window->property("terminalActionsEnabled").toBool());
    QVERIFY(fixture.settings.gettingStartedTourSeen());
    // A dedicated quick terminal must reuse its session, even when minimized.
    auto *quick = fixture.manager.launch({.quickTerminal = true});
    QVERIFY(quick && quick != window);
    QVERIFY(window->property("accountProfileSync").value<QObject *>());
    QCOMPARE(window->property("accountProfileSync").value<QObject *>(),quick->property("accountProfileSync").value<QObject *>());
    QCOMPARE(window->property("continuousProfileSync").value<QObject *>(),quick->property("continuousProfileSync").value<QObject *>());
    QCOMPARE(fixture.manager.count(), 2);
    auto *quickSession = fixture.manager.sessions(quick)->currentSession();
    QVERIFY(quickSession);
    QVERIFY(quick->property("quickTerminalWindow").toBool());
    QVERIFY(fixture.manager.minimizeQuickTerminal());
    QCOMPARE(fixture.manager.launch({.quickTerminal = true}), quick);
    QCOMPARE(fixture.manager.sessions(quick)->currentSession(), quickSession);
    QCOMPARE(fixture.manager.count(), 2);
}

void WindowManagerTest::clipboardHistoryScopes()
{
    Windows fixture;
    QVERIFY(fixture.clipboardHistoryDirectory.isValid());
    auto *window = fixture.open();
    QVERIFY(window);
    QVERIFY(QMetaObject::invokeMethod(window, "showClipboardHistory"));

    auto *dialog = window->findChild<QObject *>(QStringLiteral("clipboardHistoryDialog"));
    QVERIFY(dialog);
    QTRY_VERIFY(dialog->property("visible").toBool());
    auto *windowScope = dialog->findChild<QObject *>(QStringLiteral("rememberClipboardHistoryCheckBox"));
    auto *diskScope = dialog->findChild<QObject *>(QStringLiteral("persistentClipboardHistoryCheckBox"));
    QVERIFY(windowScope);
    QVERIFY(diskScope);
    QVERIFY(!windowScope->property("checked").toBool());
    QVERIFY(!diskScope->property("checked").toBool());

    fixture.clipboardHistoryStore.setPersistentEnabled(true);
    fixture.clipboardHistoryStore.addEntry(QStringLiteral("shared item"));
    QTRY_VERIFY(diskScope->property("checked").toBool());
    QTRY_COMPARE(dialog->property("entries").toStringList(), QStringList{QStringLiteral("shared item")});

    fixture.clipboardHistoryStore.setPersistentEnabled(false);
    QTRY_VERIFY(!diskScope->property("checked").toBool());
    QTRY_VERIFY(dialog->property("entries").toStringList().isEmpty());

    fixture.clipboardHistoryStore.setPersistentEnabled(true);
    fixture.clipboardHistoryStore.addEntry(QStringLiteral("shared item"));
    QVERIFY(QMetaObject::invokeMethod(dialog, "close"));
    auto *advancedPasteAction = window->findChild<QObject *>(QStringLiteral("advancedPasteAction"));
    QVERIFY(advancedPasteAction);
    QTRY_VERIFY(advancedPasteAction->property("enabled").toBool());
    QVERIFY(QMetaObject::invokeMethod(advancedPasteAction, "trigger"));
    auto *advancedPasteDialog = window->findChild<QObject *>(QStringLiteral("advancedPasteDialog"));
    QVERIFY(advancedPasteDialog);
    QTRY_VERIFY(advancedPasteDialog->property("visible").toBool());
    auto *advancedPasteHistoryButton = advancedPasteDialog->findChild<QObject *>(QStringLiteral("advancedPasteHistoryButton"));
    auto *advancedPasteText = advancedPasteDialog->findChild<QObject *>(QStringLiteral("advancedPasteText"));
    QVERIFY(advancedPasteHistoryButton && advancedPasteText);
    QVERIFY(advancedPasteHistoryButton->property("visible").toBool());
    QVERIFY(QMetaObject::invokeMethod(window, "showClipboardHistoryForAdvancedPaste"));
    QTRY_VERIFY(dialog->property("visible").toBool());
    QVERIFY(dialog->property("selectForAdvancedPaste").toBool());
    QCOMPARE(dialog->property("entries").toStringList(), QStringList{QStringLiteral("shared item")});
    QVERIFY(QMetaObject::invokeMethod(window, "selectAdvancedPasteHistoryEntry", Q_ARG(QString, QStringLiteral("shared item"))));
    QTRY_VERIFY(!dialog->property("visible").toBool());
    QTRY_VERIFY(advancedPasteDialog->property("visible").toBool());
    QCOMPARE(advancedPasteText->property("text").toString(), QStringLiteral("shared item"));

    fixture.manager.sessions(window)->currentSession()->setPrivatePane(true);
    QTRY_VERIFY(!advancedPasteHistoryButton->property("visible").toBool());
    QVERIFY(QMetaObject::invokeMethod(window, "showClipboardHistoryForAdvancedPaste"));
    QTRY_VERIFY(!dialog->property("visible").toBool());
    QVERIFY(QMetaObject::invokeMethod(advancedPasteDialog, "close"));
    QVERIFY(QMetaObject::invokeMethod(window, "rememberClipboardHistory", Q_ARG(QString, QStringLiteral("private text"))));
    QCOMPARE(fixture.clipboardHistoryStore.entries(), QStringList{QStringLiteral("shared item")});
    QVERIFY(QMetaObject::invokeMethod(window, "showClipboardHistory"));
    QCoreApplication::processEvents();
    QVERIFY(!dialog->property("visible").toBool());
}

void WindowManagerTest::pasteTabConversionPrompt()
{
    Windows fixture;
    fixture.settings.setPromptConvertTabsToSpaces(true);
    auto *window = fixture.open();
    QVERIFY(window);
    auto *terminal = window->property("terminal").value<TerminalView *>();
    QVERIFY(terminal);
    QSignalSpy requested{terminal, &TerminalView::tabsToSpacesPasteRequested};
    QSignalSpy accepted{terminal, &TerminalView::pasteAccepted};

    terminal->requestPaste(QStringLiteral("left\tright"));
    QCOMPARE(requested.size(), 1);
    auto *dialog = window->findChild<QObject *>(QStringLiteral("pasteTabsConversionPrompt"));
    QVERIFY(dialog);
    QTRY_VERIFY(dialog->property("visible").toBool());
    QCOMPARE(dialog->property("pasteContent").toString(), QStringLiteral("left\tright"));
    QVERIFY(dialog->findChild<QObject *>(QStringLiteral("pasteTabsKeepButton")));
    QVERIFY(dialog->findChild<QObject *>(QStringLiteral("pasteTabsConvertButton")));
    QVERIFY(dialog->findChild<QObject *>(QStringLiteral("pasteTabsCancelButton")));

    dialog->setProperty("doNotAskAgain", true);
    QVERIFY(QMetaObject::invokeMethod(dialog, "finish", Q_ARG(bool, false)));
    QVERIFY(!fixture.settings.promptConvertTabsToSpaces());
    QTRY_VERIFY(!dialog->property("visible").toBool());
    QTRY_COMPARE(accepted.size(), 1);
    QCOMPARE(accepted.first().first().toString(), QStringLiteral("left\tright"));

    fixture.settings.setPromptConvertTabsToSpaces(true);
    terminal->requestPaste(QStringLiteral("left\tright"));
    QCOMPARE(requested.size(), 2);
    QTRY_VERIFY(dialog->property("visible").toBool());
    QVERIFY(QMetaObject::invokeMethod(dialog, "finish", Q_ARG(bool, true)));
    QTRY_COMPARE(accepted.size(), 2);
    QCOMPARE(accepted.last().first().toString(), QStringLiteral("left    right"));

    terminal->requestPaste(QStringLiteral("left\tright"));
    QCOMPARE(requested.size(), 3);
    QTRY_VERIFY(dialog->property("visible").toBool());
    QVERIFY(QMetaObject::invokeMethod(dialog, "reject"));
    QTRY_VERIFY(!dialog->property("visible").toBool());
    QCOMPARE(accepted.size(), 2);
}

void WindowManagerTest::nativeMarkdownSelectionPreview()
{
    Windows fixture;
    auto *window = fixture.open();
    QVERIFY(window);
    auto *terminal = window->property("terminal").value<TerminalView *>();
    QVERIFY(terminal);
    const auto session = fixture.manager.sessions(window)->currentSession();
    QVERIFY(session);
    session->feed("# Heading\r\n\r\n**Bold text**\r\n\r\n![diagram](https://assets.example/diagram.png)\r\n");
    terminal->selectAll();
    QTRY_VERIFY(terminal->hasSelection());
    const QString selected{terminal->selectedText()};
    QVERIFY(selected.contains(QStringLiteral("# Heading")));
    const QString selectionBefore{terminal->selectedText()};

    auto *action = window->findChild<QObject *>(QStringLiteral("renderSelectionNativelyAction"));
    QVERIFY(action);
    QVERIFY(action->property("enabled").toBool());
    QVERIFY(QMetaObject::invokeMethod(action, "trigger"));
    auto *dialog = window->findChild<QObject *>(QStringLiteral("markdownSelectionDialog"));
    QVERIFY(dialog);
    QTRY_VERIFY(dialog->property("visible").toBool());
    QCOMPARE(dialog->property("sourceText").toString(), selected);
    auto *preview = dialog->findChild<QObject *>(QStringLiteral("markdownSelectionText"));
    auto *sourceView = dialog->findChild<QObject *>(QStringLiteral("markdownSelectionSourceText"));
    auto *showSource = dialog->findChild<QObject *>(QStringLiteral("markdownSelectionShowSource"));
    QVERIFY(preview && sourceView && showSource);
    QCOMPARE(preview->property("textFormat").toInt(), int(Qt::MarkdownText));
    const QString safePreview{preview->property("text").toString()};
    QVERIFY(safePreview.contains(QStringLiteral("# Heading")));
    QVERIFY(safePreview.contains(QStringLiteral("**Bold text**")));
    QVERIFY(safePreview.contains(QStringLiteral("diagram")));
    QVERIFY(!safePreview.contains(QStringLiteral("https://assets.example")));
    QVERIFY(dialog->property("sourceText").toString().contains(QStringLiteral("https://assets.example")));

    dialog->setProperty("showSource", true);
    QCOMPARE(sourceView->property("textFormat").toInt(), int(Qt::PlainText));
    QCOMPARE(sourceView->property("text").toString().trimmed(), selected.trimmed());
    QVERIFY(!preview->property("text").toString().contains(QStringLiteral("https://assets.example")));
    QCOMPARE(terminal->selectedText(), selectionBefore);
    QVERIFY(QMetaObject::invokeMethod(dialog, "close"));
    QTRY_VERIFY(!dialog->property("visible").toBool());
}

void WindowManagerTest::terminalFileTransferQueue()
{
    Windows fixture;
    auto *window = fixture.open();
    QVERIFY(window);
    auto *session = fixture.manager.sessions(window)->currentSession();
    QVERIFY(session);
    const QByteArray contents{"review before save"};
    QByteArray packet{"\x1b]1337;File=inline=0;name="};
    packet += QByteArray("report.txt").toBase64();
    packet += ':';
    packet += contents.toBase64();
    packet += '\x07';
    QSignalSpy sessionTransfers(session, &Session::fileTransferReceived);
    session->feed(packet);
    QTRY_COMPARE(sessionTransfers.size(), 1);
    QCOMPARE(sessionTransfers.first().at(3).toInt(), contents.size());

    auto *action = window->findChild<QObject *>(QStringLiteral("terminalDownloadsAction"));
    QVERIFY(action);
    QTRY_VERIFY(action->property("enabled").toBool());
    const auto queued = window->property("terminalDownloads").toList();
    QCOMPARE(queued.size(), 1);
    QCOMPARE(queued.first().toMap().value(QStringLiteral("fileName")).toString(), QStringLiteral("report.txt"));
    QCOMPARE(queued.first().toMap().value(QStringLiteral("contents")).toByteArray(), contents);
    QCOMPARE(queued.first().toMap().value(QStringLiteral("byteCount")).toInt(), contents.size());
    const auto downloadId = queued.first().toMap().value(QStringLiteral("id")).toInt();
    QVERIFY(downloadId > 0);
    QVERIFY(QMetaObject::invokeMethod(action, "trigger"));

    auto *dialog = window->findChild<QObject *>(QStringLiteral("terminalDownloadsDialog"));
    QVERIFY(dialog);
    QTRY_VERIFY(dialog->property("visible").toBool());
    QCOMPARE(dialog->property("downloads").toList().size(), 1);
    const auto openButton = [&] { return findVisualItem(window->contentItem(), QStringLiteral("terminalDownloadOpenButton-0")); };
    const auto locateButton = [&] { return findVisualItem(window->contentItem(), QStringLiteral("terminalDownloadLocateButton-0")); };
    QTRY_VERIFY(openButton());
    QTRY_VERIFY(locateButton());
    QVERIFY(!openButton()->property("visible").toBool());
    QVERIFY(!locateButton()->property("visible").toBool());

    QTemporaryDir savedDestination;
    QVERIFY(savedDestination.isValid());
    const auto savedPath = QDir(savedDestination.path()).filePath(QStringLiteral("report.txt"));
    const auto savedUrl = QUrl::fromLocalFile(savedPath).toString();
    QVERIFY(fixture.manager.saveTerminalFileTransfer(QUrl(savedUrl), contents));
    QVERIFY(QMetaObject::invokeMethod(dialog, "saveCompleted", Q_ARG(int, downloadId), Q_ARG(QString, savedUrl)));
    QTRY_VERIFY(openButton() && openButton()->property("visible").toBool());
    QTRY_VERIFY(locateButton() && locateButton()->property("visible").toBool());
    QTRY_VERIFY(openButton() && openButton()->property("enabled").toBool());
    QTRY_VERIFY(locateButton() && locateButton()->property("enabled").toBool());
    QCOMPARE(window->property("terminalDownloads").toList().first().toMap().value(QStringLiteral("contents")).toByteArray(), QByteArray{});

    QVERIFY(QMetaObject::invokeMethod(dialog, "removeDownload", Q_ARG(int, 0)));
    QTRY_VERIFY(window->property("terminalDownloads").toList().isEmpty());
    QTRY_VERIFY(!action->property("enabled").toBool());

    for (int index = 0; index < 9; ++index) {
        QByteArray queuedPacket{"\x1b]1337;File=inline=0;name="};
        queuedPacket += QStringLiteral("item-%1.txt").arg(index).toUtf8().toBase64();
        queuedPacket += ':';
        queuedPacket += QByteArray("x").toBase64();
        queuedPacket += '\x07';
        session->feed(queuedPacket);
    }
    QTRY_COMPARE(window->property("terminalDownloads").toList().size(), 8);
    for (int index = 0; index < 8; ++index)
        QVERIFY(QMetaObject::invokeMethod(dialog, "removeDownload", Q_ARG(int, 0)));
    QTRY_VERIFY(window->property("terminalDownloads").toList().isEmpty());
    QVERIFY(QMetaObject::invokeMethod(dialog, "close"));
    QTRY_VERIFY(!dialog->property("visible").toBool());

    auto *inlineAction = window->findChild<QObject *>(QStringLiteral("inlineDocumentAction"));
    QVERIFY(inlineAction);
    QVERIFY(!inlineAction->property("enabled").toBool());
    QTemporaryDir inlineSourceDirectory;
    QVERIFY(inlineSourceDirectory.isValid());
    const auto markdownPath = QDir(inlineSourceDirectory.path()).filePath(QStringLiteral("review.md"));
    QFile markdownFile(markdownPath);
    QVERIFY(markdownFile.open(QIODevice::WriteOnly));
    QVERIFY(markdownFile.write("# Reviewed inline document\n") > 0);
    markdownFile.close();
    QImage inlineImage(16, 12, QImage::Format_ARGB32_Premultiplied);
    inlineImage.fill(Qt::cyan);
    const auto inlineImagePath = QDir(inlineSourceDirectory.path()).filePath(QStringLiteral("diagram.png"));
    QVERIFY(inlineImage.save(inlineImagePath, "PNG"));
    QImage oversizedImage(2049, 1, QImage::Format_ARGB32_Premultiplied);
    oversizedImage.fill(Qt::magenta);
    const auto oversizedImagePath = QDir(inlineSourceDirectory.path()).filePath(QStringLiteral("oversized.png"));
    QVERIFY(oversizedImage.save(oversizedImagePath, "PNG"));
    QByteArray markdown{"# Reviewed inline document\n\nA **wide** native reader.\n\n![Diagram](diagram.png)\n\n![Remote](https://example.test/remote.png)\n\n![Oversized](oversized.png)\n"};
    markdown += QByteArray(512, 'w') + '\n';
    QByteArray inlinePacket{"\x1b]1337;File=inline=1;type=text/markdown;mode=wide;name="};
    inlinePacket += markdownPath.toUtf8().toBase64();
    inlinePacket += ':';
    inlinePacket += markdown.toBase64();
    inlinePacket += '\x07';
    QSignalSpy sessionDocuments(session, &Session::inlineDocumentReceived);
    session->feed(inlinePacket);
    QTRY_COMPARE(sessionDocuments.size(), 1);
    QCOMPARE(sessionDocuments.first().at(1).toString(), markdownPath);
    QTRY_VERIFY(inlineAction->property("enabled").toBool());
    QVERIFY(!window->findChild<QObject *>(QStringLiteral("markdownSelectionDialog")));
    QVERIFY(QMetaObject::invokeMethod(inlineAction, "trigger"));
    auto *inlineDialog = window->findChild<QObject *>(QStringLiteral("markdownSelectionDialog"));
    QVERIFY(inlineDialog);
    QTRY_VERIFY(inlineDialog->property("visible").toBool());
    QVERIFY(inlineDialog->property("wideMode").toBool());
    QVERIFY(inlineDialog->property("sourceIsMarkdown").toBool());
    QVERIFY(inlineDialog->property("sourceIsSafe").toBool());
    QVERIFY(inlineDialog->property("sourceText").toString().contains(QStringLiteral("Reviewed inline document")));
    QCOMPARE(inlineDialog->property("inlineDocumentPath").toString(), markdownPath);
    QVERIFY(inlineDialog->property("inlineImageSession").value<QObject *>());
    QVERIFY(inlineDialog->property("sourceText").toString().contains(QStringLiteral("![Diagram](diagram.png)")));
    QVERIFY(!inlineDialog->property("inlineImageSession").value<QObject *>()->property("privatePane").toBool());
    QVERIFY(!inlineDialog->property("inlineImageSession").value<QObject *>()->property("hasSshInfo").toBool());
    QCOMPARE(inlineDialog->property("inlineImageSession").value<QObject *>()->property("launchContainerId").toString(), QString{});
    auto *inlinePreview = inlineDialog->findChild<QObject *>(QStringLiteral("markdownSelectionText"));
    QVERIFY(inlinePreview);
    QCOMPARE(inlinePreview->property("wrapMode").toInt(), 0); // TextEdit.NoWrap
    QVERIFY2(inlinePreview->property("text").toString().contains(QStringLiteral("kwing-inline-image:0")),
             qPrintable(inlinePreview->property("text").toString()));
    QCOMPARE(inlineDialog->property("inlineImageReferences").toList().size(), 2);
    QVERIFY(inlinePreview->property("text").toString().contains(QStringLiteral("https://example.test/remote.png")));
    QVERIFY(QMetaObject::invokeMethod(inlinePreview, "linkActivated", Q_ARG(QString, QStringLiteral("kwing-inline-image:0"))));
    auto *imagePopover = inlineDialog->findChild<QObject *>(QStringLiteral("inlineImagePopover"));
    QVERIFY(imagePopover);
    QTRY_VERIFY(imagePopover->property("visible").toBool());
    auto *previewImage = imagePopover->findChild<QObject *>(QStringLiteral("inlineImagePreview"));
    QVERIFY(previewImage);
    QVERIFY(previewImage->property("source").toString().startsWith(QStringLiteral("data:image/png;base64,")));
    QVERIFY(QMetaObject::invokeMethod(imagePopover, "close"));
    QTRY_VERIFY(!imagePopover->property("visible").toBool());
    QVERIFY(QMetaObject::invokeMethod(inlineDialog, "openInlineImage", Q_ARG(QString, QStringLiteral("kwing-inline-image:1"))));
    QTRY_VERIFY(imagePopover->property("visible").toBool());
    QCOMPARE(previewImage->property("source").toString(), QString{});
    auto *previewError = imagePopover->findChild<QObject *>(QStringLiteral("inlineImagePreviewError"));
    QVERIFY(previewError);
    QVERIFY(previewError->property("text").toString().contains(QStringLiteral("dimensions")));
    QVERIFY(QMetaObject::invokeMethod(imagePopover, "close"));
    QTRY_VERIFY(!imagePopover->property("visible").toBool());
    auto *inlineScroll = inlineDialog->findChild<QObject *>(QStringLiteral("inlineDocumentScrollView"));
    QVERIFY(inlineScroll);
    QTRY_VERIFY(inlineScroll->property("contentWidth").toReal() > inlineScroll->property("availableWidth").toReal());
    QVERIFY(QMetaObject::invokeMethod(inlineDialog, "close"));
    QTRY_VERIFY(!inlineDialog->property("visible").toBool());

    session->setPrivatePane(true);
    QTRY_VERIFY(!inlineAction->property("enabled").toBool());
    QByteArray privatePacket{"\x1b]1337;File=inline=1;type=text/markdown;name="};
    privatePacket += QByteArray("private.md").toBase64();
    privatePacket += ':';
    privatePacket += QByteArray("# Private document").toBase64();
    privatePacket += '\x07';
    session->feed(privatePacket);
    session->setPrivatePane(false);
    QTRY_VERIFY(!inlineAction->property("enabled").toBool());

    QTemporaryDir destination;
    QVERIFY(destination.isValid());
    const auto outputPath = QDir(destination.path()).filePath(QStringLiteral("report.txt"));
    QVERIFY(fixture.manager.saveTerminalFileTransfer(QUrl::fromLocalFile(outputPath), contents));
    QFile output(outputPath);
    QVERIFY(output.open(QIODevice::ReadOnly));
    QCOMPARE(output.readAll(), contents);
    QVERIFY(!fixture.manager.saveTerminalFileTransfer(QUrl(QStringLiteral("https://example.invalid/report.txt")), contents));
    QVERIFY(!fixture.manager.saveTerminalFileTransfer(QUrl::fromLocalFile(outputPath), QByteArray(16 * 1024 * 1024 + 1, 'x')));
    const auto suggested = fixture.manager.terminalFileTransferDefaultUrl(QStringLiteral("../report.txt"));
    QCOMPARE(QFileInfo(suggested.toLocalFile()).fileName(), QStringLiteral("report.txt"));
}

void WindowManagerTest::workspaceSetRoundTrip()
{
    Windows fixture;
    auto *first = fixture.open();
    QVERIFY(first);
    auto *firstModel = fixture.manager.sessions(first);
    QVERIFY(firstModel);
    first->setGeometry(80, 70, 920, 620);

    auto *second = fixture.open();
    QVERIFY(second);
    auto *secondModel = fixture.manager.sessions(second);
    QVERIFY(secondModel);
    second->setGeometry(180, 130, 840, 560);

    const auto name = QStringLiteral("Two window parity set");
    QVERIFY(fixture.manager.saveWorkspaceSet(name, {}));
    const auto entries = fixture.manager.workspaceSetEntries();
    QCOMPARE(entries.size(), 1);
    const auto review = fixture.manager.reviewWorkspaceSet(name);
    QVERIFY(review.value(QStringLiteral("valid")).toBool());
    QCOMPARE(review.value(QStringLiteral("windows")).toList().size(), 2);
    QCOMPARE(review.value(QStringLiteral("tabs")).toInt(), 2);
    QCOMPARE(review.value(QStringLiteral("panes")).toInt(), 2);
    QVERIFY(review.value(QStringLiteral("revision")).toString().size() == 64);
    const auto revision = review.value(QStringLiteral("revision")).toString();
    const auto savedWindows = review.value(QStringLiteral("windows")).toList();
    QVERIFY(savedWindows.constFirst().toMap().value(QStringLiteral("width")).toInt() > 0);
    QVERIFY(savedWindows.constFirst().toMap().value(QStringLiteral("height")).toInt() > 0);

    QVERIFY(!fixture.manager.saveWorkspaceSet(name, {}));
    QVERIFY(!fixture.manager.saveWorkspaceSet(name, revision + QStringLiteral("stale")));
    QVERIFY(fixture.manager.saveWorkspaceSet(name, revision));
    const auto replacedReview = fixture.manager.reviewWorkspaceSet(name);
    QVERIFY(replacedReview.value(QStringLiteral("valid")).toBool());
    const auto currentRevision = replacedReview.value(QStringLiteral("revision")).toString();

    QVERIFY(!fixture.manager.restoreWorkspaceSet(name, currentRevision + QStringLiteral("stale"), false));
    firstModel->currentSession()->setPrivatePane(true);
    QVERIFY(!fixture.manager.saveWorkspaceSet(QStringLiteral("Private panes must not be saved"), {}));
    firstModel->currentSession()->setPrivatePane(false);

    QVERIFY(fixture.manager.restoreWorkspaceSet(name, currentRevision, false));
    QCOMPARE(fixture.manager.count(), 4);
    int restoredWindows = 0;
    for (auto *topLevel : QGuiApplication::topLevelWindows()) {
        auto *window = qobject_cast<QQuickWindow *>(topLevel);
        auto *model = fixture.manager.sessions(window);
        if (!model || window == first || window == second) continue;
        ++restoredWindows;
        QCOMPARE(model->count(), 1);
        QVERIFY(!model->hasPrivatePanes());
    }
    QCOMPARE(restoredWindows, 2);

    QVERIFY(!fixture.manager.removeWorkspaceSet(name, currentRevision + QStringLiteral("stale")));
    QVERIFY(fixture.manager.removeWorkspaceSet(name, currentRevision));
    QVERIFY(fixture.manager.workspaceSetEntries().isEmpty());
}

void WindowManagerTest::workspaceSetPortableTemplate()
{
    Windows fixture;
    auto *first = fixture.open();
    auto *second = fixture.open();
    QVERIFY(first && second);
    const auto originalName = QStringLiteral("Portable source set");
    QVERIFY(fixture.manager.saveWorkspaceSet(originalName, {}));
    const auto originalReview = fixture.manager.reviewWorkspaceSet(originalName);
    QVERIFY(originalReview.value(QStringLiteral("valid")).toBool());

    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto file = QUrl::fromLocalFile(directory.filePath(QStringLiteral("portable-set.json")));
    const auto malformedFile = QUrl::fromLocalFile(directory.filePath(QStringLiteral("malformed-set.json")));
    QFile malformed(malformedFile.toLocalFile());
    QVERIFY(malformed.open(QIODevice::WriteOnly));
    const QByteArray malformedBytes = QByteArrayLiteral("{\"format\":\"unknown\",\"version\":1,\"windows\":[{}]}");
    QCOMPARE(malformed.write(malformedBytes), malformedBytes.size());
    malformed.close();
    QVERIFY(!fixture.manager.reviewWorkspaceSetImport(QStringLiteral("Malformed import"), malformedFile)
                 .value(QStringLiteral("valid")).toBool());
    const auto oversizedFile = QUrl::fromLocalFile(directory.filePath(QStringLiteral("oversized-set.json")));
    QFile oversized(oversizedFile.toLocalFile());
    QVERIFY(oversized.open(QIODevice::WriteOnly));
    const QByteArray oversizedBytes(5 * 1024 * 1024, ' ');
    QCOMPARE(oversized.write(oversizedBytes), oversizedBytes.size());
    oversized.close();
    QVERIFY(!fixture.manager.reviewWorkspaceSetImport(QStringLiteral("Oversized import"), oversizedFile)
                 .value(QStringLiteral("valid")).toBool());

    QVERIFY(fixture.manager.exportWorkspaceSet(originalName, originalReview.value(QStringLiteral("revision")).toString(), file));
    QFile exported(file.toLocalFile());
    QVERIFY(exported.open(QIODevice::ReadOnly));
    auto portable = QJsonDocument::fromJson(exported.readAll()).object();
    exported.close();
    QCOMPARE(portable.value(QStringLiteral("format")).toString(), QStringLiteral("kwing-workspace-set"));
    QCOMPARE(portable.value(QStringLiteral("version")).toInt(), 1);
    auto windows = portable.value(QStringLiteral("windows")).toArray();
    QCOMPARE(windows.size(), 2);
    const auto symlinkPath = directory.filePath(QStringLiteral("linked-set.json"));
    if (QFile::link(file.toLocalFile(), symlinkPath)) {
        QVERIFY(!fixture.manager.reviewWorkspaceSetImport(QStringLiteral("Linked import"), QUrl::fromLocalFile(symlinkPath))
                     .value(QStringLiteral("valid")).toBool());
    }
    auto firstPortableWindow = windows.first().toObject();
    auto firstLayout = firstPortableWindow.value(QStringLiteral("layout")).toObject();
    QVERIFY(!firstPortableWindow.contains(QStringLiteral("geometry")));
    QVERIFY(!firstPortableWindow.contains(QStringLiteral("screen")));
    QVERIFY(!firstPortableWindow.contains(QStringLiteral("state")));
    firstLayout.insert(QStringLiteral("command"), QStringLiteral("must be discarded"));
    firstPortableWindow.insert(QStringLiteral("layout"), firstLayout);
    windows[0] = firstPortableWindow;
    portable.insert(QStringLiteral("windows"), windows);
    portable.insert(QStringLiteral("command"), QStringLiteral("must also be discarded"));
    const auto portableBytes = QJsonDocument(portable).toJson(QJsonDocument::Compact);
    QVERIFY(exported.open(QIODevice::WriteOnly | QIODevice::Truncate));
    QCOMPARE(exported.write(portableBytes), portableBytes.size());
    exported.close();

    const auto importedName = QStringLiteral("Portable imported set");
    const int windowsBeforeImport = fixture.manager.count();
    auto importReview = fixture.manager.reviewWorkspaceSetImport(importedName, file);
    QVERIFY(importReview.value(QStringLiteral("valid")).toBool());
    QVERIFY(!importReview.value(QStringLiteral("exists")).toBool());
    QCOMPARE(importReview.value(QStringLiteral("windows")).toList().size(), 2);
    QVERIFY(fixture.manager.importWorkspaceSet(importedName, file, importReview.value(QStringLiteral("revision")).toString(), false));
    QCOMPARE(fixture.manager.count(), windowsBeforeImport);

    auto importedReview = fixture.manager.reviewWorkspaceSet(importedName);
    QVERIFY(importedReview.value(QStringLiteral("valid")).toBool());
    QCOMPARE(importedReview.value(QStringLiteral("windows")).toList().size(), 2);
    const auto sanitizedFile = QUrl::fromLocalFile(directory.filePath(QStringLiteral("sanitized-set.json")));
    QVERIFY(fixture.manager.exportWorkspaceSet(importedName, importedReview.value(QStringLiteral("revision")).toString(), sanitizedFile));
    QFile sanitized(sanitizedFile.toLocalFile());
    QVERIFY(sanitized.open(QIODevice::ReadOnly));
    const auto sanitizedWindows = QJsonDocument::fromJson(sanitized.readAll()).object().value(QStringLiteral("windows")).toArray();
    QVERIFY(!sanitizedWindows.first().toObject().value(QStringLiteral("layout")).toObject().contains(QStringLiteral("command")));

    auto replacementReview = fixture.manager.reviewWorkspaceSetImport(importedName, file);
    QVERIFY(replacementReview.value(QStringLiteral("valid")).toBool());
    QVERIFY(replacementReview.value(QStringLiteral("exists")).toBool());
    QVERIFY(!fixture.manager.importWorkspaceSet(importedName, file, replacementReview.value(QStringLiteral("revision")).toString(), false));

    portable.insert(QStringLiteral("changed"), true);
    const auto changedBytes = QJsonDocument(portable).toJson(QJsonDocument::Compact);
    QVERIFY(exported.open(QIODevice::WriteOnly | QIODevice::Truncate));
    QCOMPARE(exported.write(changedBytes), changedBytes.size());
    exported.close();
    QVERIFY(!fixture.manager.importWorkspaceSet(importedName, file, replacementReview.value(QStringLiteral("revision")).toString(), true));

    QVERIFY(exported.open(QIODevice::WriteOnly | QIODevice::Truncate));
    QCOMPARE(exported.write(portableBytes), portableBytes.size());
    exported.close();
    replacementReview = fixture.manager.reviewWorkspaceSetImport(importedName, file);
    QVERIFY(fixture.manager.importWorkspaceSet(importedName, file, replacementReview.value(QStringLiteral("revision")).toString(), true));
    importedReview = fixture.manager.reviewWorkspaceSet(importedName);
    QVERIFY(fixture.manager.restoreWorkspaceSet(importedName, importedReview.value(QStringLiteral("revision")).toString(), false));
    QCOMPARE(fixture.manager.count(), windowsBeforeImport + 2);
    importedReview = fixture.manager.reviewWorkspaceSet(importedName);
    QVERIFY(fixture.manager.removeWorkspaceSet(importedName, importedReview.value(QStringLiteral("revision")).toString()));
    const auto sourceReview = fixture.manager.reviewWorkspaceSet(originalName);
    QVERIFY(fixture.manager.removeWorkspaceSet(originalName, sourceReview.value(QStringLiteral("revision")).toString()));
}

void WindowManagerTest::workspacePlanMultiplexerReattach()
{
#if !defined(Q_OS_UNIX)
    QSKIP("The fake tmux provider test requires a Unix executable script.");
#else
    Windows fixture;
    auto *window = fixture.open();
    QVERIFY(window);
    auto *model = fixture.manager.sessions(window);
    QVERIFY(model);

    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto binary = directory.filePath(QStringLiteral("tmux"));
    QFile script(binary);
    QVERIFY(script.open(QIODevice::WriteOnly));
    const QByteArray contents = QByteArrayLiteral(
        "#!/bin/sh\n"
        "case \"$1\" in\n"
        "  has-session) [ \"$3\" = \"=parity-session\" ] ;;\n"
        "  list-sessions) printf 'parity-session|1|0\\n' ;;\n"
        "  list-panes) [ \"$4\" = \"=parity-session\" ] && printf '%%1|0|0|1\\n%%2|0|1|0\\n' ;;\n"
        "  capture-pane) case \"$4\" in %1) printf 'KWI_TMUX_SESSION_PREVIEW_%s\\n' \"$(date +%s%N)\" ;; %2) printf 'KWI_TMUX_SECOND_PANE_PREVIEW\\n' ;; *) exit 2 ;; esac ;;\n"
        "  attach-session) printf 'KWI_TMUX_ATTACH_REVIEWED\\r\\n'; exec /bin/cat ;;\n"
        "  *) exit 2 ;;\n"
        "esac\n");
    QCOMPARE(script.write(contents), contents.size());
    script.close();
    QVERIFY(script.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner));
    const auto zellijBinary = directory.filePath(QStringLiteral("zellij"));
    QFile zellijScript(zellijBinary);
    QVERIFY(zellijScript.open(QIODevice::WriteOnly));
    const QByteArray zellijContents = QByteArrayLiteral(
        "#!/bin/sh\n"
        "case \"$1\" in\n"
        "  list-sessions) printf 'parity-zellij [Created 2m ago]\\nresurrect-zellij [Created 1h ago] (EXITED - attach to resurrect)\\n' ;;\n"
        "  --session) if [ \"$3\" = \"action\" ] && [ \"$4\" = \"list-panes\" ] && [ \"$2\" = \"parity-zellij\" ]; then printf '[{\"id\":1,\"is_plugin\":false,\"is_focused\":false,\"title\":\"shell one\",\"tab_id\":0,\"tab_name\":\"main\",\"exited\":false},{\"id\":2,\"is_plugin\":false,\"is_focused\":true,\"title\":\"shell two\",\"tab_id\":1,\"tab_name\":\"logs\",\"exited\":false},{\"id\":3,\"is_plugin\":true,\"is_focused\":false,\"title\":\"plugin\",\"tab_id\":0,\"tab_name\":\"main\",\"exited\":false}]'; elif [ \"$3\" = \"action\" ] && [ \"$4\" = \"dump-screen\" ] && [ \"$2\" = \"parity-zellij\" ] && [ \"$5\" = \"--pane-id\" ]; then case \"$6\" in 1) printf 'KWI_ZELLIJ_FIRST_PANE_PREVIEW\\n' ;; 2) printf 'KWI_ZELLIJ_SESSION_PREVIEW\\n' ;; *) exit 2 ;; esac; else exit 2; fi ;;\n"
        "  attach) case \"$2\" in parity-zellij|resurrect-zellij) printf 'KWI_ZELLIJ_RESURRECT_REVIEWED\\r\\n'; exec /bin/cat ;; esac; exit 1 ;;\n"
        "  *) exit 2 ;;\n"
        "esac\n");
    QCOMPARE(zellijScript.write(zellijContents), zellijContents.size());
    zellijScript.close();
    QVERIFY(zellijScript.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner));

    const bool pathWasSet = qEnvironmentVariableIsSet("PATH");
    const QByteArray originalPath = qgetenv("PATH");
    qputenv("PATH", (directory.path() + QDir::listSeparator() + QString::fromLocal8Bit(originalPath)).toLocal8Bit());
    struct RestorePath {
        bool wasSet;
        QByteArray oldPath;
        ~RestorePath()
        {
            if (wasSet) qputenv("PATH", oldPath);
            else qunsetenv("PATH");
        }
    } restorePath{pathWasSet, originalPath};

    QVERIFY(WorkflowStore::muxSessionExists(QStringLiteral("parity-session")));
    QVERIFY(!WorkflowStore::muxSessionExists(QStringLiteral("absent-session")));
    QVERIFY(WorkflowStore::muxCommand(QStringLiteral("bad;session"), false).isEmpty());
    QCOMPARE(WorkflowStore::zellijCommand(QStringLiteral("resurrect-zellij")),
             QStringList({QStringLiteral("zellij"), QStringLiteral("attach"), QStringLiteral("resurrect-zellij")}));
    QVERIFY(WorkflowStore::zellijSessionExists(QStringLiteral("resurrect-zellij")));
    QVERIFY(!WorkflowStore::zellijSessionExists(QStringLiteral("absent-zellij")));
    QVERIFY(WorkflowStore::zellijCommand(QStringLiteral("-not-a-session")).isEmpty());

    const auto name = QStringLiteral("Reviewed tmux reattach");
    QVERIFY(model->saveWorkspace(name));
    const auto source = model->reviewWorkspace(name);
    QVERIFY(source.value(QStringLiteral("valid")).toBool());
    const auto sourceRevision = source.value(QStringLiteral("revision")).toString();

    auto *action = window->findChild<QObject *>(QStringLiteral("workspacesAction"));
    QVERIFY(action && QMetaObject::invokeMethod(action, "trigger"));
    auto *dialog = window->findChild<QObject *>(QStringLiteral("workspacesDialog"));
    QVERIFY(dialog);
    QTRY_VERIFY(dialog->property("visible").toBool());
    QVERIFY(QMetaObject::invokeMethod(dialog, "refresh", Q_ARG(QString, name)));
    QVERIFY(QMetaObject::invokeMethod(dialog, "customize"));
    auto *probe = dialog->findChild<QObject *>(QStringLiteral("workspaceMuxProbe"));
    auto *attachChoice = dialog->findChild<QObject *>(QStringLiteral("attachMuxToWorkspace"));
    auto *providerChoice = dialog->findChild<QObject *>(QStringLiteral("workspaceMuxProvider"));
    auto *sessionChoice = dialog->findChild<QObject *>(QStringLiteral("workspaceMuxSession"));
    auto *paneChoice = dialog->findChild<QObject *>(QStringLiteral("workspaceMuxPane"));
    QVERIFY(probe && attachChoice && providerChoice && sessionChoice && paneChoice);
    const auto paneRows = source.value(QStringLiteral("panes")).toList();
    QCOMPARE(paneRows.size(), 1);
    QVERIFY(QMetaObject::invokeMethod(dialog, "selectPane", Q_ARG(QVariant, paneRows.constFirst())));
    const auto hasDiscoveredSession = [probe] {
        const auto sessions = probe->property("sessions").toList();
        return std::any_of(sessions.cbegin(), sessions.cend(), [](const QVariant &entry) {
            return entry.toMap().value(QStringLiteral("name")).toString() == QLatin1String("parity-session");
        });
    };
    QTRY_VERIFY_WITH_TIMEOUT(hasDiscoveredSession(), 3000);
    auto *previewButton = dialog->findChild<QObject *>(QStringLiteral("previewWorkspaceMuxSession"));
    auto *followButton = dialog->findChild<QObject *>(QStringLiteral("followWorkspaceMuxPane"));
    auto *previewText = dialog->findChild<QObject *>(QStringLiteral("workspaceMultiplexerSessionPreview"));
    QVERIFY(previewButton && followButton && previewText);
    const auto tmuxRows = probe->property("sessions").toList();
    int liveTmuxIndex = -1;
    for (qsizetype i = 0; i < tmuxRows.size(); ++i) {
        if (tmuxRows.at(i).toMap().value(QStringLiteral("name")).toString() == QLatin1String("parity-session")) liveTmuxIndex = static_cast<int>(i);
    }
    QVERIFY(liveTmuxIndex >= 0);
    QVERIFY(dialog->setProperty("requestedMuxSession", QStringLiteral("parity-session")));
    QVERIFY(sessionChoice->setProperty("currentIndex", liveTmuxIndex));
    QVERIFY(QMetaObject::invokeMethod(dialog, "discoverMuxPanes"));
    QVERIFY(attachChoice->setProperty("checked", true));
    QTRY_COMPARE_WITH_TIMEOUT(probe->property("panes").toList().size(), 2, 3000);
    QTRY_VERIFY(previewButton->property("visible").toBool());
    QVERIFY(QMetaObject::invokeMethod(previewButton, "click"));
    QTRY_VERIFY_WITH_TIMEOUT(probe->property("previewReady").toBool(), 3000);
    QVERIFY(probe->property("previewText").toString().contains(QStringLiteral("KWI_TMUX_SESSION_PREVIEW")));
    QCOMPARE(previewText->property("text").toString(), probe->property("previewText").toString());
    QVERIFY(QMetaObject::invokeMethod(previewButton, "click"));
    QVERIFY(probe->property("previewText").toString().isEmpty());
    QTRY_VERIFY(followButton->property("visible").toBool());
    QVERIFY(QMetaObject::invokeMethod(followButton, "click"));
    QTRY_VERIFY_WITH_TIMEOUT(probe->property("previewReady").toBool(), 3000);
    const auto firstLivePreview = probe->property("previewText").toString();
    QVERIFY(firstLivePreview.contains(QStringLiteral("KWI_TMUX_SESSION_PREVIEW")));
    QTRY_VERIFY_WITH_TIMEOUT(probe->property("previewText").toString() != firstLivePreview, 3000);
    QVERIFY(probe->property("previewLive").toBool());
    QVERIFY(QMetaObject::invokeMethod(followButton, "click"));
    QVERIFY(!probe->property("previewLive").toBool());
    QVERIFY(!probe->property("previewText").toString().isEmpty());
    QVERIFY(QMetaObject::invokeMethod(previewButton, "click"));
    QVERIFY(probe->property("previewText").toString().isEmpty());
    QVERIFY(paneChoice->setProperty("currentIndex", 1));
    QVERIFY(QMetaObject::invokeMethod(previewButton, "click"));
    QTRY_VERIFY_WITH_TIMEOUT(probe->property("previewReady").toBool(), 3000);
    QVERIFY(probe->property("previewText").toString().contains(QStringLiteral("KWI_TMUX_SECOND_PANE_PREVIEW")));
    QVERIFY(QMetaObject::invokeMethod(previewButton, "click"));
    QVERIFY(probe->property("previewText").toString().isEmpty());

    QVERIFY(providerChoice->setProperty("currentIndex", 1));
    QVERIFY(QMetaObject::invokeMethod(dialog, "discoverMux"));
    const auto hasExitedZellijSession = [probe] {
        const auto sessions = probe->property("zellijSessions").toList();
        return std::any_of(sessions.cbegin(), sessions.cend(), [](const QVariant &entry) {
            const auto row = entry.toMap();
            return row.value(QStringLiteral("name")).toString() == QLatin1String("resurrect-zellij")
                && row.value(QStringLiteral("exited")).toBool();
        });
    };
    QTRY_VERIFY_WITH_TIMEOUT(hasExitedZellijSession(), 3000);
    const auto zellijRows = probe->property("zellijSessions").toList();
    int liveZellijIndex = -1;
    for (qsizetype i = 0; i < zellijRows.size(); ++i) {
        if (zellijRows.at(i).toMap().value(QStringLiteral("name")).toString() == QLatin1String("parity-zellij")) liveZellijIndex = static_cast<int>(i);
    }
    QVERIFY(liveZellijIndex >= 0);
    QVERIFY(providerChoice->setProperty("currentIndex", 1));
    QVERIFY(dialog->setProperty("requestedMuxSession", QStringLiteral("parity-zellij")));
    QVERIFY(sessionChoice->setProperty("currentIndex", liveZellijIndex));
    QVERIFY(QMetaObject::invokeMethod(dialog, "discoverMuxPanes"));
    QVERIFY(attachChoice->setProperty("checked", true));
    QTRY_COMPARE_WITH_TIMEOUT(probe->property("panes").toList().size(), 2, 3000);
    QCOMPARE(paneChoice->property("currentIndex").toInt(), 1);
    QTRY_VERIFY(previewButton->property("visible").toBool());
    QVERIFY(QMetaObject::invokeMethod(previewButton, "click"));
    QTRY_VERIFY_WITH_TIMEOUT(probe->property("previewReady").toBool(), 3000);
    QVERIFY(probe->property("previewText").toString().contains(QStringLiteral("KWI_ZELLIJ_SESSION_PREVIEW")));
    QVERIFY(previewText->property("visible").toBool());
    QCOMPARE(previewText->property("text").toString(), probe->property("previewText").toString());
    QVERIFY(QMetaObject::invokeMethod(previewButton, "click"));
    QVERIFY(!probe->property("previewReady").toBool());
    QVERIFY(probe->property("previewText").toString().isEmpty());
    QVERIFY(paneChoice->setProperty("currentIndex", 0));
    QVERIFY(QMetaObject::invokeMethod(previewButton, "click"));
    QTRY_VERIFY_WITH_TIMEOUT(probe->property("previewReady").toBool(), 3000);
    QVERIFY(probe->property("previewText").toString().contains(QStringLiteral("KWI_ZELLIJ_FIRST_PANE_PREVIEW")));
    QVERIFY(QMetaObject::invokeMethod(previewButton, "click"));
    QVERIFY(QMetaObject::invokeMethod(dialog, "close"));
    QTRY_VERIFY(!dialog->property("visible").toBool());

    const QVariantList choices{QVariantMap{{QStringLiteral("key"), QStringLiteral("1:1")},
                                           {QStringLiteral("muxSession"), QStringLiteral("parity-session")}}};
    const auto plan = model->reviewWorkspacePlan(name, sourceRevision, choices);
    QVERIFY(plan.value(QStringLiteral("valid")).toBool());
    QCOMPARE(plan.value(QStringLiteral("muxAttachments")).toInt(), 1);
    QVERIFY(plan.value(QStringLiteral("panes")).toList().constFirst().toMap().value(QStringLiteral("description")).toString()
                .contains(QStringLiteral("parity-session")));
    const int sessionsBefore = model->count();
    QVERIFY(model->restoreWorkspacePlan(name, sourceRevision, plan.value(QStringLiteral("planRevision")).toString(), choices, false));
    QCOMPARE(model->count(), sessionsBefore + 1);
    auto *attached = model->currentSession();
    QVERIFY(attached);
    const auto hasAttachMarker = [attached] {
        bool complete{false};
        return attached->recentHistorySample(complete).contains(QStringLiteral("KWI_TMUX_ATTACH_REVIEWED")) && complete;
    };
    QTRY_VERIFY_WITH_TIMEOUT(hasAttachMarker(), 5000);

    const QVariantList zellijChoices{QVariantMap{{QStringLiteral("key"), QStringLiteral("1:1")},
                                                 {QStringLiteral("muxProvider"), QStringLiteral("zellij")},
                                                 {QStringLiteral("muxSession"), QStringLiteral("resurrect-zellij")}}};
    const auto zellijPlan = model->reviewWorkspacePlan(name, sourceRevision, zellijChoices);
    QVERIFY(zellijPlan.value(QStringLiteral("valid")).toBool());
    QCOMPARE(zellijPlan.value(QStringLiteral("muxAttachments")).toInt(), 1);
    QVERIFY(zellijPlan.value(QStringLiteral("panes")).toList().constFirst().toMap().value(QStringLiteral("description")).toString()
                .contains(QStringLiteral("resurrect-zellij")));
    const int sessionsBeforeResurrection = model->count();
    QVERIFY(model->restoreWorkspacePlan(name, sourceRevision, zellijPlan.value(QStringLiteral("planRevision")).toString(), zellijChoices, false));
    QCOMPARE(model->count(), sessionsBeforeResurrection + 1);
    auto *resurrected = model->currentSession();
    QVERIFY(resurrected);
    const auto hasResurrectionMarker = [resurrected] {
        bool complete{false};
        return resurrected->recentHistorySample(complete).contains(QStringLiteral("KWI_ZELLIJ_RESURRECT_REVIEWED")) && complete;
    };
    QTRY_VERIFY_WITH_TIMEOUT(hasResurrectionMarker(), 5000);

    const QVariantList missingChoices{QVariantMap{{QStringLiteral("key"), QStringLiteral("1:1")},
                                                  {QStringLiteral("muxSession"), QStringLiteral("absent-session")}}};
    const auto changedPlan = model->reviewWorkspacePlan(name, sourceRevision, missingChoices);
    QVERIFY(changedPlan.value(QStringLiteral("valid")).toBool());
    const int sessionsAfterAttach = model->count();
    QVERIFY(!model->restoreWorkspacePlan(name, sourceRevision, changedPlan.value(QStringLiteral("planRevision")).toString(), missingChoices, false));
    QCOMPARE(model->count(), sessionsAfterAttach);
    model->closeAll(true);
#endif
}

void WindowManagerTest::workspaceLivePanePreview()
{
    Windows fixture;
    auto *window = fixture.open();
    QVERIFY(window);
    auto *model = fixture.manager.sessions(window);
    QVERIFY(model && model->currentSession());
    auto *session = model->currentSession();
    const auto marker = QStringLiteral("KWI_LIVE_WORKSPACE_PREVIEW");
    QVERIFY(session->pasteApprovedText(marker + QLatin1Char('\n')));
    const auto hasMarker = [session, marker] {
        bool complete{false};
        return session->recentHistorySample(complete).contains(marker) && complete;
    };
    QTRY_VERIFY_WITH_TIMEOUT(hasMarker(), 5000);

    const auto sourceName = QStringLiteral("Live preview source");
    QVERIFY(fixture.manager.saveWorkspaceSet(sourceName, {}));
    const auto sourceReview = fixture.manager.reviewWorkspaceSet(sourceName);
    QVERIFY(sourceReview.value(QStringLiteral("valid")).toBool());
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto file = QUrl::fromLocalFile(directory.filePath(QStringLiteral("preview-template.json")));
    QVERIFY(fixture.manager.exportWorkspaceSet(sourceName, sourceReview.value(QStringLiteral("revision")).toString(), file));

    const auto targetName = QStringLiteral("Live preview target");
    auto importReview = fixture.manager.reviewWorkspaceSetImport(targetName, file);
    QVERIFY(fixture.manager.importWorkspaceSet(targetName, file, importReview.value(QStringLiteral("revision")).toString(), false));
    auto targetReview = fixture.manager.reviewWorkspaceSet(targetName);
    QVERIFY(fixture.manager.switchWorkspaceSet(targetName, targetReview.value(QStringLiteral("revision")).toString(), false));
    QTRY_VERIFY(!window->isVisible());
    QCOMPARE(fixture.manager.sessions(window)->currentSession(), session);

    const auto entries = fixture.manager.workspaceSetEntries();
    const auto live = std::ranges::find_if(entries, [](const QVariant &entry) {
        return entry.toMap().value(QStringLiteral("kind")).toString() == QLatin1String("live");
    });
    QVERIFY(live != entries.cend());
    const auto liveName = live->toMap().value(QStringLiteral("name")).toString();
    auto liveReview = fixture.manager.reviewWorkspaceSet(liveName);
    QVERIFY(liveReview.value(QStringLiteral("valid")).toBool());
    const auto windows = liveReview.value(QStringLiteral("windows")).toList();
    QCOMPARE(windows.size(), 1);
    const auto panes = windows.constFirst().toMap().value(QStringLiteral("review")).toMap().value(QStringLiteral("panes")).toList();
    QCOMPARE(panes.size(), 1);
    const auto paneId = panes.constFirst().toMap().value(QStringLiteral("paneId")).toString();
    QVERIFY(!paneId.isEmpty());
    const auto revision = liveReview.value(QStringLiteral("revision")).toString();
    QVERIFY(!fixture.manager.previewLiveWorkspacePane(liveName, revision, paneId, false).value(QStringLiteral("valid")).toBool());
    const auto preview = fixture.manager.previewLiveWorkspacePane(liveName, revision, paneId, true);
    QVERIFY(preview.value(QStringLiteral("valid")).toBool());
    QVERIFY(preview.value(QStringLiteral("text")).toString().contains(marker));
    QCOMPARE(fixture.manager.sessions(window)->currentSession(), session);
    QVERIFY(session->state() == Session::State::Running);

    QQuickWindow *visibleWindow{nullptr};
    for (auto *topLevel : QGuiApplication::topLevelWindows()) {
        auto *candidate = qobject_cast<QQuickWindow *>(topLevel);
        if (candidate && candidate->isVisible() && fixture.manager.sessions(candidate)) visibleWindow = candidate;
    }
    QVERIFY(visibleWindow);
    auto *workspacesAction = visibleWindow->findChild<QObject *>(QStringLiteral("workspacesAction"));
    QVERIFY(workspacesAction && QMetaObject::invokeMethod(workspacesAction, "trigger"));
    auto *workspaceDialog = visibleWindow->findChild<QObject *>(QStringLiteral("workspacesDialog"));
    QVERIFY(workspaceDialog);
    QTRY_VERIFY(workspaceDialog->property("visible").toBool());
    auto *setDialog = workspaceDialog->findChild<QObject *>(QStringLiteral("workspaceSetDialog"));
    QVERIFY(setDialog);
    QVERIFY(QMetaObject::invokeMethod(setDialog, "open"));
    QTRY_VERIFY(setDialog->property("visible").toBool());
    QVERIFY(QMetaObject::invokeMethod(setDialog, "refreshSets", Q_ARG(QString, liveName)));
    QVERIFY(setDialog->property("selectedSetIsLive").toBool());
    QVERIFY(QMetaObject::invokeMethod(setDialog, "toggleLivePanePreview", Q_ARG(QString, paneId)));
    const auto previewMap = setDialog->property("livePanePreviews");
    const auto shownText = previewMap.metaType() == QMetaType::fromType<QJSValue>()
        ? previewMap.value<QJSValue>().property(paneId).toString() : previewMap.toMap().value(paneId).toString();
    QVERIFY(shownText.contains(marker));
    QVERIFY(QMetaObject::invokeMethod(setDialog, "toggleLivePanePreview", Q_ARG(QString, paneId)));
    QVERIFY(QMetaObject::invokeMethod(setDialog, "close"));
    QVERIFY(QMetaObject::invokeMethod(workspaceDialog, "close"));

    session->setPrivatePane(true);
    liveReview = fixture.manager.reviewWorkspaceSet(liveName);
    QVERIFY(liveReview.value(QStringLiteral("containsPrivatePanes")).toBool());
    QVERIFY(!fixture.manager.previewLiveWorkspacePane(liveName, liveReview.value(QStringLiteral("revision")).toString(), paneId, true)
                 .value(QStringLiteral("valid")).toBool());

    targetReview = fixture.manager.reviewWorkspaceSet(targetName);
    QVERIFY(fixture.manager.removeWorkspaceSet(targetName, targetReview.value(QStringLiteral("revision")).toString()));
    const auto finalSourceReview = fixture.manager.reviewWorkspaceSet(sourceName);
    QVERIFY(fixture.manager.removeWorkspaceSet(sourceName, finalSourceReview.value(QStringLiteral("revision")).toString()));
}

void WindowManagerTest::workspaceSetLiveSwitch()
{
    Windows fixture;
    auto *first = fixture.open();
    auto *second = fixture.open();
    QVERIFY(first && second);
    auto *firstModel = fixture.manager.sessions(first);
    auto *secondModel = fixture.manager.sessions(second);
    QVERIFY(firstModel && secondModel);
    auto *firstSession = firstModel->currentSession();
    auto *secondSession = secondModel->currentSession();

    const auto originalName = QStringLiteral("Live switch destination");
    QVERIFY(fixture.manager.saveWorkspaceSet(originalName, {}));
    auto *third = fixture.open();
    QVERIFY(third);
    auto *thirdModel = fixture.manager.sessions(third);
    QVERIFY(thirdModel);
    auto *thirdSession = thirdModel->currentSession();
    const auto currentName = QStringLiteral("Live switch running group");
    QVERIFY(fixture.manager.saveWorkspaceSet(currentName, {}));
    thirdSession->setPrivatePane(true);

    const auto saved = fixture.manager.reviewWorkspaceSet(originalName);
    QVERIFY(saved.value(QStringLiteral("valid")).toBool());
    const auto runningSaved = fixture.manager.reviewWorkspaceSet(currentName);
    QVERIFY(runningSaved.value(QStringLiteral("valid")).toBool());
    QVERIFY(fixture.manager.switchWorkspaceSet(originalName, saved.value(QStringLiteral("revision")).toString(), false));
    QTRY_VERIFY(!first->isVisible() && !second->isVisible() && !third->isVisible());
    QCOMPARE(firstModel->currentSession(), firstSession);
    QCOMPARE(secondModel->currentSession(), secondSession);
    QCOMPARE(thirdModel->currentSession(), thirdSession);

    QList<QQuickWindow *> restored;
    for (auto *topLevel : QGuiApplication::topLevelWindows()) {
        auto *window = qobject_cast<QQuickWindow *>(topLevel);
        if (window && fixture.manager.sessions(window) && window != first && window != second && window != third) restored.append(window);
    }
    QCOMPARE(restored.size(), 2);
    QVERIFY(restored.constFirst()->isVisible());
    QVERIFY(restored.constLast()->isVisible());

    const auto entries = fixture.manager.workspaceSetEntries();
    const auto liveEntry = std::ranges::find_if(entries, [](const QVariant &value) {
        return value.toMap().value(QStringLiteral("kind")).toString() == QStringLiteral("live");
    });
    QVERIFY(liveEntry != entries.cend());
    QCOMPARE(liveEntry->toMap().value(QStringLiteral("windows")).toInt(), 3);
    const auto liveName = liveEntry->toMap().value(QStringLiteral("name")).toString();
    const auto liveReview = fixture.manager.reviewWorkspaceSet(liveName);
    QVERIFY(liveReview.value(QStringLiteral("valid")).toBool());
    QVERIFY(liveReview.value(QStringLiteral("containsPrivatePanes")).toBool());
    QCOMPARE(liveReview.value(QStringLiteral("windows")).toList().size(), 3);
    QVERIFY(!liveReview.value(QStringLiteral("needsReplacement")).toBool());
    QVERIFY(!fixture.manager.removeWorkspaceSet(liveName, liveReview.value(QStringLiteral("revision")).toString()));
    const auto switchedEntries = fixture.manager.workspaceSetEntries();
    const auto runningSavedEntry = std::ranges::find_if(switchedEntries, [&currentName](const QVariant &value) {
        return value.toMap().value(QStringLiteral("name")).toString() == currentName;
    });
    QVERIFY(runningSavedEntry != switchedEntries.cend());
    QVERIFY(runningSavedEntry->toMap().value(QStringLiteral("running")).toBool());
    QVERIFY(fixture.manager.switchWorkspaceSet(liveName, liveReview.value(QStringLiteral("revision")).toString(), false));

    QTRY_VERIFY(first->isVisible() && second->isVisible() && third->isVisible());
    QTRY_VERIFY(!restored.constFirst()->isVisible() && !restored.constLast()->isVisible());
    QVERIFY(fixture.manager.switchWorkspaceSet(originalName, saved.value(QStringLiteral("revision")).toString(), false));
    QTRY_VERIFY(!first->isVisible() && !second->isVisible() && !third->isVisible());
    QTRY_VERIFY(restored.constFirst()->isVisible() && restored.constLast()->isVisible());
    QCOMPARE(fixture.manager.count(), 5);
    QVERIFY(fixture.manager.switchPreviousWorkspace());
    QTRY_VERIFY(first->isVisible() && second->isVisible() && third->isVisible());
    QTRY_VERIFY(!restored.constFirst()->isVisible() && !restored.constLast()->isVisible());
    QVERIFY(fixture.manager.switchPreviousWorkspace());
    QTRY_VERIFY(!first->isVisible() && !second->isVisible() && !third->isVisible());
    QTRY_VERIFY(restored.constFirst()->isVisible() && restored.constLast()->isVisible());
    QCOMPARE(fixture.manager.sessions(first)->currentSession(), firstSession);
    QCOMPARE(fixture.manager.sessions(second)->currentSession(), secondSession);
    QCOMPARE(fixture.manager.sessions(third)->currentSession(), thirdSession);
    QVERIFY(thirdSession->privatePane());
}

void WindowManagerTest::workspaceSetCrashRecovery()
{
    Windows fixture;
    auto *first = fixture.open();
    auto *second = fixture.open();
    QVERIFY(first && second);
    auto *firstModel = fixture.manager.sessions(first);
    auto *secondModel = fixture.manager.sessions(second);
    QVERIFY(firstModel && secondModel);

    const auto directory = QDir(QStandardPaths::writableLocation(QStandardPaths::AppDataLocation)).filePath(QStringLiteral("workspace-sets"));
    QTRY_VERIFY_WITH_TIMEOUT(!QDir(directory).entryList({QStringLiteral("workspace-set-recovery-*.json")}, QDir::Files).isEmpty(), 6000);
    const auto activeFiles = QDir(directory).entryInfoList({QStringLiteral("workspace-set-recovery-*.json")}, QDir::Files, QDir::Name);
    QCOMPARE(activeFiles.size(), 1);
    QFile activeFile(activeFiles.constFirst().absoluteFilePath());
    QVERIFY(activeFile.open(QIODevice::ReadOnly));
    const auto activeSet = QJsonDocument::fromJson(activeFile.readAll()).object();
    QCOMPARE(activeSet.value(QStringLiteral("windows")).toArray().size(), 2);

    firstModel->currentSession()->setPrivatePane(true);
    QTRY_VERIFY_WITH_TIMEOUT(QDir(directory).entryList({QStringLiteral("workspace-set-recovery-*.json")}, QDir::Files).isEmpty(), 1500);
    firstModel->currentSession()->setPrivatePane(false);
    QTRY_VERIFY_WITH_TIMEOUT(!QDir(directory).entryList({QStringLiteral("workspace-set-recovery-*.json")}, QDir::Files).isEmpty(), 6000);

    QJsonArray windows;
    for (const auto &[window, model] : {qMakePair(first, firstModel), qMakePair(second, secondModel)}) {
        const auto geometry = window->geometry();
        const auto screen = window->screen();
        const auto layoutBytes = model->workspaceDocument();
        const auto checkpointId = QUuid::createUuid().toString(QUuid::WithoutBraces);
        const auto checkpointPath = QDir(QStandardPaths::writableLocation(QStandardPaths::AppDataLocation))
                                        .filePath(QStringLiteral("workspace-recovery-%1.json").arg(checkpointId));
        QFile checkpointFile(checkpointPath);
        QVERIFY(checkpointFile.open(QIODevice::WriteOnly));
        QCOMPARE(checkpointFile.write(layoutBytes), layoutBytes.size());
        checkpointFile.close();
        windows.append(QJsonObject{{QStringLiteral("layout"), QJsonDocument::fromJson(layoutBytes).object()},
                                   {QStringLiteral("geometry"), QJsonObject{{QStringLiteral("x"), geometry.x()},
                                                                            {QStringLiteral("y"), geometry.y()},
                                                                            {QStringLiteral("width"), geometry.width()},
                                                                            {QStringLiteral("height"), geometry.height()}}},
                                   {QStringLiteral("state"), QStringLiteral("normal")},
                                   {QStringLiteral("screen"), screen ? screen->name() : QString{}},
                                   {QStringLiteral("recoveryId"), checkpointId}});
    }
    const auto savedBytes = QJsonDocument(QJsonObject{{QStringLiteral("version"), 1},
                                                      {QStringLiteral("name"), QStringLiteral("Recovered multi-window workspace")},
                                                      {QStringLiteral("windows"), windows}})
                                .toJson(QJsonDocument::Compact);
    const auto recoveryId = QUuid::createUuid().toString(QUuid::WithoutBraces);
    const auto recoveryName = QStringLiteral("recovery-set:") + recoveryId;
    const auto recoveryPath = QDir(directory).filePath(QStringLiteral("workspace-set-recovery-%1.json").arg(recoveryId));
    QFile recoveryFile(recoveryPath);
    QVERIFY(recoveryFile.open(QIODevice::WriteOnly));
    QCOMPARE(recoveryFile.write(savedBytes), savedBytes.size());
    recoveryFile.close();

    const auto records = fixture.manager.workspaceSetEntries();
    const auto recoveryRecord = std::ranges::find_if(records, [&recoveryName](const auto &value) {
        return value.toMap().value(QStringLiteral("name")).toString() == recoveryName;
    });
    QVERIFY(recoveryRecord != records.cend());
    QCOMPARE(recoveryRecord->toMap().value(QStringLiteral("kind")).toString(), QStringLiteral("recovery"));
    const auto review = fixture.manager.reviewWorkspaceSet(recoveryName);
    QVERIFY(review.value(QStringLiteral("valid")).toBool());
    QCOMPARE(review.value(QStringLiteral("windows")).toList().size(), 2);
    QCOMPARE(review.value(QStringLiteral("panes")).toInt(), 2);
    QVERIFY(fixture.manager.restoreWorkspaceSet(recoveryName, review.value(QStringLiteral("revision")).toString(), false));
    QVERIFY(!QFileInfo::exists(recoveryPath));
    for (const auto &value : windows) {
        const auto checkpointPath = QDir(QStandardPaths::writableLocation(QStandardPaths::AppDataLocation))
                                        .filePath(QStringLiteral("workspace-recovery-%1.json").arg(value.toObject().value(QStringLiteral("recoveryId")).toString()));
        QVERIFY(!QFileInfo::exists(checkpointPath));
    }
    QCOMPARE(fixture.manager.count(), 4);

    const auto discardId = QUuid::createUuid().toString(QUuid::WithoutBraces);
    const auto discardName = QStringLiteral("recovery-set:") + discardId;
    const auto discardPath = QDir(directory).filePath(QStringLiteral("workspace-set-recovery-%1.json").arg(discardId));
    QFile discardFile(discardPath);
    QVERIFY(discardFile.open(QIODevice::WriteOnly));
    QCOMPARE(discardFile.write(savedBytes), savedBytes.size());
    discardFile.close();
    const auto discardReview = fixture.manager.reviewWorkspaceSet(discardName);
    QVERIFY(discardReview.value(QStringLiteral("valid")).toBool());
    QVERIFY(fixture.manager.removeWorkspaceSet(discardName, discardReview.value(QStringLiteral("revision")).toString()));
    QVERIFY(!QFileInfo::exists(discardPath));
}

void WindowManagerTest::privatePaneAutomation()
{
    Windows fixture;
    auto *privateWindow = fixture.open();
    QVERIFY(privateWindow);
    auto *privateSession = fixture.manager.sessions(privateWindow)->currentSession();
    privateSession->setPrivatePane(true);
    QVERIFY(fixture.manager.describeSessions().isEmpty());

    auto *publicWindow = fixture.open();
    QVERIFY(publicWindow);
    auto *publicSession = fixture.manager.sessions(publicWindow)->currentSession();
    const auto sessions = fixture.manager.describeSessions();
    QCOMPARE(sessions.size(), 1);
    const auto entry = sessions.constFirst().toMap();
    QCOMPARE(entry.value(QStringLiteral("sessionId")).toString(), publicSession->id().toString(QUuid::WithoutBraces));
    QCOMPARE(entry.value(QStringLiteral("windowIndex")), QVariant{0});
    QVERIFY(!fixture.manager.focusSession(privateSession->id()));
    QVERIFY(fixture.manager.focusSession(publicSession->id()));

    privateSession->setPrivatePane(false);
    QCOMPARE(fixture.manager.describeSessions().size(), 2);
    QVERIFY(fixture.manager.focusSession(privateSession->id()));
}

void WindowManagerTest::shortcutRouteDiagnostics()
{
    Windows fixture;
    QObject collection;
    collection.setProperty("name",QStringLiteral("test.collection"));
    QAction a(QStringLiteral("Alpha"),&collection), b(QStringLiteral("Beta"),&collection), c(QStringLiteral("Gamma"),&collection);
    a.setProperty("name",QStringLiteral("alpha"));
    b.setProperty("name",QStringLiteral("beta"));
    c.setProperty("name",QStringLiteral("gamma"));
    a.setShortcut(QKeySequence(QStringLiteral("Ctrl+C")));
    b.setShortcut(QKeySequence(QStringLiteral("Ctrl+K, Ctrl+C")));
    c.setShortcut(QKeySequence(QStringLiteral("Ctrl+K")));
    constexpr int description=Qt::UserRole+1, shortcut=Qt::UserRole+2, alternate=Qt::UserRole+3;
    QStandardItemModel model;
    model.setItemRoleNames({{Qt::DisplayRole,"display"},{description,"actionDescription"},{shortcut,"shortcut"},{alternate,"alternateShortcut"}});
    const auto add=[&](QAction &action) {
        auto *item=new QStandardItem(action.text());
        item->setData(QVariant::fromValue(static_cast<QObject *>(&action)),description);
        item->setData(QVariant::fromValue(action.shortcut()),shortcut);
        item->setData(QVariant::fromValue(QKeySequence()),alternate);
        model.appendRow(item);
    };
    add(a);add(b);add(c);
    const auto kinds=[](const QVariantList &rows){
        QStringList result;
        for(const auto &row:rows)result.append(row.toMap().value(QStringLiteral("kind")).toString());
        return result;
    };
    const auto savedBindingRoutes = fixture.manager.shortcutDiagnostics(&model);
    QVERIFY(kinds(savedBindingRoutes).contains(QStringLiteral("prefix")));
    QVERIFY(kinds(fixture.manager.shortcutDiagnostics(&model)).contains(QStringLiteral("terminal")));
    QVERIFY(kinds(savedBindingRoutes).contains(QStringLiteral("shell")));
    QVERIFY(kinds(fixture.manager.shortcutDiagnostics(&model,QStringLiteral("Ctrl+K, Ctrl+C"))).contains(QStringLiteral("exact")));
    bool sawActionableExact = false;
    for (const auto &entry : fixture.manager.shortcutDiagnostics(&model, QStringLiteral("Ctrl+K, Ctrl+C"))) {
        const auto diagnostic = entry.toMap();
        if (diagnostic.value(QStringLiteral("kind")).toString() == QLatin1String("exact")) {
            QCOMPARE(diagnostic.value(QStringLiteral("severity")).toString(), QStringLiteral("conflict"));
            QCOMPARE(diagnostic.value(QStringLiteral("confidence")).toString(), QStringLiteral("certain"));
            QVERIFY(!diagnostic.value(QStringLiteral("recommendation")).toString().isEmpty());
            sawActionableExact = true;
        }
    }
    QVERIFY(sawActionableExact);
    const auto tmuxRoutes = fixture.manager.shortcutDiagnostics(&model, QStringLiteral("Ctrl+B, C"));
    QVERIFY(kinds(tmuxRoutes).contains(QStringLiteral("multiplexer")));
    QVERIFY(kinds(tmuxRoutes).contains(QStringLiteral("terminal")));
    bool sawPossibleMultiplexer = false;
    for (const auto &entry : tmuxRoutes) {
        const auto diagnostic = entry.toMap();
        if (diagnostic.value(QStringLiteral("kind")).toString() == QLatin1String("multiplexer")) {
            QCOMPARE(diagnostic.value(QStringLiteral("severity")).toString(), QStringLiteral("context"));
            QCOMPARE(diagnostic.value(QStringLiteral("confidence")).toString(), QStringLiteral("possible"));
            QVERIFY(!diagnostic.value(QStringLiteral("recommendation")).toString().isEmpty());
            sawPossibleMultiplexer = true;
        }
    }
    QVERIFY(sawPossibleMultiplexer);
    const auto screenRoutes = fixture.manager.shortcutDiagnostics(&model, QStringLiteral("Ctrl+A, A"));
    QVERIFY(kinds(screenRoutes).contains(QStringLiteral("multiplexer")));
    QVERIFY(kinds(screenRoutes).contains(QStringLiteral("shell")));
    const auto zellijRoutes = fixture.manager.shortcutDiagnostics(&model, QStringLiteral("Ctrl+P, N"));
    QVERIFY(kinds(zellijRoutes).contains(QStringLiteral("multiplexer")));
    const auto systemRoutes = fixture.manager.shortcutDiagnostics(&model, QStringLiteral("Alt+Tab"));
    QVERIFY(kinds(systemRoutes).contains(QStringLiteral("system")));
    model.setData(model.index(1,0),QVariant::fromValue(QKeySequence(QStringLiteral("Ctrl+Shift+B"))),shortcut);
    const auto edits=fixture.manager.pendingShortcutEdits(&model);
    QCOMPARE(edits.size(),1);
    // Rebuild after a collection change, with a completely different order.
    model.removeRows(0,model.rowCount());
    add(c);add(a);add(b);
    fixture.manager.restoreShortcutEdits(&model,edits);
    QCOMPARE(model.data(model.index(0,0),shortcut).value<QKeySequence>(),c.shortcut());
    QCOMPARE(model.data(model.index(1,0),shortcut).value<QKeySequence>(),a.shortcut());
    QCOMPARE(model.data(model.index(2,0),shortcut).value<QKeySequence>(),QKeySequence(QStringLiteral("Ctrl+Shift+B")));
}

void WindowManagerTest::applicationShortcutReleasePhase()
{
    Windows fixture;
    QObject collection;
    collection.setProperty("name", QStringLiteral("test.collection"));
    QAction action(QStringLiteral("Release action"), &collection);
    action.setProperty("name", QStringLiteral("release_action"));
    const QKeySequence shortcut(Qt::CTRL | Qt::ALT | Qt::SHIFT | Qt::Key_F9);
    const QKeySequence alternateShortcut(Qt::CTRL | Qt::ALT | Qt::SHIFT | Qt::Key_F8);
    action.setShortcuts({shortcut, alternateShortcut});

    constexpr int description = Qt::UserRole + 1;
    constexpr int primary = Qt::UserRole + 2;
    constexpr int alternate = Qt::UserRole + 3;
    QStandardItemModel model;
    model.setItemRoleNames({{Qt::DisplayRole, "display"}, {description, "actionDescription"},
                            {primary, "shortcut"}, {alternate, "alternateShortcut"}});
    auto *item = new QStandardItem(action.text());
    item->setData(QVariant::fromValue(static_cast<QObject *>(&action)), description);
    item->setData(QVariant::fromValue(shortcut), primary);
    item->setData(QVariant::fromValue(alternateShortcut), alternate);
    model.appendRow(item);

    QVERIFY(fixture.manager.setShortcutReleasePhase(&model, QStringLiteral("test.collection/release_action"), 0, true));
    const auto rows = fixture.manager.shortcutBindingRows(&model);
    QCOMPARE(rows.size(), 1);
    QVERIFY(rows.first().toMap().value(QStringLiteral("primaryRelease")).toBool());
    QVERIFY(fixture.manager.setShortcutReleasePhase(&model, QStringLiteral("test.collection/release_action"), 1, true));
    const auto bothRows = fixture.manager.shortcutBindingRows(&model);
    QVERIFY(bothRows.first().toMap().value(QStringLiteral("primaryRelease")).toBool());
    QVERIFY(bothRows.first().toMap().value(QStringLiteral("alternateRelease")).toBool());

    auto *window = fixture.open();
    QVERIFY(window);
    QSignalSpy triggered(&action, &QAction::triggered);
    QTest::keyPress(window, Qt::Key_F9, Qt::ControlModifier | Qt::AltModifier | Qt::ShiftModifier);
    QShortcutEvent pressShortcut(shortcut, 1);
    QCoreApplication::sendEvent(&action, &pressShortcut);
    QShortcutEvent repeatedShortcut(shortcut, 1);
    QCoreApplication::sendEvent(&action, &repeatedShortcut);
    QCOMPARE(triggered.count(), 0);
    QKeyEvent repeatedRelease(QEvent::KeyRelease, Qt::Key_F9,
                              Qt::ControlModifier | Qt::AltModifier | Qt::ShiftModifier, QString{}, true, 1);
    QCoreApplication::sendEvent(window, &repeatedRelease);
    QCOMPARE(triggered.count(), 0);

    QTest::keyRelease(window, Qt::Key_F8, Qt::ControlModifier | Qt::AltModifier | Qt::ShiftModifier);
    QCOMPARE(triggered.count(), 0);
    QTest::keyRelease(window, Qt::Key_F9, Qt::ControlModifier | Qt::AltModifier | Qt::ShiftModifier);
    QCOMPARE(triggered.count(), 1);

    QTest::keyPress(window, Qt::Key_F8, Qt::ControlModifier | Qt::AltModifier | Qt::ShiftModifier);
    QShortcutEvent alternatePressShortcut(alternateShortcut, 2);
    QCoreApplication::sendEvent(&action, &alternatePressShortcut);
    QCOMPARE(triggered.count(), 1);
    QTest::keyRelease(window, Qt::Key_F8, Qt::ControlModifier | Qt::AltModifier | Qt::ShiftModifier);
    QCOMPARE(triggered.count(), 2);

    QTest::keyPress(window, Qt::Key_F9, Qt::ControlModifier | Qt::AltModifier | Qt::ShiftModifier);
    QShortcutEvent cancelledShortcut(shortcut, 1);
    QCoreApplication::sendEvent(&action, &cancelledShortcut);
    QCOMPARE(triggered.count(), 2);
    QEvent deactivate(QEvent::WindowDeactivate);
    QCoreApplication::sendEvent(window, &deactivate);
    QTest::keyRelease(window, Qt::Key_F9, Qt::ControlModifier | Qt::AltModifier | Qt::ShiftModifier);
    QCOMPARE(triggered.count(), 2);
}

void WindowManagerTest::fullWorkspaceHistorySearch()
{
    Windows fixture;
    fixture.settings.setScrollbackLines(-1);
    auto *firstWindow = fixture.open();
    QVERIFY(firstWindow);
    auto *first = fixture.manager.sessions(firstWindow);
    auto *a = first->currentSession();
    auto *secondWindow = fixture.open();
    QVERIFY(secondWindow && secondWindow != firstWindow);
    auto *second = fixture.manager.sessions(secondWindow);
    auto *b = second->currentSession();
    a->feed("old workspace-needle row\r\n" + QByteArray("unrelated line\r\n").repeated(800));
    b->feed("new WORKSPACE-NEEDLE row\r\n");
    WorkspaceHistorySearch search;
    QVERIFY(search.start(&fixture.manager, first, true, QStringLiteral("workspace-needle")));
    QTRY_VERIFY_WITH_TIMEOUT(!search.busy(), 15000);
    QCOMPARE(search.total(), 2);
    QCOMPARE(search.completed(), 2);
    QCOMPARE(search.excluded(), 0);
    QCOMPARE(search.failed(), 0);
    QCOMPARE(search.hits().size(), 2);
    const auto aId = a->id().toString(QUuid::WithoutBraces);
    const auto bId = b->id().toString(QUuid::WithoutBraces);
    QVERIFY(search.selectMatch(aId, false));
    QCOMPARE(a->selectionText(), QStringLiteral("workspace-needle"));
    // Export exactly this selection and refuse a stale review token.
    auto *desktop=qobject_cast<DesktopIntegration *>(firstWindow->property("desktopIntegration").value<QObject *>());
    QVERIFY(desktop);
    QTemporaryDir exportDir;
    QVERIFY(exportDir.isValid());
    const auto revision=desktop->selectionExportRevision(a);
    QVERIFY(!revision.isEmpty());
    const auto preview=desktop->previewRedactedOutput(a,revision,{QStringLiteral("workspace-needle")});
    QVERIFY(preview.value(QStringLiteral("valid")).toBool());
    QCOMPARE(preview.value(QStringLiteral("replacements")).toInt(),1);
    QVERIFY(!preview.value(QStringLiteral("preview")).toString().contains(QStringLiteral("workspace-needle")));
    QVERIFY(!preview.value(QStringLiteral("truncated")).toBool());
    const auto historyPreview=desktop->previewRedactedOutput(a,{}, {QStringLiteral("unrelated line")});
    QVERIFY(historyPreview.value(QStringLiteral("valid")).toBool());
    QVERIFY(historyPreview.value(QStringLiteral("preview")).toString().contains(QStringLiteral("[REDACTED]")));
    QVERIFY(historyPreview.value(QStringLiteral("truncated")).toBool());
    const auto exportPath=exportDir.filePath(QStringLiteral("selected.jsonl"));
    desktop->exportOutput(QUrl::fromLocalFile(exportPath),a,true,revision);
    QTRY_VERIFY(QFile::exists(exportPath));
    QFile saved(exportPath);
    QVERIFY(saved.open(QIODevice::ReadOnly));
    QVERIFY(saved.readAll().contains("workspace-needle"));
    const auto redactedPath=exportDir.filePath(QStringLiteral("selected-redacted.jsonl"));
    desktop->exportRedactedOutput(QUrl::fromLocalFile(redactedPath),a,true,revision,{QStringLiteral("workspace-needle")});
    QTRY_VERIFY(QFile::exists(redactedPath));
    QFile redactedFile{redactedPath};
    QVERIFY(redactedFile.open(QIODevice::ReadOnly));
    const auto redactedBytes=redactedFile.readAll();
    QVERIFY(!redactedBytes.contains("workspace-needle"));
    QVERIFY(redactedBytes.contains("[REDACTED]"));
    const auto redactedHeader=QJsonDocument::fromJson(redactedBytes.split('\n').constFirst()).object();
    QCOMPARE(redactedHeader.value(QStringLiteral("version")).toInt(),2);
    QCOMPARE(redactedHeader.value(QStringLiteral("redactionMethod")).toString(),QStringLiteral("literal-case-sensitive"));
    const auto stalePath=exportDir.filePath(QStringLiteral("stale.txt"));
    desktop->exportOutput(QUrl::fromLocalFile(stalePath),a,false,revision+QLatin1Char('x'));
    QVERIFY(!QFile::exists(stalePath));
    QVERIFY(!desktop->errorString().isEmpty());
    desktop->clearError();
    desktop->printSelectedText(a,QStringLiteral("stale-review"));
    QVERIFY(!desktop->errorString().isEmpty());
    desktop->clearError();
    QVERIFY(fixture.manager.focusHistorySession(aId));
    QVERIFY(search.selectMatch(bId, true));
    QCOMPARE(b->selectionText(), QStringLiteral("WORKSPACE-NEEDLE"));
    QVERIFY(fixture.manager.focusHistorySession(bId));
    // Results disappear immediately on privacy/screen changes, including in
    // another window, and may not be revived by the next native scan tick.
    a->setPrivatePane(true);
    const auto privatePreview=desktop->previewRedactedOutput(a,{}, {QStringLiteral("workspace-needle")});
    QVERIFY(!privatePreview.value(QStringLiteral("valid")).toBool());
    QVERIFY(privatePreview.value(QStringLiteral("error")).toString().contains(QStringLiteral("private"),Qt::CaseInsensitive));
    QCOMPARE(search.hits().size(), 1);
    QVERIFY(!search.selectMatch(aId, true));
    QVERIFY(!fixture.manager.focusHistorySession(aId));
    b->feed("\x1b[?1049h");
    QCOMPARE(search.hits().size(), 0);
    QCOMPARE(search.excluded(), 2);
    QVERIFY(!search.selectMatch(bId, true));
    b->feed("\x1b[?1049l");
    a->setPrivatePane(false);

    QVERIFY(search.start(&fixture.manager, first, false, QStringLiteral("workspace-needle")));
    QTRY_VERIFY_WITH_TIMEOUT(!search.busy(), 15000);
    QCOMPARE(search.total(), 1);
    QCOMPARE(search.hits().size(), 1);
    a->feed("another workspace-needle\r\n");
    QVERIFY(!search.selectMatch(aId, true)); // dirty count is not an anchor
    QTRY_VERIFY_WITH_TIMEOUT(!search.busy(), 15000);
    QCOMPARE(search.hits().constFirst().toMap().value(QStringLiteral("count")).toInt(), 2);
    // Filter the same complete history, including rows well outside the viewport.
    b->feed("Case42 case42 Case43 otherCase44\r\n");
    QVERIFY(search.startFiltered(&fixture.manager, first, true, QStringLiteral("Case[0-9]+"), true, true, true));
    QTRY_VERIFY_WITH_TIMEOUT(!search.busy(), 15000);
    QCOMPARE(search.failed(), 0);
    QCOMPARE(search.hits().size(), 1);
    QCOMPARE(search.hits().constFirst().toMap().value(QStringLiteral("count")).toInt(), 2);
    QVERIFY(search.preview(bId, 0).contains(QStringLiteral("Case42")));
    QVERIFY(search.selectIndex(bId, 1));
    QCOMPARE(b->selectionText(), QStringLiteral("Case43"));
    QVERIFY(search.selectIndex(bId, 0));
    QCOMPARE(b->selectionText(), QStringLiteral("Case42"));
    QVERIFY(!search.startFiltered(&fixture.manager, first, true, QStringLiteral("["), true, false, false));
    QVERIFY(!search.error().isEmpty());
    QVERIFY(search.startFiltered(&fixture.manager, first, false, QStringLiteral("WORKSPACE-NEEDLE"), false, false, true));
    QTRY_VERIFY_WITH_TIMEOUT(!search.busy(), 15000);
    QCOMPARE(search.hits().constFirst().toMap().value(QStringLiteral("count")).toInt(), 2);
    QVERIFY(search.selectIndex(aId, 0));
    QCOMPARE(a->selectionText(), QStringLiteral("workspace-needle"));
    a->setPrivatePane(true);
    QVERIFY(search.preview(aId, 0).isEmpty());
    QVERIFY(!search.selectIndex(aId, 0));
    a->setPrivatePane(false);
    a->feed("\r\n\x1b]133;A\a$ \x1b]133;B\a command\r\n\x1b]133;C\a older result\r\n\x1b]133;D;0\a"
            "\x1b]133;A\a$ \x1b]133;B\a command\r\n\x1b]133;C\a latest result\r\n\x1b]133;D;0\a\x1b]133;A\a$ \x1b]133;B\a");
    QVERIFY(search.startCommandFiltered(&fixture.manager,first,false,QStringLiteral("result"),false,true,false));
    QTRY_VERIFY_WITH_TIMEOUT(!search.busy(),15000);
    QCOMPARE(search.failed(),0);
    QCOMPARE(search.hits().size(),1);
    QCOMPARE(search.hits().first().toMap().value(QStringLiteral("count")).toInt(),1);
    QVERIFY(search.preview(aId,0).contains(QStringLiteral("latest")));
    QVERIFY(search.selectIndex(aId,0));
    QCOMPARE(a->selectionText(),QStringLiteral("result"));
    QVERIFY(search.startCommandRangeFiltered(&fixture.manager,first,false,QStringLiteral("result"),false,true,false,2));
    QTRY_VERIFY_WITH_TIMEOUT(!search.busy(),15000);
    QCOMPARE(search.failed(),0);
    QCOMPARE(search.hits().size(),1);
    QCOMPARE(search.hits().first().toMap().value(QStringLiteral("count")).toInt(),1);
    QVERIFY(search.preview(aId,0).contains(QStringLiteral("older")));
    QVERIFY(search.selectIndex(aId,0));
    QCOMPARE(a->selectionText(),QStringLiteral("result"));
    QVERIFY(search.startCommandRangeFiltered(&fixture.manager,first,false,QStringLiteral("workspace-needle"),false,true,false,3));
    QTRY_VERIFY_WITH_TIMEOUT(!search.busy(),15000);
    QVERIFY(search.hits().isEmpty()); // text before the first marker is not a marked command
    QVERIFY(!search.startCommandRangeFiltered(&fixture.manager,first,false,QStringLiteral("result"),false,true,false,101));
    // Exact indexing must preserve wide and combining cells, not normalize the
    // match into a nearby occurrence or select only the scalar base.
    const QString unicode = QStringLiteral("café e\u0301 界");
    b->feed(QByteArray("\r\n")+unicode.toUtf8()+QByteArray("\r\n"));
    QVERIFY(search.startFiltered(&fixture.manager,first,true,unicode,false,true,false));
    QTRY_VERIFY_WITH_TIMEOUT(!search.busy(),15000);
    QCOMPARE(search.hits().size(),1);
    QVERIFY(search.selectIndex(bId,0));
    QCOMPARE(b->selectionText(),unicode);
    search.cancel();
    QVERIFY(!search.started());
    QVERIFY(search.hits().isEmpty());
    QVERIFY(!search.selectMatch(aId, true));
}

void WindowManagerTest::attentionHistoryPrivacyAndNavigation()
{
    Windows fixture;
    auto *window = fixture.open();
    QVERIFY(window);
    auto *model = fixture.manager.sessions(window);
    auto *session = model->currentSession();
    QVERIFY(session);
    auto *desktop = qobject_cast<DesktopIntegration *>(window->property("desktopIntegration").value<QObject *>());
    QVERIFY(desktop);
    desktop->setSessionFocused(false);

    Q_EMIT session->attentionNotificationRequested(QStringLiteral("command-failure"), QStringLiteral("Failure title"), QStringLiteral("synthetic-secret-body"));
    auto history = desktop->attentionHistory();
    QCOMPARE(history.size(), 1);
    const auto event = history.first().toMap();
    QCOMPARE(event.value(QStringLiteral("kind")).toString(), QStringLiteral("Shell command failed"));
    QVERIFY(event.value(QStringLiteral("open")).toBool());
    QVERIFY(!event.contains(QStringLiteral("body")));
    QVERIFY(!event.contains(QStringLiteral("command")));
    QVERIFY(!event.contains(QStringLiteral("output")));
    auto *action = window->findChild<QObject *>(QStringLiteral("attentionHistoryAction"));
    QVERIFY(action && action->property("enabled").toBool());
    QVERIFY(QMetaObject::invokeMethod(action, "trigger"));
    auto *loader = window->findChild<QObject *>(QStringLiteral("attentionHistoryDialogLoader"));
    QVERIFY(loader);
    QTRY_VERIFY(loader->property("showing").toBool());
    auto *dialog = loader->property("dialog").value<QObject *>();
    QVERIFY(dialog);
    auto *historyList = dialog->findChild<QObject *>(QStringLiteral("attentionHistoryList"));
    QVERIFY(historyList);
    QVERIFY(historyList->property("activeFocusOnTab").toBool());
    QVERIFY(historyList->property("keyNavigationEnabled").toBool());
    QVERIFY(QMetaObject::invokeMethod(dialog, "reject"));
    QVERIFY(desktop->openAttentionEvent(event.value(QStringLiteral("id")).toString()));
    QCOMPARE(model->currentSession(), session);
    QVERIFY(desktop->removeAttentionEvent(event.value(QStringLiteral("id")).toString()));
    QVERIFY(desktop->attentionHistory().isEmpty());

    Q_EMIT session->attentionNotificationRequested(QStringLiteral("command-complete"), QStringLiteral("Finished"), QStringLiteral("status 0"));
    QCOMPARE(desktop->attentionHistory().size(), 1);
    QCOMPARE(desktop->attentionHistory().first().toMap().value(QStringLiteral("kind")).toString(), QStringLiteral("Shell command finished"));
    desktop->clearAttentionHistory();

    session->setPrivatePane(true);
    Q_EMIT session->attentionNotificationRequested(QStringLiteral("process-exit"), QStringLiteral("Finished"), QStringLiteral("private-body"));
    QVERIFY(desktop->attentionHistory().isEmpty());
    session->setPrivatePane(false);
    Q_EMIT session->attentionNotificationRequested(QStringLiteral("output-watch"), QStringLiteral("Watch"), QStringLiteral("watch-body"));
    QCOMPARE(desktop->attentionHistory().size(), 1);
    session->setPrivatePane(true);
    QVERIFY(desktop->attentionHistory().isEmpty());
    desktop->clearAttentionHistory();
}

void WindowManagerTest::commandDraftSnippetSearch()
{
    Windows fixture;
    auto *window = fixture.open();
    QVERIFY(window);
    auto *model = fixture.manager.sessions(window);
    QVERIFY(model);
    const QString suffix = QUuid::createUuid().toString(QUuid::WithoutBraces).left(12);
    const QString name = QStringLiteral("Snippet Search ") + suffix;
    QVERIFY(model->saveSnippet(name, QStringLiteral("printf reviewed"), QStringLiteral("Build"),
        {QStringLiteral("release"), QStringLiteral("shell-test")}));
    auto cleanup = qScopeGuard([&] { model->removeSnippet(name); });

    auto *action = window->findChild<QObject *>(QStringLiteral("draftAction"));
    QVERIFY(action);
    QVERIFY(QMetaObject::invokeMethod(action, "trigger"));
    QTRY_VERIFY(window->findChild<QObject *>(QStringLiteral("commandDraft")));
    auto *dialog = window->findChild<QObject *>(QStringLiteral("commandDraft"));
    QVERIFY(dialog);
    QTRY_VERIFY(dialog->property("visible").toBool());
    auto *search = dialog->findChild<QObject *>(QStringLiteral("snippetSearch"));
    QVERIFY(search);

    search->setProperty("text", suffix.left(6).toUpper());
    auto matches = dialog->property("filteredSnippets").toList();
    QCOMPARE(matches.size(), 1);
    QCOMPARE(matches.first().toMap().value(QStringLiteral("name")).toString(), name);

    search->setProperty("text", QStringLiteral("SHELL-TEST"));
    matches = dialog->property("filteredSnippets").toList();
    QCOMPARE(matches.size(), 1);
    QCOMPARE(matches.first().toMap().value(QStringLiteral("group")).toString(), QStringLiteral("Build"));
    dialog->setProperty("selectedSnippetGroup", QStringLiteral("Other"));
    QVERIFY(dialog->property("filteredSnippets").toList().isEmpty());
    dialog->setProperty("selectedSnippetGroup", QVariant{});

    auto *editor = dialog->findChild<QObject *>(QStringLiteral("draftEditor"));
    QVERIFY(editor);
    editor->setProperty("text", QStringLiteral("printf '%s' {{token:secret}} --context={{cluster:choice:dev|staging|production}}"));
    QVERIFY(QMetaObject::invokeMethod(dialog, "beginParameters"));
    QVERIFY(dialog->property("filling").toBool());
    QVERIFY(dialog->property("templateInfo").toMap().value(QStringLiteral("hasSecret")).toBool());
    const QVariantList expectedTemplateDefaults{QString{}, QStringLiteral("dev")};
    QCOMPARE(dialog->property("parameterValues").toList(), expectedTemplateDefaults);
    auto *credentialReview = dialog->findChild<QObject *>(QStringLiteral("confirmSavedTemplateCredential"));
    QVERIFY(credentialReview && credentialReview->property("visible").toBool());
    dialog->setProperty("parameterValues", QVariantList{QStringLiteral("synthetic-secret"), QStringLiteral("production")});
    QVERIFY(dialog->property("finalText").toString().isEmpty());
    QVERIFY(!dialog->property("reviewed").toBool());
    dialog->setProperty("revealSecret", true);
    QCOMPARE(dialog->property("finalText").toString(),
        QStringLiteral("printf '%s' 'synthetic-secret' --context='production'"));
    QVERIFY(dialog->property("reviewed").toBool());
    QVERIFY(QMetaObject::invokeMethod(dialog, "resetParameters"));
    editor->setProperty("text", QString{});

    search->setProperty("text", QStringLiteral("no-match-%1").arg(suffix));
    matches = dialog->property("filteredSnippets").toList();
    QVERIFY(matches.isEmpty());
    QVERIFY(QMetaObject::invokeMethod(dialog, "reject"));
}

void WindowManagerTest::commandDraftVaultSecretExpiry()
{
    Windows fixture;
    auto *window = fixture.open();
    QVERIFY(window);
    auto *action = window->findChild<QObject *>(QStringLiteral("draftAction"));
    QVERIFY(action);
    QVERIFY(QMetaObject::invokeMethod(action, "trigger"));
    QTRY_VERIFY(window->findChild<QObject *>(QStringLiteral("commandDraft")));
    auto *dialog = window->findChild<QObject *>(QStringLiteral("commandDraft"));
    QVERIFY(dialog);
    QTRY_VERIFY(dialog->property("visible").toBool());

    auto *editor = dialog->findChild<QObject *>(QStringLiteral("draftEditor"));
    QVERIFY(editor);
    editor->setProperty("text", QStringLiteral("printf '%s' {{token:secret}}"));
    QVERIFY(QMetaObject::invokeMethod(dialog, "beginParameters"));
    dialog->setProperty("vaultSecretLifetimeMs", 50);
    dialog->setProperty("parameterValues", QVariantList{QStringLiteral("synthetic-vault-value")});
    QVERIFY(QMetaObject::invokeMethod(dialog, "leaseVaultParameter", Q_ARG(int, 0)));
    QTRY_VERIFY_WITH_TIMEOUT(dialog->property("parameterValues").toList().value(0).toString().isEmpty(), 2000);
    QVERIFY(dialog->property("message").toString().contains(QStringLiteral("expired")));
    QVERIFY(!dialog->property("revealSecret").toBool());

    dialog->setProperty("vaultSecretLifetimeMs", 10000);
    dialog->setProperty("parameterValues", QVariantList{QStringLiteral("clear-now-value")});
    QVERIFY(QMetaObject::invokeMethod(dialog, "leaseVaultParameter", Q_ARG(int, 0)));
    QVERIFY(QMetaObject::invokeMethod(dialog, "clearVaultValues"));
    QVERIFY(dialog->property("parameterValues").toList().value(0).toString().isEmpty());
    QVERIFY(dialog->property("vaultSecretExpiryByIndex").toMap().isEmpty());

    dialog->setProperty("parameterValues", QVariantList{QStringLiteral("inactive-value")});
    QVERIFY(QMetaObject::invokeMethod(dialog, "leaseVaultParameter", Q_ARG(int, 0)));
    QVERIFY(dialog->setProperty("appActive", true));
    QVERIFY(dialog->setProperty("appActive", false));
    QVERIFY(dialog->property("parameterValues").toList().value(0).toString().isEmpty());
    QVERIFY(dialog->property("vaultSecretExpiryByIndex").toMap().isEmpty());
    QVERIFY(dialog->property("message").toString().contains(QStringLiteral("inactive")));
    QVERIFY(QMetaObject::invokeMethod(dialog, "reject"));
}

void WindowManagerTest::credentialVaultInactiveLock()
{
    Windows fixture;
    auto *window = fixture.open();
    QVERIFY(window);
    auto *action = window->findChild<QObject *>(QStringLiteral("credentialVaultAction"));
    QVERIFY(action);
    QVERIFY(QMetaObject::invokeMethod(action, "trigger"));
    QTRY_VERIFY(window->findChild<QObject *>(QStringLiteral("credentialVaultDialog")));
    auto *dialog = window->findChild<QObject *>(QStringLiteral("credentialVaultDialog"));
    QVERIFY(dialog);
    QTRY_VERIFY(dialog->property("visible").toBool());
    auto *secret = dialog->findChild<QObject *>(QStringLiteral("credentialSecretInput"));
    auto *review = dialog->findChild<QObject *>(QStringLiteral("credentialVaultReview"));
    QVERIFY(secret && review);
    secret->setProperty("text", QStringLiteral("synthetic-unsaved-secret"));
    review->setProperty("checked", true);
    QVERIFY(dialog->setProperty("appActive", true));
    QVERIFY(dialog->setProperty("appActive", false));
    QVERIFY(secret->property("text").toString().isEmpty());
    QVERIFY(!review->property("checked").toBool());
    QVERIFY(dialog->property("message").toString().contains(QStringLiteral("inactive")));
    QVERIFY(QMetaObject::invokeMethod(dialog, "reject"));
}

// Moving a pane within its tab retains the terminal and its model identity.
void WindowManagerTest::movesPaneWithinTab()
{
    Windows fixture;
    auto *window = fixture.open();
    QVERIFY(window);
    auto *model = fixture.manager.sessions(window);
    auto *tab = model->currentTab();
    QAbstractItemModelTester tester{tab, QAbstractItemModelTester::FailureReportingMode::QtTest};
    auto *first = model->currentSession();
    QVERIFY(model->splitPane(Qt::RightEdge));
    QVERIFY(model->splitPane(Qt::BottomEdge));
    auto *target = model->currentSession();
    auto *pane = tab->paneForSession(first);
    QPointer<TerminalView> terminal{view(fixture.manager, pane)};
    QVERIFY(terminal);
    const QPersistentModelIndex index{tab->index(tab->indexOf(first))};
    const QString token{fixture.manager.beginPaneDrag(model, first)};
    QVERIFY(!token.isEmpty());
    QVERIFY(fixture.manager.dropPane(token, model, target, Qt::BottomEdge));
    fixture.manager.finishDrag(token, Qt::MoveAction);
    QTRY_VERIFY(fixture.manager.draggedTab() == nullptr);
    QCOMPARE(model->currentTab(), tab);
    QCOMPARE(tab->paneCount(), 3);
    QCOMPARE(tab->currentSession(), first);
    QCOMPARE(tab->paneForSession(first), pane);
    QCOMPARE(index.data(TerminalTab::PaneRole).value<PaneNode *>(), pane);
    QCOMPARE(pane->parentNode()->orientation(), Qt::Vertical);
    QCOMPARE(pane->parentNode()->first()->session(), target);
    QCOMPARE(pane->parentNode()->second(), pane);
    QCOMPARE(view(fixture.manager, pane), terminal.data());
}

void WindowManagerTest::movesPaneBetweenTabs_data()
{
    QTest::addColumn<bool>("otherWindow");
    QTest::newRow("same-window") << false;
    QTest::newRow("other-window") << true;
}

// Moving a pane preserves its process, selection and search in the destination tab.
void WindowManagerTest::movesPaneBetweenTabs()
{
    QFETCH(bool, otherWindow);
    Windows fixture;
    auto *sourceWindow = fixture.open();
    QVERIFY(sourceWindow);
    auto *source = fixture.manager.sessions(sourceWindow);
    auto *sourceTab = source->currentTab();
    auto *remaining = source->currentSession();
    QVERIFY(source->splitPane(Qt::RightEdge));
    auto *moving = source->currentSession();
    QTRY_COMPARE(moving->state(), Session::State::Running);
    auto *pane = sourceTab->paneForSession(moving);
    QPointer<TerminalView> terminal{view(fixture.manager, pane)};
    QVERIFY(terminal);
    moving->feed("KEEP_ONE\r\nKEEP_TWO\r\n");
    terminal->find(QStringLiteral("KEEP_"));
    QTRY_COMPARE(terminal->searchMatchCount(), 2);
    terminal->selectAll();
    const QString selection{terminal->selectedText()};
    QVERIFY(selection.contains(QStringLiteral("KEEP_ONE")));
    const auto pid = moving->processId();
    const auto sessionId = moving->id();

    auto *destinationWindow = sourceWindow;

    if (otherWindow) {
        destinationWindow = fixture.open();
        QVERIFY(destinationWindow);
    } else {
        source->newTab();
    }

    auto *destination = fixture.manager.sessions(destinationWindow);
    auto *targetTab = destination->currentTab();
    auto *target = destination->currentSession();
    targetTab->setCustomTitle(QStringLiteral("Destination"));
    const QString token{fixture.manager.beginPaneDrag(source, moving)};
    QVERIFY(!token.isEmpty());
    QCOMPARE(fixture.manager.draggedTab(), sourceTab);
    QCOMPARE(fixture.manager.draggedPane(), pane);
    QVERIFY(fixture.manager.acceptsPaneDrop(token, destination, target));
    QVERIFY(fixture.manager.dropPane(token, destination, target, Qt::RightEdge));
    QVERIFY(!fixture.manager.dropPane(token, destination, target, Qt::BottomEdge));
    fixture.manager.finishDrag(token, Qt::MoveAction);
    fixture.manager.finishDrag(token, Qt::MoveAction);
    QTRY_VERIFY(fixture.manager.draggedTab() == nullptr);
    QCOMPARE(sourceTab->paneCount(), 1);
    QCOMPARE(sourceTab->currentSession(), remaining);
    QCOMPARE(destination->currentTab(), targetTab);
    QCOMPARE(targetTab->paneCount(), 2);
    QCOMPARE(targetTab->currentSession(), moving);
    QCOMPARE(targetTab->customTitle(), QStringLiteral("Destination"));
    QCOMPARE(targetTab->paneForSession(moving), pane);
    QCOMPARE(view(fixture.manager, pane), terminal.data());
    QCOMPARE(terminal->selectedText(), selection);
    QCOMPARE(terminal->searchMatchCount(), 2);
    QCOMPARE(moving->processId(), pid);
    QCOMPARE(moving->id(), sessionId);
    QCOMPARE(moving->state(), Session::State::Running);
    QVERIFY(moving->sendInput(QStringLiteral("AFTER_TRANSFER\n")));
    QTRY_VERIFY(moving->historyText().contains(QStringLiteral("AFTER_TRANSFER")));
}

void WindowManagerTest::movesPaneToTabBar_data()
{
    QTest::addColumn<bool>("onlyPane");
    QTest::newRow("one-of-several") << false;
    QTest::newRow("only-pane") << true;
}

// Dropping a pane on a tab bar creates or moves its tab without losing its process.
void WindowManagerTest::movesPaneToTabBar()
{
    QFETCH(bool, onlyPane);
    Windows fixture;
    QPointer<QQuickWindow> sourceWindow{fixture.open()};
    QVERIFY(sourceWindow);
    auto *source = fixture.manager.sessions(sourceWindow);
    QPointer<TerminalTab> sourceTab{source->currentTab()};
    sourceTab->setCustomTitle(QStringLiteral("Source"));

    if (!onlyPane) {
        QVERIFY(source->splitPane(Qt::RightEdge));
    }

    auto *moving = source->currentSession();
    QTRY_COMPARE(moving->state(), Session::State::Running);
    auto *pane = sourceTab->paneForSession(moving);
    QPointer<TerminalView> terminal{view(fixture.manager, pane)};
    const auto pid = moving->processId();
    auto *destinationWindow = fixture.open();
    QVERIFY(destinationWindow);
    auto *destination = fixture.manager.sessions(destinationWindow);
    const QString token{fixture.manager.beginPaneDrag(source, moving)};
    QVERIFY(!token.isEmpty());
    QVERIFY(fixture.manager.dropTab(token, destination, 0));
    fixture.manager.finishDrag(token, Qt::MoveAction);
    QTRY_COMPARE(destination->count(), 2);
    auto *movedTab = destination->tabAt(0);
    QCOMPARE(destination->currentTab(), movedTab);
    QCOMPARE(movedTab->currentSession(), moving);
    QCOMPARE(movedTab->paneCount(), 1);
    QCOMPARE(movedTab->paneForSession(moving), pane);
    QCOMPARE(view(fixture.manager, pane), terminal.data());
    QCOMPARE(moving->processId(), pid);

    if (onlyPane) {
        QCOMPARE(movedTab, sourceTab.data());
        QCOMPARE(movedTab->customTitle(), QStringLiteral("Source"));
        QTRY_VERIFY(sourceWindow.isNull());
        QCOMPARE(fixture.manager.count(), 1);
    } else {
        QVERIFY(movedTab != sourceTab);
        QCOMPARE(sourceTab->customTitle(), QStringLiteral("Source"));
        QCOMPARE(sourceTab->paneCount(), 1);
        QCOMPARE(fixture.manager.count(), 2);
    }
}

// Merging a tab retains its split tree and active terminal under the destination's title.
void WindowManagerTest::mergesWholeTab()
{
    Windows fixture;
    QPointer<QQuickWindow> sourceWindow{fixture.open()};
    QVERIFY(sourceWindow);
    auto *source = fixture.manager.sessions(sourceWindow);
    QPointer<TerminalTab> sourceTab{source->currentTab()};
    auto *first = source->currentSession();
    QVERIFY(source->splitPane(Qt::RightEdge));
    auto *active = source->currentSession();
    QTRY_COMPARE(active->state(), Session::State::Running);
    QVERIFY(source->splitPane(Qt::BottomEdge));
    auto *third = source->currentSession();
    QTRY_COMPARE(third->state(), Session::State::Running);
    sourceTab->setCurrentSession(active);
    auto *subtree = sourceTab->root();
    subtree->setRatio(0.37);
    subtree->second()->setRatio(0.65);
    auto *firstPane = sourceTab->paneForSession(first);
    auto *activePane = sourceTab->paneForSession(active);
    auto *thirdPane = sourceTab->paneForSession(third);
    QPointer<TerminalView> firstView{view(fixture.manager, firstPane)};
    QPointer<TerminalView> activeView{view(fixture.manager, activePane)};
    QPointer<TerminalView> thirdView{view(fixture.manager, thirdPane)};
    const auto pid = active->processId();
    auto *destinationWindow = fixture.open();
    QVERIFY(destinationWindow);
    auto *destination = fixture.manager.sessions(destinationWindow);
    auto *targetTab = destination->currentTab();
    auto *target = destination->currentSession();
    targetTab->setCustomTitle(QStringLiteral("Destination"));
    QSignalSpy qmlWarnings{qmlEngine(sourceWindow), &QQmlEngine::warnings};
    QVERIFY(qmlWarnings.isValid());
    const QString token{fixture.manager.beginTabDrag(source, sourceTab)};
    QVERIFY(!token.isEmpty());
    QVERIFY(!fixture.manager.draggedPane());
    QVERIFY(fixture.manager.dropPane(token, destination, target, Qt::LeftEdge));
    fixture.manager.finishDrag(token, Qt::MoveAction);
    QTRY_VERIFY(sourceTab.isNull());
    QTRY_VERIFY(sourceWindow.isNull());
    QCOMPARE(qmlWarnings.size(), 0);
    QCOMPARE(fixture.manager.count(), 1);
    QCOMPARE(targetTab->paneCount(), 4);
    QCOMPARE(targetTab->root()->first(), subtree);
    QCOMPARE(targetTab->root()->second()->session(), target);
    QCOMPARE(subtree->ratio(), 0.37);
    QCOMPARE(subtree->second()->ratio(), 0.65);
    QCOMPARE(targetTab->currentSession(), active);
    QCOMPARE(targetTab->title(), QStringLiteral("Destination"));
    QCOMPARE(view(fixture.manager, firstPane), firstView.data());
    QCOMPARE(view(fixture.manager, activePane), activeView.data());
    QCOMPARE(view(fixture.manager, thirdPane), thirdView.data());
    QCOMPARE(active->processId(), pid);
    QCOMPARE(active->state(), Session::State::Running);
}

// Invalid tokens, self-drops and cancelled drags leave both layouts intact.
void WindowManagerTest::rejectsInvalidDrags()
{
    Windows fixture;
    auto *sourceWindow = fixture.open();
    auto *destinationWindow = fixture.open();
    QVERIFY(sourceWindow && destinationWindow);
    auto *source = fixture.manager.sessions(sourceWindow);
    auto *destination = fixture.manager.sessions(destinationWindow);
    auto *sourceTab = source->currentTab();
    auto *targetTab = destination->currentTab();
    auto *target = destination->currentSession();
    QVERIFY(source->splitPane(Qt::RightEdge));
    auto *moving = source->currentSession();
    auto *root = sourceTab->root();
    QVERIFY(fixture.manager.beginPaneDrag(source, target).isEmpty());
    QVERIFY(fixture.manager.beginTabDrag(source, targetTab).isEmpty());
    QString token{fixture.manager.beginPaneDrag(source, moving)};
    QVERIFY(!token.isEmpty());
    QVERIFY(fixture.manager.beginTabDrag(source, sourceTab).isEmpty());
    QVERIFY(!fixture.manager.acceptsDrag(QStringLiteral("unknown")));
    QVERIFY(!fixture.manager.dropTab(QStringLiteral("unknown"), destination, 0));
    fixture.manager.finishDrag(QStringLiteral("unknown"), Qt::MoveAction);
    QVERIFY(fixture.manager.acceptsDrag(token));
    QVERIFY(!fixture.manager.acceptsPaneDrop(token, source, moving));
    QVERIFY(!fixture.manager.dropPane(token, source, moving, Qt::LeftEdge));
    QVERIFY(!fixture.manager.dropPane(token, destination, target, Qt::Edge{}));
    QVERIFY(fixture.manager.dropPane(token, destination, target, Qt::LeftEdge));
    fixture.manager.finishDrag(token, Qt::IgnoreAction);
    fixture.manager.finishDrag(token, Qt::MoveAction);
    QTRY_VERIFY(fixture.manager.draggedTab() == nullptr);
    QCOMPARE(sourceTab->root(), root);
    QCOMPARE(sourceTab->paneCount(), 2);
    QCOMPARE(targetTab->paneCount(), 1);
    QCOMPARE(fixture.manager.count(), 2);
    token = fixture.manager.beginTabDrag(source, sourceTab);
    QVERIFY(!token.isEmpty());
    QVERIFY(!fixture.manager.acceptsPaneDrop(token, source, moving));
    QVERIFY(!fixture.manager.dropPane(token, source, moving, Qt::RightEdge));
    fixture.manager.finishDrag(token, Qt::IgnoreAction);
    QTRY_VERIFY(fixture.manager.draggedTab() == nullptr);
    QCOMPARE(sourceTab->root(), root);
}

void WindowManagerTest::sourcePaneCloses_data()
{
    QTest::addColumn<bool>("dropRecorded");
    QTest::newRow("before-drop") << false;
    QTest::newRow("after-drop") << true;
}

// Closing the dragged leaf cancels its transfer without moving the remaining tab.
void WindowManagerTest::sourcePaneCloses()
{
    QFETCH(bool, dropRecorded);
    Windows fixture;
    auto *sourceWindow = fixture.open();
    auto *destinationWindow = fixture.open();
    QVERIFY(sourceWindow && destinationWindow);
    auto *source = fixture.manager.sessions(sourceWindow);
    auto *destination = fixture.manager.sessions(destinationWindow);
    auto *tab = source->currentTab();
    auto *remaining = source->currentSession();
    auto *target = destination->currentSession();
    QVERIFY(source->splitPane(Qt::RightEdge));
    auto *moving = source->currentSession();
    QPointer<PaneNode> pane{tab->paneForSession(moving)};
    const QString token{fixture.manager.beginPaneDrag(source, moving)};
    QVERIFY(!token.isEmpty());

    if (dropRecorded) {
        QVERIFY(fixture.manager.dropPane(token, destination, target, Qt::RightEdge));
    }

    source->closePane(moving);
    QTRY_VERIFY(pane.isNull());

    if (!dropRecorded) {
        QVERIFY(!fixture.manager.acceptsDrag(token));
        QVERIFY(!fixture.manager.dropPane(token, destination, target, Qt::RightEdge));
    }

    fixture.manager.finishDrag(token, Qt::MoveAction);
    QTRY_VERIFY(fixture.manager.draggedTab() == nullptr);
    QCOMPARE(source->currentTab(), tab);
    QCOMPARE(tab->paneCount(), 1);
    QCOMPARE(tab->currentSession(), remaining);
    QCOMPARE(destination->count(), 1);
    QCOMPARE(destination->currentTab()->paneCount(), 1);
    QCOMPARE(destination->currentSession(), target);
    QCOMPARE(fixture.manager.count(), 2);
}

void WindowManagerTest::destinationChanges_data()
{
    QTest::addColumn<QString>("change");
    QTest::newRow("leaf-closes") << QStringLiteral("close-leaf");
    QTest::newRow("leaf-moves") << QStringLiteral("move-leaf");
    QTest::newRow("window-closes") << QStringLiteral("close-window");
    QTest::newRow("insertion-tab-closes") << QStringLiteral("close-tab");
}

// A changed destination invalidates a recorded drop before any source ownership changes.
void WindowManagerTest::destinationChanges()
{
    QFETCH(QString, change);
    Windows fixture;
    auto *sourceWindow = fixture.open();
    QPointer<QQuickWindow> destinationWindow{fixture.open()};
    QVERIFY(sourceWindow && destinationWindow);
    auto *source = fixture.manager.sessions(sourceWindow);
    auto *destination = fixture.manager.sessions(destinationWindow);
    QVERIFY(source->splitPane(Qt::RightEdge));
    auto *moving = source->currentSession();
    auto *sourceTab = source->currentTab();
    auto *sourceRoot = sourceTab->root();
    auto *pane = sourceTab->paneForSession(moving);
    const QString token{fixture.manager.beginPaneDrag(source, moving)};
    QVERIFY(!token.isEmpty());

    if (change == QLatin1StringView{"close-tab"}) {
        QPointer<TerminalTab> target{destination->currentTab()};
        destination->newTab();
        QVERIFY(fixture.manager.dropTab(token, destination, 0));
        destination->closeTab(0);
        QTRY_VERIFY(target.isNull());
    } else {
        QVERIFY(destination->splitPane(Qt::RightEdge));
        auto *target = destination->currentSession();
        QPointer<PaneNode> targetPane{destination->currentTab()->paneForSession(target)};
        QVERIFY(fixture.manager.dropPane(token, destination, target, Qt::RightEdge));

        if (change == QLatin1StringView{"close-leaf"}) {
            destination->closePane(target);
            QTRY_VERIFY(targetPane.isNull());
        } else if (change == QLatin1StringView{"move-leaf"}) {
            destination->movePaneToTab(target);
            QCOMPARE(destination->count(), 2);
        } else {
            destination->closeAll(true);
            QTRY_VERIFY(destinationWindow.isNull());
        }
    }

    fixture.manager.finishDrag(token, Qt::MoveAction);
    QTRY_VERIFY(fixture.manager.draggedTab() == nullptr);
    QCOMPARE(source->currentTab(), sourceTab);
    QCOMPARE(sourceTab->root(), sourceRoot);
    QCOMPARE(sourceTab->paneCount(), 2);
    QCOMPARE(sourceTab->paneForSession(moving), pane);
    QCOMPARE(sourceTab->currentSession(), moving);
}

void WindowManagerTest::splitTargetsPane_data()
{
    QTest::addColumn<Qt::Edge>("edge");
    QTest::newRow("left") << Qt::LeftEdge;
    QTest::newRow("right") << Qt::RightEdge;
    QTest::newRow("above") << Qt::TopEdge;
    QTest::newRow("below") << Qt::BottomEdge;
}

// A split request targets its specified pane rather than the active tab or window.
void WindowManagerTest::splitTargetsPane()
{
    QFETCH(Qt::Edge, edge);
    Windows fixture;
    auto *targetWindow = fixture.open();
    QVERIFY(targetWindow);
    auto *model = fixture.manager.sessions(targetWindow);
    auto *targetTab = model->currentTab();
    auto *target = model->currentSession();
    QVERIFY(model->splitPane(Qt::RightEdge));
    auto *sibling = model->currentSession();
    model->newTab();
    auto *otherTab = model->currentTab();
    auto *otherWindow = fixture.open();
    QVERIFY(otherWindow);
    otherWindow->requestActivate();
    QVERIFY(QTest::qWaitForWindowActive(otherWindow));
    auto *otherModel = fixture.manager.sessions(otherWindow);
    auto *otherSession = otherModel->currentSession();
    const LaunchOptions options{.splitEdge = edge, .targetId = target->id()};
    QCOMPARE(fixture.manager.launch(options), targetWindow);
    QCOMPARE(model->count(), 2);
    QCOMPARE(model->currentTab(), targetTab);
    QCOMPARE(targetTab->paneCount(), 3);
    QCOMPARE(targetTab->root()->second()->session(), sibling);
    QCOMPARE(otherTab->paneCount(), 1);
    QCOMPARE(otherModel->count(), 1);
    QCOMPARE(otherModel->currentSession(), otherSession);
    auto *created = targetTab->currentSession();
    QVERIFY(created != target);
    QVERIFY(!created->id().isNull());
    QVERIFY(created->id() != target->id());
    const bool horizontal{edge == Qt::LeftEdge || edge == Qt::RightEdge};
    const bool before{edge == Qt::LeftEdge || edge == Qt::TopEdge};
    auto *branch = targetTab->paneForSession(target)->parentNode();
    QCOMPARE(branch->orientation(), horizontal ? Qt::Horizontal : Qt::Vertical);
    QCOMPARE(branch->first()->session(), before ? created : target);
    QCOMPARE(branch->second()->session(), before ? target : created);
    QTRY_COMPARE(created->state(), Session::State::Running);
}

void WindowManagerTest::splitLaunchOptions_data()
{
    QTest::addColumn<bool>("explicitPreset");
    QTest::newRow("inherited-preset") << false;
    QTest::newRow("explicit-preset") << true;
}

// Split launches honor command, directory and preset choices and assign their own session IDs.
void WindowManagerTest::splitLaunchOptions()
{
    QFETCH(bool, explicitPreset);
    Windows fixture;
    auto *window = fixture.open();
    QVERIFY(window);
    auto *model = fixture.manager.sessions(window);
    auto *target = model->currentSession();
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QVERIFY(fixture.presets.savePreset(
        QStringLiteral("Split task"),
        {.command = {QStringLiteral("/bin/false")}, .environment = {QStringLiteral("KWI_SESSION_ID=preset-value"), QStringLiteral("KWI_SPLIT_RECIPE=named")}}));
    const LaunchOptions options{
        .launch = {.command =
                       QStringList{
                           QStringLiteral("/bin/sh"),
                           QStringLiteral("-c"),
                           QStringLiteral(
                               "printf 'ID=%s\\nDIRECTORY=%s\\nPRESET=%s\\nEND\\n' \"$KWI_SESSION_ID\" \"$PWD\" \"$KWI_SPLIT_RECIPE\"; read -r ack; exit 9")},
                   .directory = directory.path()},
        .presetName = explicitPreset ? QStringLiteral("Split task") : QString{},
        .splitEdge = Qt::RightEdge,
        .targetId = target->id(),
        .hold = true};
    QCOMPARE(fixture.manager.launch(options), window);
    auto *created = model->currentSession();
    QVERIFY(created != target);
    // Receive the output before the child revokes its FreeBSD controlling TTY.
    QTRY_VERIFY(created->historyText().contains(QStringLiteral("\nEND")));
    QVERIFY(created->sendInput(QStringLiteral("\n")));
    QTRY_COMPARE(created->state(), Session::State::Exited);
    QCOMPARE(created->exitCode(), 9);
    QVERIFY(created->holdOpen());
    QCOMPARE(model->currentTab()->paneCount(), 2);
    QVERIFY(created->id() != target->id());
    QVERIFY(created->historyText().contains(QStringLiteral("ID=%1\n").arg(created->id().toString(QUuid::WithoutBraces))));
    QVERIFY(created->historyText().contains(QStringLiteral("DIRECTORY=%1\n").arg(directory.path())));
    QVERIFY(created->historyText().contains(explicitPreset ? QStringLiteral("PRESET=named") : QStringLiteral("PRESET=\n")));
    QCOMPARE(created->currentPresetName(), explicitPreset ? QStringLiteral("Split task") : target->currentPresetName());
    QCOMPARE(fixture.manager.launch({.splitEdge = Qt::BottomEdge, .targetId = created->id()}), window);
    QCOMPARE(model->currentTab()->paneCount(), 3);
}

// Per-launch title policy can override the preset for both new tabs and split panes.
void WindowManagerTest::launchTitlePolicyOverrides()
{
    Windows fixture;
    auto *window = fixture.open();
    QVERIFY(window);
    auto *model = fixture.manager.sessions(window);

    LaunchOptions suppress;
    suppress.newTab = true;
    suppress.presetName = QStringLiteral("Transfer test");
    suppress.suppressApplicationTitle = true;
    QCOMPARE(fixture.manager.launch(suppress), window);
    auto *suppressed = model->currentSession();
    QVERIFY(!suppressed->presetSuppressApplicationTitle());
    QVERIFY(suppressed->suppressApplicationTitle());
    QCOMPARE(suppressed->title(), QStringLiteral("Transfer test"));

    auto *editor = fixture.manager.presetEditorFor(model);
    QVERIFY(editor->load(QStringLiteral("Transfer test")));
    editor->setTabTitle(QStringLiteral("Fixed profile title"));
    editor->setSuppressApplicationTitle(true);
    QVERIFY(editor->save());

    LaunchOptions allow;
    allow.splitEdge = Qt::RightEdge;
    allow.targetId = suppressed->id();
    allow.presetName = QStringLiteral("Transfer test");
    allow.suppressApplicationTitle = false;
    QCOMPARE(fixture.manager.launch(allow), window);
    auto *allowed = model->currentSession();
    QVERIFY(allowed->presetSuppressApplicationTitle());
    QVERIFY(!allowed->suppressApplicationTitle());
    QCOMPARE(allowed->title(), QStringLiteral("Fixed profile title"));
}

// Hidden presets disappear from menus while explicit launches continue to work.
void WindowManagerTest::hiddenPresetsRemainExplicitlyLaunchable()
{
    Windows fixture;
    auto *window = fixture.open();
    QVERIFY(window);
    auto *model = fixture.manager.sessions(window);
    auto *editor = fixture.manager.presetEditorFor(model);
    QVERIFY(editor->load(QStringLiteral("Transfer test")));
    QTemporaryDir backgroundDirectory;
    QVERIFY(backgroundDirectory.isValid());
    QImage backgroundImage(QSize(2, 2), QImage::Format_RGB32);
    backgroundImage.fill(Qt::red);
    const QString backgroundPath{backgroundDirectory.filePath(QStringLiteral("profile-background.png"))};
    QVERIFY(backgroundImage.save(backgroundPath));
    editor->setHidden(true);
    editor->setIcon(QStringLiteral("🧭"));
    editor->setBackgroundOpacity(0.75);
    editor->setUseAcrylic(1);
    editor->setUnfocusedUseAcrylic(-1);
    editor->setRetroTerminalEffect(1);
    editor->setUnfocusedRetroTerminalEffect(0);
    editor->setBackgroundImageSource(backgroundPath);
    editor->setBackgroundImageOpacity(0.6);
    QVERIFY(editor->save());

    const auto visibleEntries = fixture.presets.visibleEntries();
    QVERIFY(std::none_of(visibleEntries.cbegin(), visibleEntries.cend(), [](const QVariant &entry) {
        return entry.toMap().value(QStringLiteral("name")).toString() == QLatin1String("Transfer test");
    }));

    LaunchOptions explicitLaunch;
    explicitLaunch.newTab = true;
    explicitLaunch.presetName = QStringLiteral("Transfer test");
    QCOMPARE(fixture.manager.launch(explicitLaunch), window);
    QCOMPARE(model->currentSession()->currentPresetName(), QStringLiteral("Transfer test"));
    QCOMPARE(model->currentSession()->presetIcon(), QStringLiteral("🧭"));
    QVERIFY(!model->currentSession()->presetIconIsImage());
    QCOMPARE(model->currentSession()->presetUseAcrylic(), 1);
    QCOMPARE(model->currentSession()->presetUnfocusedUseAcrylic(), -1);
    QCOMPARE(model->currentSession()->presetRetroTerminalEffect(), 1);
    QCOMPARE(model->currentSession()->presetUnfocusedRetroTerminalEffect(), 0);
    auto *windowBackground = window->findChild<QObject *>(QStringLiteral("windowProfileBackgroundImage"));
    QVERIFY(windowBackground);
    QVERIFY(!windowBackground->property("visible").toBool());
    auto *terminalPane = fixture.manager.paneContent(model->currentTab()->paneForSession(model->currentSession()))->property("terminalPane").value<QObject *>();
    QVERIFY(terminalPane);
    QCOMPARE(terminalPane->property("backgroundImageSource").toUrl().toLocalFile(), backgroundPath);
    fixture.settings.setProfileBackgroundImageAcrossWindow(true);
    QTRY_VERIFY_WITH_TIMEOUT(windowBackground->property("visible").toBool(), 5000);
    QCOMPARE(windowBackground->property("source").toUrl().toLocalFile(), backgroundPath);
    QCOMPARE(windowBackground->property("opacity").toReal(), 0.6);
    QVERIFY(terminalPane->property("backgroundImageAcrossWindow").toBool());
    QVERIFY(terminalPane->property("backgroundImageSource").toUrl().isEmpty());
    fixture.settings.setProfileBackgroundImageAcrossWindow(false);
    QTRY_VERIFY_WITH_TIMEOUT(!windowBackground->property("visible").toBool(), 5000);
    QVERIFY(!terminalPane->property("backgroundImageAcrossWindow").toBool());
    QCOMPARE(terminalPane->property("backgroundImageSource").toUrl().toLocalFile(), backgroundPath);
    auto *scanlines = findVisualItem(window->contentItem(), QStringLiteral("retroScanlinesOverlay"));
    QVERIFY(scanlines);
    QTRY_VERIFY_WITH_TIMEOUT(scanlines->isVisible(), 5000);
    auto *retroEffectAction = window->findChild<QObject *>(QStringLiteral("toggleRetroEffectAction"));
    QVERIFY(retroEffectAction && retroEffectAction->property("enabled").toBool());
    QVERIFY(retroEffectAction->property("checked").toBool());
    QVERIFY(QMetaObject::invokeMethod(retroEffectAction, "trigger"));
    QCOMPARE(model->currentSession()->retroTerminalEffectOverride(), 0);
    QVERIFY(!retroEffectAction->property("checked").toBool());
    QTRY_VERIFY_WITH_TIMEOUT(!scanlines->isVisible(), 5000);
    QVERIFY(QMetaObject::invokeMethod(retroEffectAction, "trigger"));
    QCOMPARE(model->currentSession()->retroTerminalEffectOverride(), -1);
    QVERIFY(retroEffectAction->property("checked").toBool());
    QTRY_VERIFY_WITH_TIMEOUT(scanlines->isVisible(), 5000);
    QTRY_VERIFY_WITH_TIMEOUT(window->property("profileBlurState").toMap().value(QStringLiteral("overrideActive")).toBool(), 5000);
    QTRY_COMPARE_WITH_TIMEOUT(window->property("profileBlurState").toMap().value(QStringLiteral("rectangles")).toList().size(), 1, 5000);
    fixture.settings.setProfileBackgroundImageAcrossWindow(true);
    LaunchOptions imageSplit;
    imageSplit.splitEdge = Qt::RightEdge;
    imageSplit.targetId = model->currentSession()->id();
    imageSplit.presetName = QStringLiteral("Transfer test");
    QCOMPARE(fixture.manager.launch(imageSplit), window);
    QTRY_COMPARE_WITH_TIMEOUT(model->currentTab()->paneCount(), 2, 5000);
    QTRY_VERIFY_WITH_TIMEOUT(windowBackground->property("visible").toBool(), 5000);
    for (int index = 0; index < model->currentTab()->paneCount(); ++index) {
        auto *pane = model->currentTab()->paneForSession(model->currentTab()->sessionAt(index));
        QVERIFY(pane);
        auto *content = fixture.manager.paneContent(pane);
        QVERIFY(content);
        auto *imagePane = content->property("terminalPane").value<QObject *>();
        QVERIFY(imagePane);
        QVERIFY(imagePane->property("backgroundImageAcrossWindow").toBool());
        QVERIFY(imagePane->property("backgroundImageSource").toUrl().isEmpty());
        auto *paneView = view(fixture.manager, pane);
        QVERIFY(paneView && paneView->backgroundImageVisible());
    }
    fixture.settings.setProfileBackgroundImageAcrossWindow(false);
    QTRY_VERIFY_WITH_TIMEOUT(!windowBackground->property("visible").toBool(), 5000);
    for (int index = 0; index < model->currentTab()->paneCount(); ++index) {
        auto *pane = model->currentTab()->paneForSession(model->currentTab()->sessionAt(index));
        auto *content = fixture.manager.paneContent(pane);
        auto *imagePane = content->property("terminalPane").value<QObject *>();
        QVERIFY(!imagePane->property("backgroundImageAcrossWindow").toBool());
        QCOMPARE(imagePane->property("backgroundImageSource").toUrl().toLocalFile(), backgroundPath);
    }
    QTRY_COMPARE_WITH_TIMEOUT(window->property("profileBlurState").toMap().value(QStringLiteral("rectangles")).toList().size(), 2, 5000);
    const auto hasTabEmoji = [window] {
        for (int index = 0; index < 4; ++index) {
            const auto *label = findVisualItem(window->contentItem(), QStringLiteral("terminalTabProfileEmoji%1").arg(index));
            if (label && label->property("text").toString() == QStringLiteral("🧭") && label->isVisible())
                return true;
        }
        return false;
    };
    QTRY_VERIFY_WITH_TIMEOUT(hasTabEmoji(), 5000);

    editor->setHidden(false);
    QVERIFY(editor->save());
    QObject *launchAction = nullptr;
    QTRY_VERIFY_WITH_TIMEOUT((launchAction = window->findChild<QObject *>(QStringLiteral("launchPreset_Transfer test"))) != nullptr, 5000);
    QCOMPARE(launchAction->property("text").toString(), QStringLiteral("🧭 Transfer test"));
}

// Missing or closed split targets leave existing tabs and processes unchanged.
void WindowManagerTest::missingSplitTargets()
{
    Windows fixture;
    const LaunchOptions unknown{.splitEdge = Qt::RightEdge, .targetId = QUuid::createUuid()};
    QVERIFY(!fixture.manager.launch(unknown));
    QCOMPARE(fixture.manager.count(), 0);
    auto *window = fixture.open();
    QVERIFY(window);
    auto *model = fixture.manager.sessions(window);
    QPointer<TerminalSession> target{model->currentSession()};
    const auto targetId = target->id();
    model->newTab();
    auto *remaining = model->currentSession();
    QTRY_COMPARE(remaining->state(), Session::State::Running);
    const auto pid = remaining->processId();
    QVERIFY(!fixture.manager.launch(unknown));
    QCOMPARE(model->count(), 2);
    QCOMPARE(model->currentSession(), remaining);
    model->closePane(target);
    QTRY_VERIFY(target.isNull());
    QVERIFY(!fixture.manager.launch({.splitEdge = Qt::BottomEdge, .targetId = targetId}));
    QCOMPARE(fixture.manager.count(), 1);
    QCOMPARE(model->count(), 1);
    QCOMPARE(model->currentSession(), remaining);
    QCOMPARE(remaining->processId(), pid);
    QCOMPARE(remaining->state(), Session::State::Running);
}

void WindowManagerTest::windowPopups()
{
    Windows fixture;
    fixture.settings.setShowMenuBar(false);
    auto *window = fixture.open();
    QVERIFY(window);
    window->requestActivate();
    QVERIFY(QTest::qWaitForWindowActive(window));
    QTRY_VERIFY(qobject_cast<TerminalView *>(window->activeFocusItem()));
    auto *terminal = window->activeFocusItem();
    const auto find = [window](const QString &name) {
        return window->findChild<QObject *>(name);
    };
    QVERIFY(!find(QStringLiteral("applicationMenu")));
    QVERIFY(!find(QStringLiteral("newTabPresetMenu")));
    QVERIFY(!find(QStringLiteral("terminalContextMenu")));
    QVERIFY(!find(QStringLiteral("chooserDialog")));

    QTest::keyClick(window, Qt::Key_F10, Qt::ShiftModifier);
    auto *menu = find(QStringLiteral("applicationMenu"));
    QVERIFY(menu);
    QTRY_VERIFY(menu->property("opened").toBool());
    QVERIFY(QMetaObject::invokeMethod(menu, "close"));
    QTRY_VERIFY(!menu->property("visible").toBool());
    auto *button = find(QStringLiteral("applicationMenuButton"));
    QVERIFY(button);
    QVERIFY(QMetaObject::invokeMethod(button, "click"));
    QTRY_VERIFY(menu->property("opened").toBool());
    QCOMPARE(window->findChildren<QObject *>(QStringLiteral("applicationMenu")).size(), 1);
    QVERIFY(QMetaObject::invokeMethod(menu, "close"));
    QTRY_VERIFY(!menu->property("visible").toBool());

    QTest::mouseClick(window, Qt::RightButton, Qt::NoModifier, terminal->mapToScene(terminal->boundingRect().center()).toPoint());
    auto *contextMenu = find(QStringLiteral("terminalContextMenu"));
    QVERIFY(contextMenu);
    QTRY_VERIFY(contextMenu->property("opened").toBool());
    QVERIFY(QMetaObject::invokeMethod(contextMenu, "close"));
    QTRY_VERIFY(!contextMenu->property("visible").toBool());

    QTest::keyClick(window, Qt::Key_O, Qt::ControlModifier | Qt::ShiftModifier);
    auto *chooser = find(QStringLiteral("chooserDialog"));
    QVERIFY(chooser);
    QTRY_VERIFY(chooser->property("opened").toBool());
    QVERIFY(!window->property("terminalActionsEnabled").toBool());
    QVERIFY(QMetaObject::invokeMethod(chooser, "reject"));
    QTRY_COMPARE(window->activeFocusItem(), terminal);
}

void WindowManagerTest::applicationMenuStaysVisible_data()
{
    QTest::addColumn<TerminalSettings::TabBarPosition>("position");
    QTest::newRow("top") << TerminalSettings::Top;
    QTest::newRow("bottom") << TerminalSettings::Bottom;
    QTest::newRow("left") << TerminalSettings::Left;
}

void WindowManagerTest::applicationMenuStaysVisible()
{
    QFETCH(TerminalSettings::TabBarPosition, position);
    Windows fixture;
    fixture.settings.setShowMenuBar(true);
    fixture.settings.setAutoHideTabBar(true);
    fixture.settings.setTabBarPosition(position);
    auto *window = fixture.open();
    QVERIFY(window);

    auto *button = findVisualItem(window->contentItem(), QStringLiteral("applicationMenuButton"));
    QVERIFY(button);
    QTRY_VERIFY(button->isVisible() && button->width() > 0);
    QVERIFY(!window->property("tabBarVisible").toBool());
    QVERIFY(!window->findChild<QQuickItem *>(QStringLiteral("traditionalMenuBar")));

    window->resize(window->width(), window->minimumHeight());
    window->requestActivate();
    QVERIFY(QTest::qWaitForWindowActive(window));
    QTRY_VERIFY(window->property("terminalActionsEnabled").toBool());
    QVERIFY(QMetaObject::invokeMethod(button, "click"));
    auto *menu = window->findChild<QObject *>(QStringLiteral("applicationMenu"));
    QVERIFY(menu);
    QTRY_VERIFY(menu->property("opened").toBool());
    auto *items = menu->property("contentItem").value<QQuickItem *>();
    QVERIFY(items);
    auto *popupWindow = items->window();
    QVERIFY(popupWindow);
    QVERIFY(popupWindow != window);
    QVERIFY(QTest::qWaitForWindowExposed(popupWindow));
    // The grouped application menu is intentionally shorter than the old
    // flat list. A natural-size popup may now fit the terminal; test the
    // independent popup and screen bounds, not an obsolete minimum height.
    QTRY_VERIFY(popupWindow->height() > 0 && items->height() > 0);
    QVERIFY(popupWindow->screen());
    QTRY_VERIFY(popupWindow->height() <= popupWindow->screen()->availableGeometry().height());

    // A window-modal popup blocks its own terminal commands.
    auto *desktop = window->property("desktopIntegration").value<QObject *>();
    QVERIFY(desktop);
    QVERIFY(!desktop->property("windowBlocked").toBool());
    QVERIFY(window->property("terminalActionsEnabled").toBool());
    for (const auto *name : {"actionPickerAction", "searchPanesAction", "sessionDetailsAction"}) {
        auto *action = window->findChild<QObject *>(QString::fromLatin1(name));
        QVERIFY2(action && action->property("enabled").toBool(), name);
    }

    const auto itemAt = [](QObject *parent, int index) {
        QQuickItem *item = nullptr;
        QMetaObject::invokeMethod(parent, "itemAt", Q_RETURN_ARG(QQuickItem *, item), Q_ARG(int, index));
        return item;
    };
    // Find an Action, nine categories, Quit and two separators.
    QCOMPARE(menu->property("count").toInt(), 13);
    const QList<QPair<QString, QString>> categories{
        {QStringLiteral("File"), QStringLiteral("newTabAction")},
        {QStringLiteral("Edit"), QStringLiteral("copyAction")},
        {QStringLiteral("View"), QStringLiteral("sessionDetailsAction")},
        {QStringLiteral("Tabs"), QStringLiteral("organizeTabsAction")},
        {QStringLiteral("Panes"), QStringLiteral("searchPanesAction")},
        {QStringLiteral("Output"), QStringLiteral("recordingsAction")},
        {QStringLiteral("Tools"), QStringLiteral("sshAction")},
        {QStringLiteral("Settings"), QStringLiteral("settingsAction")},
        {QStringLiteral("Help"), QStringLiteral("aboutAction")},
    };
    for (int index = 0; index < categories.size(); ++index) {
        auto *row = itemAt(menu, index + 2);
        QVERIFY(row && row->isEnabled());
        auto *category = row->property("subMenu").value<QObject *>();
        QVERIFY(category);
        const auto &[title, name] = categories.at(index);
        QCOMPARE(category->property("title").toString(), title);
        auto *action = window->findChild<QObject *>(name);
        QVERIFY(action);
        bool found = false;
        for (int child = 0; child < category->property("count").toInt(); ++child) {
            auto *entry = itemAt(category, child);
            QVERIFY(entry);
            if (entry->property("action").value<QObject *>() == action) {
                found = true;
                break;
            }
        }
        QVERIFY2(found, qPrintable(name));
    }

    auto *editRow = itemAt(menu, 3);
    QVERIFY(editRow);
    auto *editMenu = editRow->property("subMenu").value<QObject *>();
    QVERIFY(editMenu);
    for (const auto *name : {"copyWithStylesAction", "copyWithControlSequencesAction", "pasteSlowAction", "advancedPasteAction",
                             "pasteEscapeSpecialAction", "pasteFileBase64Action", "pasteFasterAction", "pasteSlowerAction",
                             "pasteSlowFasterAction", "pasteSlowSlowerAction"}) {
        auto *action = window->findChild<QObject *>(QString::fromLatin1(name));
        QVERIFY2(action, name);
        bool found = false;
        for (int child = 0; child < editMenu->property("count").toInt(); ++child) {
            auto *entry = itemAt(editMenu, child);
            QVERIFY(entry);
            if (entry->property("action").value<QObject *>() == action) {
                found = true;
                break;
            }
        }
        QVERIFY2(found, name);
    }

    auto *first = itemAt(menu, 0);
    QVERIFY(first && first->isEnabled());
    QTest::mouseClick(items->window(), Qt::LeftButton, Qt::NoModifier, first->mapToScene(first->boundingRect().center()).toPoint());
    QTRY_VERIFY(!menu->property("visible").toBool());
    QTRY_VERIFY(window->findChild<QObject *>(QStringLiteral("actionPicker")));
    auto *picker = window->findChild<QObject *>(QStringLiteral("actionPicker"));
    QTRY_VERIFY(picker->property("visible").toBool());
    QVERIFY(!window->property("terminalActionsEnabled").toBool());
    QVERIFY(QMetaObject::invokeMethod(picker, "close"));
    QTRY_VERIFY(window->property("terminalActionsEnabled").toBool());

    QVERIFY(QMetaObject::invokeMethod(button, "click"));
    QTRY_VERIFY(menu->property("opened").toBool());
    popupWindow = items->window();
    QVERIFY(popupWindow && popupWindow != window);
    QVERIFY(QTest::qWaitForWindowExposed(popupWindow));

    // Dispatch File > New Tab through the popup, including the nested menu.
    auto *fileRow = itemAt(menu, 2);
    auto *fileMenu = fileRow->property("subMenu").value<QObject *>();
    QTest::mouseClick(popupWindow, Qt::LeftButton, Qt::NoModifier, fileRow->mapToScene(fileRow->boundingRect().center()).toPoint());
    QTRY_VERIFY(fileMenu->property("opened").toBool());
    auto *newTab = itemAt(fileMenu, 0);
    QVERIFY(newTab && newTab->isEnabled() && newTab->window());
    QVERIFY(QTest::qWaitForWindowExposed(newTab->window()));
    QTest::mouseClick(newTab->window(), Qt::LeftButton, Qt::NoModifier, newTab->mapToScene(newTab->boundingRect().center()).toPoint());
    QTRY_COMPARE(fixture.manager.sessions(window)->count(), 2);
    QTRY_VERIFY(!menu->property("visible").toBool());

    QVERIFY(QMetaObject::invokeMethod(button, "click"));
    QTRY_VERIFY(menu->property("opened").toBool());
    popupWindow = items->window();
    QVERIFY(popupWindow && popupWindow != window);
    QVERIFY(QTest::qWaitForWindowExposed(popupWindow));

    // Exercise the actual screen-limited viewport. Only constrain menus that
    // would otherwise fit in full on this display.
    if (items->property("contentHeight").toReal() <= items->height()) {
        // Constrain by actual content, not terminal height: the hierarchical
        // menu can naturally fit even a minimum-height terminal window.
        const auto constrainedHeight = qMin(qreal(window->height()), items->property("contentHeight").toReal() / 2);
        QVERIFY(constrainedHeight > 0);
        QVERIFY(menu->setProperty("height", constrainedHeight));
        QTRY_VERIFY(items->height() <= constrainedHeight);
    }
    QSignalSpy frames(popupWindow, &QQuickWindow::frameSwapped);
    popupWindow->update();
    QTRY_VERIFY(!frames.isEmpty());
    QTRY_VERIFY(items->property("contentHeight").toReal() > items->height());
    QVERIFY(items->property("interactive").toBool());
    const auto start = items->property("contentY").toReal();
    const auto wheelPosition = items->mapToScene(items->boundingRect().center());
    QTest::wheelEvent(popupWindow, wheelPosition, QPoint(0, -120));
    const auto afterNotch = items->property("contentY").toReal();
    QElapsedTimer settleTimer;
    settleTimer.start();
    QTRY_VERIFY_WITH_TIMEOUT(!items->property("moving").toBool(), 1000);
    const auto settled = items->property("contentY").toReal();
    const auto wheelResult = QStringLiteral("Wheel offset immediately: %1 px, after %2 ms: %3 px")
                                 .arg(afterNotch - start).arg(settleTimer.elapsed()).arg(settled - start);
    QVERIFY2(afterNotch > start && afterNotch == settled, qPrintable(wheelResult));
    QTest::wheelEvent(popupWindow, wheelPosition, QPoint(0, 1), QPoint(0, 12), Qt::NoModifier, Qt::ScrollUpdate);
    QCOMPARE(items->property("contentY").toReal(), qMax(start, afterNotch - 12));
    QTest::wheelEvent(popupWindow, wheelPosition, QPoint(0, 1), QPoint(0, 12), Qt::NoModifier, Qt::ScrollMomentum);
    QCOMPARE(items->property("contentY").toReal(), qMax(start, afterNotch - 12));
    for (int step = 0; step < 20 && !items->property("atYEnd").toBool(); ++step) {
        const auto previous = items->property("contentY").toReal();
        QTest::wheelEvent(popupWindow, wheelPosition, QPoint(0, -120));
        QTRY_VERIFY_WITH_TIMEOUT(items->property("contentY").toReal() > previous, 1000);
        QTRY_VERIFY_WITH_TIMEOUT(!items->property("moving").toBool(), 1000);
    }
    QVERIFY(items->property("atYEnd").toBool());
    QTest::wheelEvent(popupWindow, wheelPosition, QPoint(0, 120));
    QTRY_VERIFY_WITH_TIMEOUT(!items->property("atYEnd").toBool(), 1000);
    QTRY_VERIFY_WITH_TIMEOUT(!items->property("moving").toBool(), 1000);

    // Menu hover changes currentIndex with OtherFocusReason.
    QVERIFY(menu->setProperty("currentIndex", 1));
    const auto partialScroll = start + 10;
    QVERIFY(items->setProperty("contentY", partialScroll));
    QVERIFY(menu->setProperty("currentIndex", 0));
    QCoreApplication::processEvents();
    QCOMPARE(items->property("contentY").toReal(), partialScroll);

    // Keyboard navigation still scrolls to the active row.
    QVERIFY(items->setProperty("contentY", start));
    const auto count = menu->property("count").toInt();
    for (int key = 0; key < count && items->property("contentY").toReal() <= start; ++key) {
        QTest::keyClick(popupWindow, Qt::Key_Down);
    }
    QTRY_VERIFY_WITH_TIMEOUT(items->property("contentY").toReal() > start, 1000);
    QTest::keyClick(popupWindow, Qt::Key_Escape);
    QTRY_VERIFY(!menu->property("visible").toBool());
}

void WindowManagerTest::traditionalMenuAutoHides()
{
    Windows fixture;
    fixture.settings.setShowMenuBar(true);
    auto *window = fixture.open();
    QVERIFY(window);
    window->requestActivate();
    QVERIFY(QTest::qWaitForWindowActive(window));
    QTRY_VERIFY(qobject_cast<TerminalView *>(window->activeFocusItem()));
    auto *terminal = window->activeFocusItem();
    const auto menuBar = [window] {
        return window->findChild<QQuickItem *>(QStringLiteral("traditionalMenuBar"));
    };

    QVERIFY(!menuBar());
    QTest::keyClick(window, Qt::Key_F, Qt::AltModifier);
    QCoreApplication::processEvents();
    QVERIFY(!menuBar());
    QCOMPARE(window->activeFocusItem(), terminal);

    QTest::keyClick(window, Qt::Key_Alt);
    QTRY_VERIFY(menuBar() && menuBar()->hasActiveFocus());
    QTest::keyClick(window, Qt::Key_Alt);
    QTRY_VERIFY(!menuBar());
    QTRY_COMPARE(window->activeFocusItem(), terminal);

    QTest::keyClick(window, Qt::Key_Alt);
    QTRY_VERIFY(menuBar() && menuBar()->hasActiveFocus());
    QTest::keyClick(window, Qt::Key_Escape);
    QTRY_VERIFY(!menuBar());
    QTRY_COMPARE(window->activeFocusItem(), terminal);

    QTest::keyClick(window, Qt::Key_Alt);
    QTRY_VERIFY(menuBar());
    const auto *bar = menuBar();
    QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, bar->mapToScene(QPointF{20, bar->height() / 2}).toPoint());
    QTRY_VERIFY(bar->property("fileMenu").value<QObject *>()->property("opened").toBool());
    QTest::keyClick(window, Qt::Key_Escape);
    QTRY_VERIFY(!menuBar());
    QTRY_COMPARE(window->activeFocusItem(), terminal);

    QTest::keyClick(window, Qt::Key_Alt);
    QTRY_VERIFY(menuBar());
    QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, terminal->mapToScene(terminal->boundingRect().center()).toPoint());
    QTRY_VERIFY(!menuBar());

    QTest::keyClick(window, Qt::Key_Alt);
    QTRY_VERIFY(menuBar());
    QTest::keyClick(window, Qt::Key_F);
    QTRY_VERIFY(menuBar() && menuBar()->property("fileMenu").value<QObject *>()->property("opened").toBool());
    QTest::keyClick(window, Qt::Key_Escape);
    QTRY_VERIFY(!menuBar());

    QTest::keyClick(window, Qt::Key_F10, Qt::ShiftModifier);
    QTRY_VERIFY(menuBar() && menuBar()->property("fileMenu").value<QObject *>()->property("opened").toBool());
    QTest::keyClick(window, Qt::Key_Escape);
    QTRY_VERIFY(!menuBar());
}

// Splitting while a dialog is open keeps keyboard input in that dialog.
void WindowManagerTest::splitPreservesDialogFocus()
{
    Windows fixture;
    auto *window = fixture.open();
    QVERIFY(window);
    window->requestActivate();
    QVERIFY(QTest::qWaitForWindowActive(window));
    auto *model = fixture.manager.sessions(window);
    auto *target = model->currentSession();
    QTest::keyClick(window, Qt::Key_S, Qt::ControlModifier | Qt::AltModifier);
    auto *dialog = window->findChild<QObject *>(QStringLiteral("renameDialog"));
    QVERIFY(dialog);
    QTRY_VERIFY(dialog->property("opened").toBool());
    QVERIFY(!window->property("terminalActionsEnabled").toBool());
    QPointer<QQuickItem> focused{window->activeFocusItem()};
    QVERIFY(focused);
    QCOMPARE(fixture.manager.launch({.splitEdge = Qt::RightEdge, .targetId = target->id()}), window);
    QTRY_COMPARE(model->currentSession()->state(), Session::State::Running);
    QVERIFY(dialog->property("opened").toBool());
    QCOMPARE(window->activeFocusItem(), focused.data());
    QTest::keyClick(window, Qt::Key_R);
    QCOMPARE(focused->property("text").toString(), QStringLiteral("r"));
    QVERIFY(QMetaObject::invokeMethod(dialog, "reject"));
}

int main(int argc, char **argv)
{
    QTemporaryDir directory{QDir{QDir::tempPath()}.canonicalPath() + QStringLiteral("/window-manager-test-XXXXXX")};

    if (!directory.isValid()) {
        return 1;
    }

    qputenv("XDG_CONFIG_HOME", QFile::encodeName(directory.path()));
    qputenv("XDG_DATA_HOME", QFile::encodeName(directory.filePath(QStringLiteral("data"))));
    qputenv("XDG_STATE_HOME", QFile::encodeName(directory.filePath(QStringLiteral("state"))));
    qputenv("XDG_CACHE_HOME", QFile::encodeName(directory.filePath(QStringLiteral("cache"))));
    QQuickWindow::setDefaultAlphaBuffer(true);
    QApplication application{argc, argv};
    KirigamiAppDefaults::apply(&application);
    application.setQuitOnLastWindowClosed(false);
    KLocalizedString::setApplicationDomain("kwi");
    DesktopIntegration::initializeApplicationIcon();
    WindowManagerTest test;

    return QTest::qExec(&test, argc, argv);
}

#include "windowmanagertest.moc"
