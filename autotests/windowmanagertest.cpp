// SPDX-FileCopyrightText: 2026 Eike Hein <hein@kde.org>
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

#include "WindowManager.h"
#include "WorkspaceHistorySearch.h"
#include "DesktopIntegration.h"
#include "QuickSelectFileReference.h"
#include "QuickSelectMatcher_p.h"
#include "QuickSelectUrlTemplate.h"
#include "PaneNode.h"
#include "SessionShare.h"
#include "SettingsTestSupport.h"
#include "TabModel.h"
#include "TerminalSession.h"
#include "TerminalTab.h"
#include "TerminalView.h"
#include "WorkflowStore.h"
#include "ui/QuickTerminalShortcutPortal.h"
#include "ui/TabIcons.h"
#include "settings/TerminalPaletteModel.h"
#include "settings/PresetEditor.h"
#include "settings/TerminalPresets.h"
#include "settings/TerminalSettings.h"

#include <KColorUtils>
#include <KLocalizedString>
#include <KNotification>
#include <KirigamiAppDefaults>
#include <QAbstractItemModelTester>
#include <QAccessible>
#include <QAction>
#include <QColor>
#include <QCryptographicHash>
#include <QStandardItemModel>
#include <QKeySequence>
#include <QApplication>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusObjectPath>
#include <QScopeGuard>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QGuiApplication>
#include <QIcon>
#include <QJSValue>
#include <QLatin1StringView>
#include <QObject>
#include <QPersistentModelIndex>
#include <QPointer>
#include <QQmlEngine>
#include <QQuickItem>
#include <QQuickWindow>
#include <QScopeGuard>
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
#include <QTimer>

using namespace Kwi;

namespace
{
QString portalRequestPath(const QString &token)
{
    auto sender = QDBusConnection::sessionBus().baseService();
    if (sender.startsWith(QLatin1Char(':'))) sender.remove(0, 1);
    sender.replace(QLatin1Char(':'), QLatin1Char('_'));
    sender.replace(QLatin1Char('.'), QLatin1Char('_'));
    return QStringLiteral("/org/freedesktop/portal/desktop/request/%1/%2").arg(sender, token);
}

class FakeGlobalShortcutPortal final : public QObject
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.freedesktop.portal.GlobalShortcuts")
    Q_PROPERTY(uint version READ version)

public:
    uint version() const { return m_version; }
    void setVersion(uint value) { m_version = value; }
    int configureCalls() const { return m_configureCalls; }
    int bindCalls() const { return m_bindCalls; }
    bool receivedBinding() const { return m_receivedBinding; }

    void activateShortcut()
    {
        auto signal = QDBusMessage::createSignal(QStringLiteral("/org/freedesktop/portal/desktop"),
                                                 QStringLiteral("org.freedesktop.portal.GlobalShortcuts"),
                                                 QStringLiteral("Activated"));
        signal.setArguments({QVariant::fromValue(QDBusObjectPath(m_sessionHandle)), m_shortcutId,
                             QVariant::fromValue(quint64{1}), QVariantMap{}});
        QDBusConnection::sessionBus().send(signal);
    }

public Q_SLOTS:
    QDBusObjectPath CreateSession(const QVariantMap &options)
    {
        const auto request = portalRequestPath(options.value(QStringLiteral("handle_token")).toString());
        m_sessionHandle = request;
        m_sessionHandle.replace(QStringLiteral("/request/"), QStringLiteral("/session/"));
        QTimer::singleShot(0, this, [this, request] {
            auto signal = QDBusMessage::createSignal(request, QStringLiteral("org.freedesktop.portal.Request"), QStringLiteral("Response"));
            signal.setArguments({QVariant::fromValue(uint{0}), QVariantMap{{QStringLiteral("session_handle"), m_sessionHandle}}});
            QDBusConnection::sessionBus().send(signal);
        });
        return QDBusObjectPath(request);
    }

    QDBusObjectPath BindShortcuts(const QDBusObjectPath &, const PortalShortcuts &shortcuts,
                                  const QString &, const QVariantMap &options)
    {
        ++m_bindCalls;
        const auto request = portalRequestPath(options.value(QStringLiteral("handle_token")).toString());
        if (!shortcuts.isEmpty()) m_shortcutId = shortcuts.constFirst().id;
        m_receivedBinding = !m_shortcutId.isEmpty();
        const PortalShortcuts active{{m_shortcutId,
                                      {{QStringLiteral("description"), QStringLiteral("Summon Quick Terminal")},
                                       {QStringLiteral("trigger_description"), QStringLiteral("F12")}}}};
        QTimer::singleShot(0, this, [this, request, active] {
            auto signal = QDBusMessage::createSignal(request, QStringLiteral("org.freedesktop.portal.Request"), QStringLiteral("Response"));
            signal.setArguments({QVariant::fromValue(uint{0}),
                                 QVariantMap{{QStringLiteral("shortcuts"), QVariant::fromValue(active)}}});
            QDBusConnection::sessionBus().send(signal);
        });
        return QDBusObjectPath(request);
    }

    void ConfigureShortcuts(const QDBusObjectPath &, const QString &, const QVariantMap &)
    {
        ++m_configureCalls;
    }

private:
    uint m_version{2};
    QString m_sessionHandle;
    QString m_shortcutId;
    int m_configureCalls{};
    int m_bindCalls{};
    bool m_receivedBinding{};
};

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

QQuickItem *findVisibleVisualItem(QQuickItem *item, const QString &name)
{
    if (!item) return nullptr;
    if (item->objectName() == name && item->isVisible()) return item;
    for (auto *child : item->childItems()) {
        if (auto *match = findVisibleVisualItem(child, name)) return match;
    }
    return nullptr;
}

class AccessibleActivation
{
public:
    AccessibleActivation()
        : m_wasActive(QAccessible::isActive())
    {
        QAccessible::setActive(true);
    }

    ~AccessibleActivation()
    {
        QAccessible::setActive(m_wasActive);
    }

private:
    bool m_wasActive;
};

QAccessibleInterface *findAccessibleDescendant(QAccessibleInterface *parent, const QString &name, QAccessible::Role role)
{
    if (!parent) {
        return nullptr;
    }

    if (parent->text(QAccessible::Name) == name && parent->role() == role) {
        return parent;
    }

    for (int index = 0; index < parent->childCount(); ++index) {
        if (auto *match = findAccessibleDescendant(parent->child(index), name, role)) {
            return match;
        }
    }

    return nullptr;
}

class Windows
{
public:
    Windows()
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

        // These manager tests operate on named actions directly. Initialize them through
        // the first terminal click without opening a dialog; startup deferral is covered by applicationtest.
        window->requestActivate();
        if (!QTest::qWaitForWindowActive(window)) {
            return nullptr;
        }
        auto *terminal = qobject_cast<TerminalView *>(window->activeFocusItem());
        if (!terminal) {
            return nullptr;
        }
        QTest::mouseClick(window,
                          Qt::LeftButton,
                          Qt::NoModifier,
                          terminal->mapToScene(terminal->boundingRect().center()).toPoint());
        auto *windowActionsLoader = window->findChild<QObject *>(QStringLiteral("windowActionsLoader"));
        if (!QTest::qWaitFor([windowActionsLoader] {
                return windowActionsLoader && windowActionsLoader->property("item").value<QObject *>();
            },
            5000)) {
            return nullptr;
        }

        return window;
    }

    TerminalSettings settings;
    TerminalPresets presets{&settings};
    TerminalPaletteModel palettes{&settings};
    WindowManager manager{&settings, &presets, &palettes};
};
}

class WindowManagerTest : public QObject
{
    Q_OBJECT

public:
    using QObject::QObject;

private Q_SLOTS:
    void movesPaneWithinTab();
    void compactTabGeometry();
    void defaultFontSize();
    void searchPreferences();
    void protectUnsavedWork();
    void reviewPasteAndResizeTabs();
    void tabBarWheel_data();
    void tabBarWheel();
    void tabContextMenu();
    void tabColorDialogLoadsOnDemand();
    void bellIndicators();
    void crossWindowPanePicker();
    void bellBurst_data();
    void bellBurst();
    void terminalTabIcons();
    void missingTabIconTheme();
    void workflowDialogs();
    void quickSelectBatchJoiners();
    void quickSelectHintLabels();
    void quickSelectUppercaseHints();
    void quickSelectTargetKindFilters();
    void quickSelectFileReferenceParsing();
    void quickSelectActionsAndTemplateValidation();
    void quickSelectHintOffsets();
    void workspaceSetRoundTrip();
    void workspaceSetStaleMultiplexerReview();
    void workspaceSetPortableTemplate();
    void workspacePlanMultiplexerReattach();
    void workspaceLivePanePreview();
    void workspaceSetLiveSwitch();
    void workspaceSetCrashRecovery();
    void quickTerminalShortcutPortal();
    void outputWatchCoprocessLifecycle();
    void privatePaneAutomation();
    void quickSelectNamedBuffers();
    void quickSelectMultiActionSummary();
    void attentionHistoryPrivacyAndNavigation();
    void commandDraftSnippetSearch();
    void fullWorkspaceHistorySearch();
    void shortcutRouteDiagnostics();
    void terminalShortcutPriority();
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
    void deferredPaneChromeAndStatusMessages();
    void missingSplitTargets();
    void windowPopups();
    void traditionalMenuAutoHides();
    void applicationMenuStaysVisible_data();
    void applicationMenuStaysVisible();
    void splitPreservesDialogFocus();
};

void WindowManagerTest::searchPreferences()
{
    Windows fixture;
    auto *window = fixture.open();
    QVERIFY(window);
    const bool original = fixture.settings.cursorBlinking();
    auto *action = window->findChild<QObject *>(QStringLiteral("actionPickerAction"));
    auto *configuration = window->findChild<QObject *>(QStringLiteral("settingsView"));
    QVERIFY(action && configuration);
    QVERIFY(!configuration->property("active").toBool());
    QVERIFY(!configuration->property("item").value<QObject *>());
    QVERIFY(!configuration->property("configViewItem").value<QObject *>());
    QTRY_VERIFY(action->property("enabled").toBool());
    QVERIFY(QMetaObject::invokeMethod(action, "trigger"));
    auto *picker = window->findChild<QObject *>(QStringLiteral("actionPicker"));
    QVERIFY(picker);
    QTRY_VERIFY(picker->property("opened").toBool());
    for (const auto key : {Qt::Key_B, Qt::Key_L, Qt::Key_I, Qt::Key_N, Qt::Key_K}) {
        QTest::keyClick(window, key);
    }
    QTRY_VERIFY(picker->property("count").toInt() > 0);
    QTRY_VERIFY(picker->property("currentItem").value<QObject *>());
    QTest::keyClick(window, Qt::Key_Return);
    QTRY_VERIFY(configuration->property("configViewItem").value<QObject *>());
    auto *dialog = qobject_cast<QQuickWindow *>(configuration->property("configViewItem").value<QObject *>());
    QVERIFY(dialog);
    QTRY_VERIFY(findVisualItem(dialog->contentItem(), QStringLiteral("cursorBlinkingSetting")));
    auto *target = findVisualItem(dialog->contentItem(), QStringLiteral("cursorBlinkingSetting"));
    QTRY_VERIFY(target->hasActiveFocus());
    QCOMPARE(fixture.settings.cursorBlinking(), original);
    dialog->close();
}

void WindowManagerTest::defaultFontSize()
{
    Windows fixture;
    auto *window = fixture.open();
    QVERIFY(window);
    QSignalSpy qmlWarnings{qmlEngine(window), &QQmlEngine::warnings};
    QVERIFY(qmlWarnings.isValid());
    auto *sessions = fixture.manager.sessions(window);
    const auto activeView = [&] {
        return view(fixture.manager, sessions->currentTab()->paneForSession(sessions->currentSession()));
    };
    auto *first = activeView();
    QVERIFY(first);
    QVERIFY(fixture.settings.useSystemFont());
    auto *open = window->findChild<QObject *>(QStringLiteral("defaultFontSizeAction"));
    auto *configuration = window->findChild<QObject *>(QStringLiteral("settingsView"));
    QVERIFY(open && configuration);
    QTRY_VERIFY(open->property("enabled").toBool());
    QVERIFY(QMetaObject::invokeMethod(open, "trigger"));
    QTRY_VERIFY(configuration->property("configViewItem").value<QObject *>());
    QCOMPARE(qmlWarnings.size(), 0);
    auto *dialog = qobject_cast<QQuickWindow *>(configuration->property("configViewItem").value<QObject *>());
    QVERIFY(dialog);
    QTRY_VERIFY(findVisualItem(dialog->contentItem(), QStringLiteral("fontSizeSetting")));
    auto *size = findVisualItem(dialog->contentItem(), QStringLiteral("fontSizeSetting"));
    QTRY_VERIFY(size->isEnabled());
    QVERIFY(fixture.settings.saveFontSize(15.0));
    QTRY_COMPARE(size->property("value").toInt(), 150);
    size->forceActiveFocus();
    QTest::keyClick(dialog, Qt::Key_Up);
    QTRY_COMPARE(first->fontPointSize(), 15.5);
    QVERIFY(fixture.settings.useSystemFont());
    auto *reset = findVisualItem(dialog->contentItem(), QStringLiteral("resetFontSizeButton"));
    QVERIFY(reset && reset->isEnabled());
    QVERIFY(QMetaObject::invokeMethod(reset, "click"));
    QTRY_VERIFY(fixture.settings.followsSystemFontSize());
    QVERIFY(fixture.settings.saveFontSize(15.5));
    QVERIFY(dialog->close());
    QTRY_VERIFY(window->property("terminalActionsEnabled").toBool());
    QCOMPARE(qmlWarnings.size(), 0);

    first->zoomIn();
    QCOMPARE(first->effectiveFontPointSize(), 16.5);
    sessions->newTab();
    QTRY_VERIFY(activeView() && activeView() != first);
    auto *second = activeView();
    QCOMPARE(second->effectiveFontPointSize(), 15.5);
    second->zoomOut();
    sessions->setCurrentIndex(0);
    QTRY_COMPARE(activeView(), first);
    auto *save = window->findChild<QObject *>(QStringLiteral("saveFontSizeAction"));
    QVERIFY(save && save->property("enabled").toBool());
    QVERIFY(QMetaObject::invokeMethod(save, "trigger"));
    QTRY_COMPARE(fixture.settings.fontPointSize(), 16.5);
    QCOMPARE(first->effectiveFontPointSize(), 16.5);
    QCOMPARE(second->effectiveFontPointSize(), 14.5);
    second->resetZoom();
    QCOMPARE(second->effectiveFontPointSize(), 16.5);
    QVERIFY(sessions->splitPane(Qt::RightEdge));
    QTRY_VERIFY(activeView() && activeView() != first);
    QCOMPARE(activeView()->effectiveFontPointSize(), 16.5);

    QTRY_VERIFY(!configuration->property("configViewItem").value<QObject *>());
    QVERIFY(QMetaObject::invokeMethod(window, "openSettings", Q_ARG(QString, QStringLiteral("behavior"))));
    QTRY_VERIFY(configuration->property("configViewItem").value<QObject *>());
    auto *behavior = qobject_cast<QQuickWindow *>(configuration->property("configViewItem").value<QObject *>());
    QVERIFY(behavior);
    QTRY_VERIFY(findVisualItem(behavior->contentItem(), QStringLiteral("useCurrentGridButton")));
    QCOMPARE(qmlWarnings.size(), 0);
    auto *behaviorSettings = findVisualItem(behavior->contentItem(), QStringLiteral("behaviorSettings"));
    auto *shortcutUnavailable = findVisualItem(behavior->contentItem(), QStringLiteral("quickTerminalShortcutUnavailableMessage"));
    QVERIFY(behaviorSettings && shortcutUnavailable);
    QVERIFY(!shortcutUnavailable->isVisible());
    QVERIFY(behaviorSettings->setProperty("shortcutSettingsUnavailable", true));
    QTRY_VERIFY(shortcutUnavailable->isVisible());
    QCOMPARE(qmlWarnings.size(), 0);
    QVERIFY(behaviorSettings->setProperty("shortcutSettingsUnavailable", false));
    QTRY_VERIFY(!shortcutUnavailable->isVisible());
    QCOMPARE(qmlWarnings.size(), 0);
    auto *copy = findVisualItem(behavior->contentItem(), QStringLiteral("useCurrentGridButton"));
    QTRY_VERIFY(copy->isVisible() && copy->isEnabled());
    const auto grid = sessions->currentSession()->gridSize();
    QVERIFY(QMetaObject::invokeMethod(copy, "click"));
    QVERIFY(fixture.settings.useCustomWindowSize());
    QCOMPARE(fixture.settings.windowColumns(), grid.width());
    QCOMPARE(fixture.settings.windowRows(), grid.height());
    QVERIFY(behavior->close());

    fixture.settings.setAutoHideTabBar(true);
    fixture.settings.setShowKeyToolBar(true);
    QVERIFY(fixture.settings.saveWindowGrid(48, 16));
    auto *next = fixture.manager.launch({.launch = {}, .presetName = QStringLiteral("Transfer test")});
    QVERIFY(next && next != window);
    QVERIFY(QTest::qWaitForWindowExposed(next));
    auto *other = fixture.manager.sessions(next);
    auto *fresh = view(fixture.manager, other->currentTab()->paneForSession(other->currentSession()));
    QVERIFY(fresh);
    QCOMPARE(fresh->effectiveFontPointSize(), 16.5);
    QSizeF requested;
    QVERIFY(QMetaObject::invokeMethod(next, "initialWindowSize", Q_RETURN_ARG(QSizeF, requested)));
    const QSize actual = next->size();
    if (actual.width() > next->minimumWidth() && actual.height() > next->minimumHeight()
        && actual.width() >= requested.width() && actual.height() >= requested.height()) {
        QTRY_COMPARE(other->currentSession()->gridSize(), QSize(48, 16));
    }
    TerminalSettings reloaded;
    QCOMPARE(reloaded.fontPointSize(), 16.5);
}

void WindowManagerTest::protectUnsavedWork()
{
    Windows fixture;
    auto *window = fixture.open();
    QVERIFY(window);
    auto *sessions = fixture.manager.sessions(window);
    auto *action = window->findChild<QObject *>(QStringLiteral("draftAction"));
    QVERIFY(action && QMetaObject::invokeMethod(action, "trigger"));
    auto *draft = window->findChild<QObject *>(QStringLiteral("commandDraft"));
    QVERIFY(draft);
    QTRY_VERIFY(draft->property("opened").toBool());
    auto *editor = draft->findChild<QQuickItem *>(QStringLiteral("draftEditor"));
    QVERIFY(editor);
    const auto text = QStringLiteral("unsubmitted example");
    editor->setProperty("text", text);
    QTRY_VERIFY(sessions->property("unsavedWork").toBool());
    editor->forceActiveFocus();
    QTest::keyClick(window, Qt::Key_Escape);
    auto *review = draft->findChild<QObject *>(QStringLiteral("discardDraftReview"));
    QVERIFY(review);
    QTRY_VERIFY(review->property("opened").toBool());
    QVERIFY(QMetaObject::invokeMethod(review, "reject"));
    QTRY_VERIFY(!review->property("visible").toBool());
    QCOMPARE(editor->property("text").toString(), text);
    auto *other = fixture.manager.launch({.launch = {}, .presetName = QStringLiteral("Transfer test")});
    QVERIFY(other && other != window);
    const auto destinations = fixture.manager.tabDestinations(sessions);
    QCOMPARE(destinations.size(), 1);
    const QString destination = destinations.first().toMap().value(QStringLiteral("id")).toString();
    QVERIFY(!fixture.manager.moveTabToWindow(sessions, sessions->currentTab(), destination));
    QTRY_VERIFY(review->property("opened").toBool());
    QVERIFY(QMetaObject::invokeMethod(review, "reject"));
    QTRY_VERIFY(!review->property("visible").toBool());
    sessions->closePane(sessions->currentSession());
    QTRY_VERIFY(review->property("opened").toBool());
    QVERIFY(QMetaObject::invokeMethod(review, "reject"));
    QTRY_VERIFY(!review->property("visible").toBool());
    QCOMPARE(sessions->count(), 1);
    QCOMPARE(editor->property("text").toString(), text);
    fixture.manager.sessions(other)->closeApplication();
    QTRY_VERIFY(review->property("opened").toBool());
    QCOMPARE(fixture.manager.count(), 2);
    QCOMPARE(fixture.manager.sessions(other)->count(), 1);
    QVERIFY(QMetaObject::invokeMethod(review, "accept"));
    QTRY_VERIFY(!sessions->property("unsavedWork").toBool());
    QTRY_VERIFY(window->property("terminalActionsEnabled").toBool());
    QTRY_VERIFY(editor->property("text").toString().isEmpty());

    auto *files = window->findChild<QObject *>(QStringLiteral("localFilesAction"));
    QVERIFY(files && QMetaObject::invokeMethod(files, "trigger"));
    auto *dialog = window->findChild<QObject *>(QStringLiteral("localFilesDialog"));
    QVERIFY(dialog);
    QTRY_VERIFY(dialog->property("opened").toBool());
    QTemporaryDir folder;
    QVERIFY(folder.isValid());
    QFile file(folder.filePath(QStringLiteral("sample.txt")));
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.write("original");
    file.close();
    const QVariantMap record{{QStringLiteral("path"), file.fileName()}, {QStringLiteral("previewable"), true}};
    QVERIFY(QMetaObject::invokeMethod(dialog, "choose", Q_ARG(QVariant, QVariant(record))));
    QVERIFY(QMetaObject::invokeMethod(dialog, "openSelected"));
    dialog->setProperty("editing", true);
    auto *fileEditor = dialog->findChild<QObject *>(QStringLiteral("localFileEditor"));
    QVERIFY(fileEditor);
    fileEditor->setProperty("text", text);
    QTRY_VERIFY(sessions->property("unsavedWork").toBool());
    window->close();
    auto *discard = dialog->findChild<QObject *>(QStringLiteral("localDiscardReview"));
    QVERIFY(discard);
    QTRY_VERIFY(discard->property("opened").toBool());
    QVERIFY(QMetaObject::invokeMethod(discard, "reject"));
    QTRY_VERIFY(!discard->property("visible").toBool());
    QCOMPARE(fileEditor->property("text").toString(), text);
    QCOMPARE(sessions->count(), 1);
    window->close();
    QTRY_VERIFY(discard->property("opened").toBool());
    QVERIFY(QMetaObject::invokeMethod(discard, "accept"));
    QTRY_VERIFY(!sessions->property("unsavedWork").toBool());
    QCOMPARE(fileEditor->property("text").toString(), QStringLiteral("original"));
}

void WindowManagerTest::reviewPasteAndResizeTabs()
{
    Windows fixture;
    auto *window = fixture.open();
    QVERIFY(window);
    auto *sessions = fixture.manager.sessions(window);
    fixture.settings.setTabBarPosition(TerminalSettings::Left);
    fixture.settings.setAutoHideTabBar(false);
    auto *handle = findVisualItem(window->contentItem(), QStringLiteral("tabRailResize"));
    QVERIFY(handle);
    QTRY_VERIFY(handle->isVisible());
    auto *newTabButton = findVisualItem(window->contentItem(), QStringLiteral("newTabButton"));
    QVERIFY(newTabButton);
    {
        AccessibleActivation accessibility;
        auto *accessibleHandle = QAccessible::queryAccessibleInterface(handle);
        QVERIFY(accessibleHandle);
        QCOMPARE(accessibleHandle->role(), QAccessible::Splitter);
        QVERIFY(accessibleHandle->text(QAccessible::Name).contains(QStringLiteral("Tab sidebar width")));
        QVERIFY(accessibleHandle->text(QAccessible::Description).contains(QStringLiteral("Left and Right to resize")));

        auto *accessibleNewTab = QAccessible::queryAccessibleInterface(newTabButton);
        QVERIFY(accessibleNewTab);
        QCOMPARE(accessibleNewTab->role(), QAccessible::Button);
        QVERIFY(accessibleNewTab->text(QAccessible::Name).contains(QStringLiteral("New Tab")));
    }
    handle->forceActiveFocus();
    QTest::keyClick(window, Qt::Key_Right);
    QTRY_COMPARE(fixture.settings.tabRailWidth(), 9);
    TerminalSettings reloaded;
    QCOMPARE(reloaded.tabRailWidth(), 9);
    QTest::keyClick(window, Qt::Key_Home);
    QTRY_COMPARE(fixture.settings.tabRailWidth(), 8);
    auto *terminal = view(fixture.manager, sessions->currentTab()->paneForSession(sessions->currentSession()));
    QVERIFY(terminal);
    const auto prefix = QString(8191, QLatin1Char('x'));
    const auto ending = QStringLiteral("👋\ntail-\u202e\r\n");
    terminal->requestPaste(prefix + ending);
    auto *paste = window->findChild<QObject *>(QStringLiteral("pasteConfirmation"));
    QVERIFY(paste);
    QTRY_VERIFY(paste->property("opened").toBool());
    auto *preview = paste->findChild<QObject *>(QStringLiteral("pastePreview"));
    QVERIFY(preview);
    QCOMPARE(paste->property("pages").toInt(), 2);
    QCOMPARE(preview->property("text").toString(), prefix);
    paste->setProperty("page", 1);
    paste->setProperty("stripEnding", true);
    QCOMPARE(preview->property("text").toString(), QStringLiteral("👋\ntail-\\u202e"));
    QCOMPARE(paste->property("approved").toString(), prefix + ending.chopped(2));
    terminal->requestPaste(QStringLiteral("changed\n"));
    QCOMPARE(paste->property("pasteContent").toString(), prefix + ending);
    sessions->newTab();
    QTRY_VERIFY(!paste->property("visible").toBool());
    QVERIFY(paste->property("pasteContent").toString().isEmpty());
}

void WindowManagerTest::tabContextMenu()
{
    Windows fixture;
    fixture.settings.setTabBarPosition(TerminalSettings::Top);
    auto *window = fixture.open();
    QVERIFY(window);
    auto *model = fixture.manager.sessions(window);
    auto *background = model->currentTab();
    fixture.settings.setAutoHideTabBar(true);
    QTRY_VERIFY(!window->property("tabBarVisible").toBool());
    const auto checkAction = [window, background](const QString &actionName, const QString &menuName) {
        auto *action = window->findChild<QObject *>(actionName);
        QVERIFY(action);
        QTRY_VERIFY(action->property("enabled").toBool());
        QVERIFY(QMetaObject::invokeMethod(action, "trigger"));
        auto *popup = window->findChild<QObject *>(menuName);
        QVERIFY(popup);
        QTRY_VERIFY(popup->property("opened").toBool());
        if (menuName == QStringLiteral("tabContextMenu")) {
            QCOMPARE(popup->property("targetTab").value<TerminalTab *>(), background);
        }
        QVERIFY(QMetaObject::invokeMethod(popup, "close"));
        QTRY_VERIFY(!popup->property("visible").toBool());
    };
    checkAction(QStringLiteral("tabOptionsAction"), QStringLiteral("tabContextMenu"));
    checkAction(QStringLiteral("tabBarOptionsAction"), QStringLiteral("tabStripContextMenu"));
    background->setCustomTitle(QStringLiteral("R&D"));
    QVERIFY(model->launchTab({}, QStringLiteral("Transfer test")));
    auto *active = model->currentTab();
    const auto first = [window] { return findVisualItem(window->contentItem(), QStringLiteral("terminalTab0")); };
    const auto menu = [window] { return window->findChild<QObject *>(QStringLiteral("tabContextMenu")); };
    QVERIFY(model->setTabGroup(background, QStringLiteral("Test")));
    QVERIFY(model->setTabGroup(active, QStringLiteral("Test")));
    QVERIFY(model->toggleTabGroup(QStringLiteral("Test")));
    QTRY_VERIFY(first() && first()->width() == 0);
    background->currentSession()->markBellPending();
    QTRY_VERIFY(first()->width() > 0);
    QVERIFY(model->toggleTabGroup(QStringLiteral("Test")));
    QVERIFY(model->setTabGroup(background, {}));
    QVERIFY(model->setTabGroup(active, {}));
    const auto opened = [&menu] { return menu() && menu()->property("opened").toBool(); };
    QTRY_VERIFY(first() && first()->width() > 0);
    window->requestActivate();
    QVERIFY(QTest::qWaitForWindowActive(window));
    QTest::mouseClick(window, Qt::RightButton, Qt::NoModifier, first()->mapToScene(first()->boundingRect().center()).toPoint());
    QTRY_VERIFY(opened());
    QCOMPARE(menu()->property("targetTab").value<TerminalTab *>(), background);
    QCOMPARE(model->currentTab(), active);
    auto *restore = window->findChild<QQuickItem *>(QStringLiteral("tabContextRestoreTitle"));
    QVERIFY(restore);
    background->setLaunchTitle({});
    QVERIFY(!restore->isVisible() && !restore->isEnabled());
    background->setLaunchTitle(QStringLiteral("Launch name"));
    QTRY_VERIFY(restore->isVisible() && restore->isEnabled() && restore->height() > 0);
    background->setLaunchTitle({});
    QTRY_VERIFY(!restore->isEnabled() && restore->height() == 0);
    auto *next = window->findChild<QObject *>(QStringLiteral("tabContextMoveRight"));
    auto *close = window->findChild<QObject *>(QStringLiteral("tabContextClose"));
    QVERIFY(next && close);
    QVERIFY(next->property("enabled").toBool());
    QVERIFY(model->setTabPinned(background, true));
    QTRY_VERIFY(!next->property("enabled").toBool() && !close->property("enabled").toBool());
    QVERIFY(QMetaObject::invokeMethod(menu(), "close"));
    QTRY_VERIFY(!menu()->property("visible").toBool());

    auto *strip = findVisualItem(window->contentItem(), QStringLiteral("terminalTabList"));
    QVERIFY(strip);
    const auto empty = strip->mapToScene(QPointF(strip->width() * 0.85, strip->height() / 2)).toPoint();
    QTest::mouseClick(window, Qt::RightButton, Qt::NoModifier, empty);
    auto *stripMenu = window->findChild<QObject *>(QStringLiteral("tabStripContextMenu"));
    QVERIFY(stripMenu);
    QTRY_VERIFY(stripMenu->property("opened").toBool());
    QVERIFY(!opened());
    QVERIFY(QMetaObject::invokeMethod(stripMenu, "close"));
    QTRY_VERIFY(!stripMenu->property("visible").toBool());

    // Both pickers must preserve the selected session when opening another tab's menu.
    const auto optionsFor = [background](auto &&self, QQuickItem *item) -> QQuickItem * {
        if (item->isVisible() && item->objectName() == QStringLiteral("tabOptionsButton")
            && item->property("tab").value<TerminalTab *>() == background) {
            return item;
        }
        for (auto *child : item->childItems()) {
            if (auto *match = self(self, child)) return match;
        }
        return nullptr;
    };
    const auto button = [&] { return optionsFor(optionsFor, window->contentItem()); };
    for (const auto &name : {QStringLiteral("organizeTabsAction"), QStringLiteral("searchTabsAction")}) {
        auto *action = window->findChild<QObject *>(name);
        QVERIFY(action);
        QTRY_VERIFY(action->property("enabled").toBool());
        QVERIFY(QMetaObject::invokeMethod(action, "trigger"));
        const auto dialogName = name == QStringLiteral("organizeTabsAction") ? QStringLiteral("tabOrganizer") : QStringLiteral("chooserDialog");
        auto *dialog = window->findChild<QObject *>(dialogName);
        QVERIFY(dialog);
        QTRY_VERIFY(dialog->property("opened").toBool());
        QTRY_VERIFY(button() && button()->width() > 0);
        QTest::mouseClick(window, name == QStringLiteral("organizeTabsAction") ? Qt::LeftButton : Qt::RightButton,
                          Qt::NoModifier, button()->mapToScene(button()->boundingRect().center()).toPoint());
        QTRY_VERIFY(opened());
        QCOMPARE(menu()->property("targetTab").value<TerminalTab *>(), background);
        QCOMPARE(model->currentTab(), active);
        QVERIFY(QMetaObject::invokeMethod(menu(), "close"));
        QTRY_VERIFY(!menu()->property("visible").toBool());
    }

    auto *other = fixture.open();
    QVERIFY(other);
    auto *destination = fixture.manager.sessions(other);
    const auto choices = fixture.manager.tabDestinations(model);
    QCOMPARE(choices.size(), 1);
    const auto id = choices.first().toMap().value(QStringLiteral("id")).toString();
    QVERIFY(!fixture.manager.moveTabToWindow(model, background, QStringLiteral("expired")));
    window->requestActivate();
    QVERIFY(QTest::qWaitForWindowActive(window));
    first()->forceActiveFocus();
    QTest::keyClick(window, Qt::Key_F10, Qt::ShiftModifier);
    QTRY_VERIFY(opened());
    QCOMPARE(menu()->property("targetTab").value<TerminalTab *>(), background);
    auto *pane = background->currentSession();
    QVERIFY(fixture.manager.moveTabToWindow(model, background, id));
    QTRY_VERIFY(!menu()->property("visible").toBool());
    QCOMPARE(model->currentTab(), active);
    QCOMPARE(destination->currentTab(), background);
    QCOMPARE(destination->currentSession(), pane);
    QCOMPARE(destination->pinnedCount(), 1);
    QVERIFY(!fixture.manager.moveTabToWindow(model, background, id));
}

void WindowManagerTest::tabColorDialogLoadsOnDemand()
{
    Windows fixture;
    auto *window = fixture.open();
    QVERIFY(window);

    auto *tab = fixture.manager.sessions(window)->currentTab();
    auto *loader = window->findChild<QObject *>(QStringLiteral("tabColorLoader"));
    QVERIFY(loader);
    QVERIFY(!loader->property("item").value<QObject *>());

    window->requestActivate();
    QVERIFY(QTest::qWaitForWindowActive(window));
    auto *tabOptions = window->findChild<QObject *>(QStringLiteral("tabOptionsAction"));
    QVERIFY(tabOptions);
    QVERIFY(QMetaObject::invokeMethod(tabOptions, "trigger"));
    auto *menu = window->findChild<QObject *>(QStringLiteral("tabContextMenu"));
    QVERIFY(menu);
    QTRY_VERIFY(menu->property("opened").toBool());
    QCOMPARE(menu->property("targetTab").value<TerminalTab *>(), tab);

    auto *appearanceMenu = window->findChild<QObject *>(QStringLiteral("tabAppearanceMenu"));
    QVERIFY(appearanceMenu);
    QVERIFY(QMetaObject::invokeMethod(appearanceMenu, "open"));
    QTRY_VERIFY(appearanceMenu->property("opened").toBool());
    auto *colorAction = window->findChild<QObject *>(QStringLiteral("tabContextColor"));
    QVERIFY(colorAction);
    QVERIFY(colorAction->property("enabled").toBool());
    auto *colorItem = qobject_cast<QQuickItem *>(colorAction);
    QVERIFY(colorItem);
    QTRY_VERIFY(colorItem->isVisible() && colorItem->height() > 0);
    QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier,
                      colorItem->mapToScene(colorItem->boundingRect().center()).toPoint());

    QTRY_VERIFY(loader->property("item").value<QObject *>());
    auto *dialog = loader->property("item").value<QObject *>();
    QTRY_VERIFY(dialog->property("visible").toBool());
    QCOMPARE(dialog->property("targetTab").value<TerminalTab *>(), tab);
    const QColor selected(QStringLiteral("#2468ac"));
    QVERIFY(dialog->setProperty("selectedColor", selected));
    QVERIFY(QMetaObject::invokeMethod(dialog, "accepted"));
    QTRY_COMPARE(QColor(tab->tabColor()), selected);
    QVERIFY(!dialog->property("targetTab").value<TerminalTab *>());
    QVERIFY(QMetaObject::invokeMethod(dialog, "close"));
}

void WindowManagerTest::compactTabGeometry()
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
    QTRY_VERIFY(tab(0)->width() < tab(1)->width());
    QVERIFY(tab(0)->width() + tab(1)->width() < window->width() / 2.0);
    QVERIFY(tab(0)->height() > 0);
    const auto shortWidth = tab(0)->width();
    const auto longWidth = tab(1)->width();

    auto *firstMarker = findVisualItem(tab(0), QStringLiteral("tabSelectionIndicator"));
    auto *secondMarker = findVisualItem(tab(1), QStringLiteral("tabSelectionIndicator"));
    auto *surface = findVisualItem(tab(0), QStringLiteral("terminalTabSurface"));
    auto *label = findVisualItem(tab(0), QStringLiteral("terminalTabLabel0"));
    QVERIFY(firstMarker && secondMarker && surface && label);
    model->setCurrentIndex(0);
    QTRY_VERIFY(firstMarker->isVisible() && !secondMarker->isVisible());
    QVERIFY(surface->isVisible());
    QVERIFY(firstMarker->width() > firstMarker->height());
    QVERIFY(firstMarker->y() < tab(0)->height() / 2);
    const auto fill = surface->property("color").value<QColor>();
    QVERIFY(KColorUtils::contrastRatio(firstMarker->property("color").value<QColor>(), fill) >= 3.0);
    QVERIFY(KColorUtils::contrastRatio(label->property("color").value<QColor>(), fill) >= 4.5);
    QCOMPARE(tab(0)->width(), shortWidth);
    QCOMPARE(tab(1)->width(), longWidth);
    model->setCurrentIndex(1);
    QTRY_VERIFY(!firstMarker->isVisible() && secondMarker->isVisible());
    QVERIFY(!surface->isVisible());

    for (int i = 0; i < 5; ++i) {
        QVERIFY(model->launchTab({}, QStringLiteral("Transfer test"), false, QStringLiteral("another long workspace name: codex")));
    }
    window->setWidth(500);
    QTRY_VERIFY(tab(1)->width() < longWidth);
    window->setWidth(1500);
    QTRY_VERIFY(qFuzzyCompare(tab(1)->width(), longWidth));

    fixture.settings.setTabBarPosition(TerminalSettings::Left);
    QTRY_VERIFY(tab(0)->width() > shortWidth && qFuzzyCompare(tab(0)->width(), tab(1)->width()));
    QVERIFY(tab(0)->height() > 0);
    model->setCurrentIndex(0);
    QTRY_VERIFY(firstMarker->isVisible() && !secondMarker->isVisible());
    QVERIFY(firstMarker->height() > firstMarker->width());
    const auto sidebarWidth = tab(0)->width();
    fixture.settings.setTabBarPosition(TerminalSettings::Bottom);
    QTRY_VERIFY(tab(0)->width() < sidebarWidth && tab(0)->width() < tab(1)->width());
    QVERIFY(tab(0)->height() > 0);
    QCOMPARE(tab(0)->height(), tab(1)->height());
    QTRY_VERIFY(firstMarker->isVisible() && firstMarker->width() > firstMarker->height());
    QVERIFY(firstMarker->y() > tab(0)->height() / 2);
}

void WindowManagerTest::tabBarWheel_data()
{
    QTest::addColumn<TerminalSettings::TabBarPosition>("position");
    QTest::newRow("sidebar") << TerminalSettings::Left;
    QTest::newRow("top") << TerminalSettings::Top;
    QTest::newRow("bottom") << TerminalSettings::Bottom;
}

void WindowManagerTest::tabBarWheel()
{
    QFETCH(TerminalSettings::TabBarPosition, position);
    Windows fixture;
    fixture.settings.setTabBarPosition(position);
    auto *window = fixture.open();
    QVERIFY(window);
    auto *model = fixture.manager.sessions(window);
    auto *tabs = findVisualItem(window->contentItem(), QStringLiteral("terminalTabs"));
    QVERIFY(tabs);
    auto *list = findVisualItem(tabs, QStringLiteral("terminalTabList"));
    QVERIFY(list);
    const auto center = [list] { return list->mapToScene(list->boundingRect().center()); };
    const auto offset = [tabs] { return tabs->property("contentOffset").toReal(); };
    const bool vertical = position == TerminalSettings::Left;

    QVERIFY(model->launchTab({}, QStringLiteral("Transfer test")));
    QTRY_VERIFY(list->isVisible() && list->width() > 0 && list->height() > 0);
    QVERIFY(!tabs->property("overflowing").toBool());
    QTest::wheelEvent(window, center(), QPoint(0, 120));
    QCOMPARE(model->currentIndex(), 1);

    window->resize(520, 320);
    while (model->count() < 16) {
        QVERIFY(model->launchTab({}, QStringLiteral("Transfer test")));
    }
    model->setCurrentIndex(0);
    // Finish the deferred reveal triggered by the changes in size and tab count.
    QCoreApplication::processEvents();
    QTRY_VERIFY(tabs->property("overflowing").toBool());
    QTRY_VERIFY(list->property(vertical ? "atYBeginning" : "atXBeginning").toBool());
    const auto start = offset();
    QSignalSpy changes(model, &TabModel::currentIndexChanged);
    const auto point = center();
    QTest::wheelEvent(window, point, QPoint(0, -120));
    QVERIFY(offset() > start);
    const auto afterNotch = offset();
    const QPoint pixels = vertical ? QPoint(0, -7) : QPoint(-7, 0);
    QTest::wheelEvent(window, point, QPoint(0, -1), pixels, Qt::NoModifier, Qt::ScrollUpdate);
    QCOMPARE(offset(), afterNotch + 7);

    for (int i = 0; i < model->count(); ++i) {
        QTest::wheelEvent(window, point, QPoint(0, -120));
    }
    QTRY_VERIFY(list->property(vertical ? "atYEnd" : "atXEnd").toBool());
    const auto end = offset();
    QTest::wheelEvent(window, point, QPoint(0, -120));
    QCOMPARE(offset(), end);
    for (int i = 0; i < model->count(); ++i) {
        QTest::wheelEvent(window, point, QPoint(0, 120));
    }
    QCOMPARE(offset(), start);
    QCOMPARE(changes.count(), 0);
    QCOMPARE(model->currentIndex(), 0);

    // Explicit keyboard focus must still reveal the selected tab after browsing.
    QTest::wheelEvent(window, point, QPoint(0, -360));
    QVERIFY(offset() > start);
    QVERIFY(QMetaObject::invokeMethod(tabs, "focusCurrentTab"));
    QTRY_COMPARE(offset(), start);
    QCOMPARE(changes.count(), 0);
}

void WindowManagerTest::bellIndicators()
{
    Windows fixture;
    fixture.settings.setVisualBell(false);
    fixture.settings.setTabBarPosition(TerminalSettings::Left);
    auto *window = fixture.open();
    QVERIFY(window);
    window->requestActivate();
    QVERIFY(QTest::qWaitForWindowActive(window));
    auto *model = fixture.manager.sessions(window);
    auto *first = model->currentSession();
    first->feed("\a");
    QVERIFY(!first->bellPending());
    QVERIFY(model->launchTab({}, QStringLiteral("Transfer test"), false, QStringLiteral("Second")));
    auto *second = model->currentSession();
    QVERIFY(model->launchTab({}, QStringLiteral("Transfer test"), false, QStringLiteral("Third")));
    auto *third = model->currentSession();
    const auto item = [window](const QString &name) {
        return findVisualItem(window->contentItem(), name);
    };
    QTRY_VERIFY(item(QStringLiteral("terminalTabBell0")) && item(QStringLiteral("terminalTabBell1")));
    auto *bell = item(QStringLiteral("terminalTabBell0"));
    auto *other = item(QStringLiteral("terminalTabBell1"));
    auto *status = item(QStringLiteral("terminalTabIcon0"));
    auto *button = item(QStringLiteral("terminalTab0"));
    QVERIFY(button && status);
    auto *tip = button->findChild<QObject *>(QStringLiteral("terminalTabToolTip0"));
    auto *surface = findVisualItem(button, QStringLiteral("terminalTabSurface"));
    QVERIFY(tip && surface);
    const auto restingColor = surface->property("color").value<QColor>();
    QVERIFY(!bell->isVisible());

    // A program badge and the desktop notification cooldown must not mask a bell.
    first->feed("\033]7501;state=blocked:kind=permission:app=terraform:msg=QXBwbHk/\033\\");
    QVERIFY(!first->programStatusIcon().isEmpty());
    first->feed("\a\a");
    second->feed("\a");
    QTRY_VERIFY(bell->isVisible() && other->isVisible() && !status->isVisible());
    QTRY_VERIFY(surface->property("color").value<QColor>() != restingColor);
    QVERIFY(KColorUtils::contrastRatio(bell->property("color").value<QColor>(), surface->property("color").value<QColor>()) >= 3.0);
    QVERIFY(tip->property("text").toString().contains(QStringLiteral("Terminal bell")));
    QCOMPARE(model->currentSession(), third);
    fixture.settings.setShowTabStatusIcons(false);
    for (auto position : {TerminalSettings::Top, TerminalSettings::Bottom, TerminalSettings::Left}) {
        fixture.settings.setTabBarPosition(position);
        QTRY_VERIFY(bell->isVisible() && other->isVisible() && bell->width() > 0);
    }

    // The current tab may itself ring while the user is in another window.
    QQuickWindow away;
    away.show();
    away.requestActivate();
    QVERIFY(QTest::qWaitForWindowActive(&away));
    third->feed("\a");
    QVERIFY(third->bellPending());
    window->requestActivate();
    QVERIFY(QTest::qWaitForWindowActive(window));
    QVERIFY(third->bellPending());

    // Inspecting a list must not acknowledge anything.
    const auto checkList = [&](const QString &actionName, const QString &dialogName, const QString &marker) {
        auto *action = window->findChild<QObject *>(actionName);
        QVERIFY(action);
        QTRY_VERIFY(action->property("enabled").toBool());
        if (actionName == QStringLiteral("searchTabsAction")) {
            QTest::keyClick(window, Qt::Key_O, Qt::ControlModifier | Qt::ShiftModifier);
        } else {
            QVERIFY(QMetaObject::invokeMethod(action, "trigger"));
        }
        auto *dialog = window->findChild<QObject *>(dialogName);
        QVERIFY(dialog);
        QTRY_VERIFY(dialog->property("opened").toBool());
        QTRY_VERIFY(item(marker) && item(marker)->isVisible());
        QVERIFY(QMetaObject::invokeMethod(dialog, "close"));
        QTRY_VERIFY(window->property("terminalActionsEnabled").toBool());
    };
    checkList(QStringLiteral("searchTabsAction"), QStringLiteral("chooserDialog"), QStringLiteral("searchTabBell"));
    checkList(QStringLiteral("organizeTabsAction"), QStringLiteral("tabOrganizer"), QStringLiteral("organizerBell"));
    checkList(QStringLiteral("searchPanesAction"), QStringLiteral("panePicker"), QStringLiteral("searchPaneBell"));
    QVERIFY(first->bellPending() && second->bellPending() && third->bellPending());
    QTRY_VERIFY(qobject_cast<TerminalView *>(window->activeFocusItem()));
    QSignalSpy output(third, &Session::outputChunkReceived);
    QTest::keyClick(window, Qt::Key_X);
    QTRY_VERIFY(!third->bellPending());
    QTRY_VERIFY(!output.isEmpty());
    const auto click = [window](QQuickItem *target) {
        QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, target->mapToScene(target->boundingRect().center()).toPoint());
    };
    auto *selectedTab = item(QStringLiteral("terminalTab2"));
    auto *terminal = qobject_cast<TerminalView *>(window->activeFocusItem());
    QVERIFY(selectedTab && terminal);
    third->markBellPending();
    click(terminal);
    QTRY_VERIFY(!third->bellPending());
    third->markBellPending();
    click(selectedTab);
    QTRY_VERIFY(!third->bellPending());
    QVERIFY(first->bellPending() && second->bellPending());
    click(button);
    QTRY_VERIFY(!bell->isVisible() && other->isVisible());
    fixture.settings.setShowTabStatusIcons(true);
    QTRY_VERIFY(status->isVisible());
    QVERIFY(!first->programStatusIcon().isEmpty());

    // An alert in a sibling pane remains visible on the selected tab.
    QVERIFY(model->splitPane(Qt::RightEdge));
    auto *sibling = model->currentSession();
    first->feed("\a");
    QTRY_VERIFY(bell->isVisible());
    auto *content = fixture.manager.paneContent(model->currentTab()->paneForSession(first));
    QVERIFY(content);
    auto *headerBell = findVisualItem(content, QStringLiteral("paneHeaderBell"));
    QVERIFY(headerBell);
    QTRY_VERIFY(headerBell->isVisible());
    model->activateSession(first);
    QTRY_VERIFY(!bell->isVisible() && !headerBell->isVisible() && other->isVisible());
    model->activateSession(second);
    QTRY_VERIFY(!other->isVisible());

    // Two ringing panes in the same tab have one badge and two destinations.
    auto *counter = item(QStringLiteral("pendingBellsButton"));
    QVERIFY(counter && !counter->isVisible());
    first->feed("\a");
    sibling->feed("\a");
    QTRY_COMPARE(counter->property("ringingTabCount").toInt(), 1);
    QTRY_VERIFY(counter->isVisible() && counter->width() > 0);
    click(counter);
    auto *picker = window->findChild<QObject *>(QStringLiteral("panePicker"));
    QVERIFY(picker);
    QTRY_VERIFY(picker->property("opened").toBool());
    QTRY_COMPARE(picker->property("count").toInt(), 2);
    QTest::keyClick(window, Qt::Key_Return);
    QTRY_COMPARE(model->currentSession(), first);
    QVERIFY(!first->bellPending() && sibling->bellPending());
    QCOMPARE(counter->property("ringingTabCount").toInt(), 1);
    model->activateSession(sibling);
    QTRY_VERIFY(!counter->isVisible());
}

void WindowManagerTest::crossWindowPanePicker()
{
    Windows fixture;
    auto *first = fixture.open();
    auto *second = fixture.open();
    QVERIFY(first && second && first != second);
    auto *source = fixture.manager.sessions(first);
    auto *other = fixture.manager.sessions(second);
    auto *remote = other->currentSession();
    const QString id = remote->id().toString(QUuid::WithoutBraces);
    QVERIFY(other->splitPane(Qt::RightEdge));
    auto *sibling = other->currentSession();
    sibling->setPrivatePane(true);
    QCOMPARE(fixture.manager.panePickerEntries(source).size(), 2);
    QCOMPARE(fixture.manager.panePickerEntries(other).size(), 3);
    first->requestActivate();
    QVERIFY(QTest::qWaitForWindowActive(first));
    auto *counter = findVisualItem(first->contentItem(), QStringLiteral("pendingBellsButton"));
    QVERIFY(counter);
    sibling->feed("\a");
    QVERIFY(sibling->bellPending());
    QCOMPARE(fixture.manager.pendingBellTabs(other), 1);
    QCOMPARE(counter->property("ringingTabCount").toInt(), 0);
    remote->feed("\a");
    QTRY_COMPARE(counter->property("ringingTabCount").toInt(), 1);
    remote->setPrivatePane(true);
    QCOMPARE(fixture.manager.panePickerEntries(source).size(), 1);
    QCOMPARE(counter->property("ringingTabCount").toInt(), 0);
    QVERIFY(!fixture.manager.focusPickedPane(source, id));
    remote->setPrivatePane(false);
    QVERIFY(fixture.manager.focusPickedPane(source, id));
    QTRY_COMPARE(other->currentSession(), remote);
    QTRY_VERIFY(!remote->bellPending());
    QVERIFY(sibling->bellPending());
    sibling->setPrivatePane(false);
    QCOMPARE(counter->property("ringingTabCount").toInt(), 1);
    other->closePane(sibling);
    QCOMPARE(other->currentTab()->paneCount(), 1);
    QCOMPARE(counter->property("ringingTabCount").toInt(), 0);
}

void WindowManagerTest::bellBurst_data()
{
    QTest::addColumn<bool>("clickPopup");
    QTest::newRow("ignore-all") << false;
    QTest::newRow("open-one") << true;
}

void WindowManagerTest::bellBurst()
{
    QFETCH(bool, clickPopup);
    Windows fixture;
    fixture.settings.setTabBarPosition(TerminalSettings::Top);
    auto *window = fixture.open();
    QVERIFY(window);
    window->resize(520, 720);
    auto *model = fixture.manager.sessions(window);
    auto *desktop = window->property("desktopIntegration").value<DesktopIntegration *>();
    QVERIFY(desktop);
    for (int i = 1; i < 10; ++i) {
        QVERIFY(model->launchTab({}, QStringLiteral("Transfer test"), false, QStringLiteral("Job %1").arg(i + 1)));
    }
    auto *button = findVisualItem(window->contentItem(), QStringLiteral("pendingBellsButton"));
    QVERIFY(button && !button->isVisible());
    auto *tabs = findVisualItem(window->contentItem(), QStringLiteral("terminalTabs"));
    QVERIFY(tabs);
    QTRY_VERIFY(tabs->property("overflowing").toBool());

    QQuickWindow away;
    away.show();
    away.requestActivate();
    QVERIFY(QTest::qWaitForWindowActive(&away));
    for (int i = 0; i < 10; ++i) {
        model->tabAt(i)->currentSession()->feed("\a\a");
    }
    QCOMPARE(button->property("ringingTabCount").toInt(), 10);
    auto *notification = desktop->findChild<KNotification *>();
    QVERIFY(notification && notification->defaultAction());
    if (clickPopup) {
        // Exercise the same action the desktop invokes, without a notification server.
        QVERIFY(QMetaObject::invokeMethod(notification->defaultAction(), "activated"));
    } else {
        notification->close();
    }
    window->requestActivate();
    QVERIFY(QTest::qWaitForWindowActive(window));
    const int remaining = clickPopup ? 9 : 10;
    QTRY_COMPARE(button->property("ringingTabCount").toInt(), remaining);
    QCOMPARE(model->currentIndex(), clickPopup ? 0 : 9);
    for (int i = 0; i < 10; ++i) {
        auto *bell = findVisualItem(window->contentItem(), QStringLiteral("terminalTabBell%1").arg(i));
        QVERIFY(bell);
        QCOMPARE(bell->isVisible(), !clickPopup || i != 0);
    }

    QTRY_VERIFY(button->isVisible() && button->width() > 0);
    QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, button->mapToScene(button->boundingRect().center()).toPoint());
    auto *picker = window->findChild<QObject *>(QStringLiteral("panePicker"));
    QVERIFY(picker);
    QTRY_VERIFY(picker->property("opened").toBool());
    QTRY_COMPARE(picker->property("count").toInt(), remaining);
    QCOMPARE(button->property("ringingTabCount").toInt(), remaining);
    QTest::keyClick(window, Qt::Key_Return);
    QTRY_COMPARE(model->currentIndex(), clickPopup ? 1 : 0);
    QTRY_COMPARE(button->property("ringingTabCount").toInt(), remaining - 1);
    for (int i = 0; i < 10; ++i) {
        QCOMPARE(model->tabAt(i)->bellPending(), i > model->currentIndex());
    }
    auto *selected = model->currentSession();
    selected->markBellPending();
    model->closeTab(9);
    QTRY_COMPARE(model->count(), 9);
    QCOMPARE(model->currentSession(), selected);
    QVERIFY(selected->bellPending());
    QCOMPARE(button->property("ringingTabCount").toInt(), remaining - 1);
}

void WindowManagerTest::terminalTabIcons()
{
    Windows fixture;
    fixture.settings.setTabBarPosition(TerminalSettings::Left);
    fixture.settings.setShowTabStatusIcons(true);
    auto *window = fixture.open();
    QVERIFY(window);
    auto *model = fixture.manager.sessions(window);
    auto *session = model->currentSession();
    auto *tab = findVisualItem(window->contentItem(), QStringLiteral("terminalTab0"));
    QVERIFY(tab);
    auto *icon = findVisualItem(tab, QStringLiteral("terminalTabIcon0"));
    auto *label = findVisualItem(tab, QStringLiteral("terminalTabLabel0"));
    QVERIFY(icon && label);
    QTRY_VERIFY(icon->isVisible() && icon->width() > 0);
    const auto image = [icon] {
        return icon->property("source").value<QIcon>().pixmap(QSize(16, 16), 1).toImage();
    };
    const auto normal = image();
    QVERIFY(!normal.isNull());
    const auto top = normal.copy(0, 0, 16, 6);
    const auto titleX = label->x();

    session->setReadOnly(true);
    QTRY_VERIFY(image() != normal);
    QCOMPARE(image().copy(0, 0, 16, 6), top);
    fixture.settings.setShowTabStatusIcons(false);
    QTRY_COMPARE(image(), normal);
    QVERIFY(icon->isVisible());
    QCOMPARE(label->x(), titleX);
    session->setReadOnly(false);
    fixture.settings.setShowTabStatusIcons(true);

    for (auto position : {TerminalSettings::Top, TerminalSettings::Bottom, TerminalSettings::Left}) {
        fixture.settings.setTabBarPosition(position);
        QTRY_VERIFY(icon->isVisible() && tab->property("sidebar").toBool() == (position == TerminalSettings::Left));
        QTRY_COMPARE(image(), normal);
        session->feed("\033]9;4;4;32\033\\");
        QTRY_VERIFY(image() != normal);
        QCOMPARE(image().copy(0, 0, 16, 6), top);
        QVERIFY(!tab->property("progressDescription").toString().isEmpty());
        session->feed("\033]9;4;0;\033\\");
        QTRY_COMPARE(image(), normal);
    }

#ifdef KWI_TEST_PROGRAM_STATUS
    const auto width = icon->width();
    QList<QImage> states;
    for (const auto *state : {"working", "blocked", "done", "error"}) {
        session->feed(QByteArray("\033]7501;state=") + state + ":app=build\033\\");
        QTRY_VERIFY(!tab->property("programStatusDescription").toString().isEmpty());
        const auto marked = image();
        QCOMPARE(marked.copy(0, 0, 16, 6), top);
        QVERIFY(marked != normal && !states.contains(marked));
        states.append(marked);
        QCOMPARE(icon->width(), width);
        QCOMPARE(label->x(), titleX);
    }
    session->feed("\033]7501;state=clear\033\\");
    QTRY_COMPARE(image(), normal);
#endif
}

void WindowManagerTest::missingTabIconTheme()
{
    const auto theme = QIcon::themeName();
    const auto paths = QIcon::themeSearchPaths();
    const auto fallback = QIcon::fallbackThemeName();
    const auto restore = qScopeGuard([&] {
        QIcon::setThemeSearchPaths(paths);
        QIcon::setFallbackThemeName(fallback);
        QIcon::setThemeName(theme);
    });
    QIcon::setThemeSearchPaths({QStringLiteral(":/no-such-theme")});
    QIcon::setFallbackThemeName({});
    QIcon::setThemeName(QStringLiteral("kwi-missing-test-theme"));

    for (const qreal scale : {1.0, 1.5, 2.0}) {
        QVERIFY(!TabIcons::bell().pixmap(QSize(16, 16), scale).isNull());
        QVERIFY(!TabIcons::pin().pixmap(QSize(16, 16), scale).isNull());
        const auto icon = TabIcons::terminal({}).pixmap(QSize(16, 16), scale);
        const auto marked = TabIcons::terminal(QStringLiteral("nonexistent-emblem")).pixmap(QSize(16, 16), scale);
        QCOMPARE(icon.deviceIndependentSize(), QSizeF(16, 16));
        QVERIFY(icon.toImage().pixelColor(icon.width() / 2, icon.height() / 2).alpha() > 0);
        QCOMPARE(icon.toImage().copy(0, 0, icon.width(), int(6 * scale)), marked.toImage().copy(0, 0, icon.width(), int(6 * scale)));
        QVERIFY(icon.toImage() != marked.toImage());

        QList<QImage> choices;
        for (const auto &choice : TabIcons::choices()) {
            const auto name = choice.toMap().value(QStringLiteral("name")).toString();
            const auto image = TabIcons::terminal({}, name).pixmap(QSize(16, 16), scale).toImage();
            QVERIFY2(!image.isNull(), qPrintable(name));
            QVERIFY2(!choices.contains(image), qPrintable(name));
            choices.append(image);
        }
        QCOMPARE(choices.size(), 8);
    }
}

void WindowManagerTest::workflowDialogs()
{
    Windows fixture;
    fixture.settings.setGettingStartedTourSeen(false);
    QVERIFY(fixture.settings.save());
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
    auto *currentSession = qobject_cast<TerminalSession *>(model->currentSession());
    QVERIFY(currentSession);
    QTRY_COMPARE(currentSession->state(), Session::State::Running);
    QVERIFY(model->currentTab());
    auto *terminalView = view(fixture.manager, model->currentTab()->paneForSession(currentSession));
    QVERIFY(terminalView);
    const bool savedCopyOnSelect = currentSession->settings()->copyOnSelect();
    QVERIFY(currentSession->applyOutputWatchProfileSetting(QStringLiteral("copy-on-select"), !savedCopyOnSelect));
    QTRY_COMPARE(terminalView->property("copyOnSelect").toBool(), !savedCopyOnSelect);
    QCOMPARE(currentSession->settings()->copyOnSelect(), savedCopyOnSelect);
    QVERIFY(currentSession->applyOutputWatchProfileSetting(QStringLiteral("copy-on-select"), savedCopyOnSelect));
    QTRY_COMPARE(terminalView->property("copyOnSelect").toBool(), savedCopyOnSelect);
    const auto bindings = fixture.manager.appliedShortcutNames();
    QVERIFY(bindings.value(QStringLiteral("io.github.snapetech_org.kwing.tabs/focus_tabs")).toStringList().contains(QStringLiteral("Ctrl+Shift+F6")));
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
    QVariant saveDialogResult;
    QVERIFY(QMetaObject::invokeMethod(window, "outputSaveDialog", Q_RETURN_ARG(QVariant, saveDialogResult)));
    auto *saveDialog = saveDialogResult.value<QObject *>();
    QVERIFY(saveDialog);
    QCOMPARE(saveDialog->objectName(), QStringLiteral("saveOutputDialog"));
    for(const auto &item:dialogs)QVERIFY2(!window->findChild<QObject *>(item.second),qPrintable(item.second));
    const QString macroName=QStringLiteral("Palette fixture ")+QUuid::createUuid().toString(QUuid::WithoutBraces);
    QVERIFY(model->saveMacroRecipe(macroName,{QVariantMap{{QStringLiteral("label"),QStringLiteral("Inspect")},{QStringLiteral("kind"),QStringLiteral("note")},{QStringLiteral("text"),QStringLiteral("Review only")}}},{}));
    QVariantMap savedMacro;
    for(const auto &recipe:model->macroRecipes())if(recipe.toMap().value(QStringLiteral("name")).toString()==macroName)savedMacro=recipe.toMap();
    QVERIFY(!savedMacro.isEmpty());
    const auto paletteId=savedMacro.value(QStringLiteral("paletteId")).toString();
    const auto macroRevision=savedMacro.value(QStringLiteral("revision")).toString();
    for (const auto &item : dialogs) {
        auto *action = window->findChild<QObject *>(item.first);
        QVERIFY2(action, qPrintable(item.first));
        QTRY_VERIFY(action->property("enabled").toBool());
        QVERIFY(QMetaObject::invokeMethod(action, "trigger"));
        auto *dialog = window->findChild<QObject *>(item.second);
        QVERIFY2(dialog, qPrintable(item.second));
        if(item.first==QLatin1String("remoteFilesAction")) QVERIFY(window->findChild<QObject *>(QStringLiteral("remoteFilesService")));
        if(item.first==QLatin1String("sessionShareAction")) QVERIFY(window->findChild<QObject *>(QStringLiteral("sessionSharingService")));
        if(item.first==QLatin1String("managedTunnelAction")) QVERIFY(window->findChild<QObject *>(QStringLiteral("managedTunnelService")));
        QTRY_VERIFY(dialog->property("visible").toBool());
        if(item.first==QLatin1String("outputWatchesAction")){
            auto *watchAction=dialog->findChild<QObject *>(QStringLiteral("outputWatchAction"));
            QVERIFY(watchAction);
            QCOMPARE(watchAction->property("count").toInt(),34);
            auto *paneSetting=window->findChild<QObject *>(QStringLiteral("outputWatchPaneSetting"));
            auto *paneSettingState=window->findChild<QObject *>(QStringLiteral("outputWatchPaneSettingState"));
            auto *paneSettingSearch=window->findChild<QObject *>(QStringLiteral("outputWatchPaneSettingSearch"));
            QVERIFY(paneSetting);
            QVERIFY(paneSettingState);
            QVERIFY(paneSettingSearch);
            QCOMPARE(paneSetting->property("count").toInt(), 36);
            dialog->setProperty("paneSettingSearchText", QStringLiteral("capture"));
            QCOMPARE(paneSetting->property("count").toInt(), 2);
            dialog->setProperty("paneSettingSearchText", QStringLiteral("scrollbar"));
            QCOMPARE(paneSetting->property("count").toInt(), 2);
            dialog->setProperty("paneSettingSearchText", QString{});
            QCOMPARE(paneSetting->property("count").toInt(), 36);
            QCOMPARE(paneSettingState->property("count").toInt(),2);
            QVERIFY(window->findChild<QObject *>(QStringLiteral("outputWatchAlertDialogLoader")));
            auto *watchType=dialog->findChild<QObject *>(QStringLiteral("outputWatchType"));
            QVERIFY(watchType);
            QCOMPARE(watchType->property("count").toInt(),3);
            auto *eventType=dialog->findChild<QObject *>(QStringLiteral("outputWatchEventType"));
            QVERIFY(eventType);
            QCOMPARE(eventType->property("count").toInt(),18);
            auto *eventFilter=dialog->findChild<QObject *>(QStringLiteral("outputWatchEventFilter"));
            QVERIFY(eventFilter);
            watchType->setProperty("currentIndex",2);
            eventType->setProperty("currentIndex",1);
            QTRY_VERIFY(eventFilter->property("placeholderText").toString().contains(QStringLiteral("exit:3")));
            QVERIFY(dialog->findChild<QObject *>(QStringLiteral("outputWatchActionTemplate")));
            QVERIFY(dialog->findChild<QObject *>(QStringLiteral("outputWatchVariableName")));
            QVERIFY(dialog->findChild<QObject *>(QStringLiteral("outputWatchStopProcessing")));
            QVERIFY(dialog->findChild<QObject *>(QStringLiteral("outputWatchInstant")));
            QVERIFY(dialog->findChild<QObject *>(QStringLiteral("outputWatchJobFilter")));
            QVERIFY(dialog->findChild<QObject *>(QStringLiteral("outputWatchCapturesView")));
            QVERIFY(dialog->findChild<QObject *>(QStringLiteral("outputWatchPreparedTextView")));
            QVERIFY(dialog->findChild<QObject *>(QStringLiteral("outputWatchReviewedText")));
            QVERIFY(dialog->findChild<QObject *>(QStringLiteral("outputWatchReviewedTextConfirmation")));
            QVERIFY(dialog->findChild<QObject *>(QStringLiteral("stopOutputWatchCoprocess")));
            QVERIFY(dialog->findChild<QObject *>(QStringLiteral("outputWatchClearTabColor")));
            QVERIFY(dialog->findChild<QObject *>(QStringLiteral("outputWatchClearHighlights")));
            QVERIFY(dialog->findChild<QObject *>(QStringLiteral("outputWatchClearLinks")));
            QVERIFY(dialog->findChild<QObject *>(QStringLiteral("outputWatchReviewCaptureExport")));
            auto *captureReviewDialog=dialog->findChild<QObject *>(QStringLiteral("outputWatchCaptureExportReview"));
            QVERIFY(captureReviewDialog);
            QVERIFY(captureReviewDialog->findChild<QObject *>(QStringLiteral("outputWatchCaptureExportPreview")));
            auto *captureConfirmation=captureReviewDialog->findChild<QObject *>(QStringLiteral("outputWatchCaptureExportConfirmation"));
            auto *saveReviewedCaptures=captureReviewDialog->findChild<QObject *>(QStringLiteral("outputWatchSaveReviewedCaptures"));
            QVERIFY(captureConfirmation && saveReviewedCaptures);
            auto *watchSession=model->currentSession();
            QVERIFY(watchSession->addConfiguredRegexOutputRule(QStringLiteral("Dialog capture export"),QStringLiteral("UI_CAPTURE_EXPORT"),
                false,QStringLiteral("capture-output"),{}, {},false));
            watchSession->feed("UI_CAPTURE_EXPORT line\r\n");
            QTRY_COMPARE(watchSession->outputWatchCaptures().size(),1);
            QVERIFY(QMetaObject::invokeMethod(dialog,"reviewCapturedOutputForExport"));
            QTRY_VERIFY(captureReviewDialog->property("visible").toBool());
            auto *capturePreview=captureReviewDialog->findChild<QObject *>(QStringLiteral("outputWatchCaptureExportPreview"));
            QVERIFY(capturePreview->property("text").toString().contains(QStringLiteral("UI_CAPTURE_EXPORT line")));
            QVERIFY(captureConfirmation->setProperty("checked",true));
            QTRY_VERIFY(saveReviewedCaptures->property("enabled").toBool());
            QVERIFY(QMetaObject::invokeMethod(captureReviewDialog,"close"));
            for(const auto &rule:watchSession->outputRules())watchSession->removeOutputRule(rule.toMap().value(QStringLiteral("id")).toString());
            watchSession->clearOutputWatchCaptures();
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
        if (item.first == QLatin1String("localFilesAction")) {
            QTRY_VERIFY(dialog->property("opened").toBool());
            const QPointer<QQuickItem> invoker = window->activeFocusItem();
            QVERIFY(invoker);
            QTest::keyClick(window, Qt::Key_F1);
            auto *help = window->findChild<QObject *>(QStringLiteral("workflowHelpDialog"));
            QVERIFY(help);
            QTRY_VERIFY(help->property("opened").toBool());
            QVERIFY(help->property("referenceOnly").toBool());
            QCOMPARE(help->property("initialTopic").toString(), item.first);
            QTest::keyClick(window, Qt::Key_Escape);
            QTRY_VERIFY(!help->property("visible").toBool());
            QVERIFY(dialog->property("opened").toBool());
            QTRY_VERIFY(invoker && invoker->hasActiveFocus());
        }
        if (item.first == QLatin1String("gettingStartedAction")) {
            QTRY_VERIFY(dialog->property("opened").toBool());
            QTest::keyClick(window, Qt::Key_Space);
            QTRY_COMPARE(dialog->property("currentStep").toInt(), 1);
            QVERIFY(dialog->property("visible").toBool());
            QVERIFY(!fixture.settings.gettingStartedTourSeen());
            QTest::keyClick(window, Qt::Key_Space);
            QTRY_COMPARE(dialog->property("currentStep").toInt(), 2);
            QTest::keyClick(window, Qt::Key_Space);
            QTRY_VERIFY(!dialog->property("visible").toBool());
            QTRY_VERIFY(fixture.settings.gettingStartedTourSeen());
            continue;
        }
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
            QVERIFY(session->outputRules().isEmpty());
            QVERIFY(session->removeOutputWatchRecipe(name,session->outputWatchRecipes().first().toMap().value(QStringLiteral("revision")).toString()));
            const auto regexName=QStringLiteral("Saved regex alert");
            const auto pattern=QStringLiteral(R"(failed:\s+\d{3})");
            QVERIFY(session->saveRegexWatchRecipe(regexName,pattern,false,{}));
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
            const auto savedRows=session->outputWatchRecipes();
            const auto regexRow=std::find_if(savedRows.cbegin(),savedRows.cend(),[&](const QVariant &row){return row.toMap().value(QStringLiteral("name")).toString()==regexName;});
            QVERIFY(regexRow!=savedRows.cend());
            QVERIFY(session->removeOutputWatchRecipe(regexName,regexRow->toMap().value(QStringLiteral("revision")).toString()));
            const auto eventName=QStringLiteral("Saved directory event");
            const auto eventFilter=QStringLiteral(R"(^/srv/(.+)$)");
            QVERIFY(session->saveConfiguredEventWatchRecipe(eventName,QStringLiteral("directory-changed"),eventFilter,false,
                QStringLiteral("notify"),{}, {},false,{}));
            QVERIFY(QMetaObject::invokeMethod(dialog,"refreshRecipes"));
            const auto eventRows=dialog->property("recipes").toList();
            auto eventIndex=-1;
            for(qsizetype i=0;i<eventRows.size();++i)if(eventRows.at(i).toMap().value(QStringLiteral("name")).toString()==eventName)eventIndex=int(i);
            QVERIFY(eventIndex>=0);
            QVERIFY(QMetaObject::invokeMethod(dialog,"loadRecipe",Q_ARG(int,eventIndex)));
            QCOMPARE(watchType->property("currentIndex").toInt(),2);
            auto *eventType=dialog->findChild<QObject *>(QStringLiteral("outputWatchEventType"));
            auto *eventFilterEditor=dialog->findChild<QObject *>(QStringLiteral("outputWatchEventFilter"));
            QVERIFY(eventType && eventFilterEditor);
            QCOMPARE(eventType->property("currentValue").toString(),QStringLiteral("directory-changed"));
            QCOMPARE(eventFilterEditor->property("text").toString(),eventFilter);
            const auto updatedRows=session->outputWatchRecipes();
            const auto eventRow=std::find_if(updatedRows.cbegin(),updatedRows.cend(),[&](const QVariant &row){
                return row.toMap().value(QStringLiteral("name")).toString()==eventName;
            });
            QVERIFY(eventRow!=updatedRows.cend());
            QVERIFY(session->removeOutputWatchRecipe(eventName,eventRow->toMap().value(QStringLiteral("revision")).toString()));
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
    for (const auto *name : {"privatePaneAction", "clearHistoryAction", "resetTerminalAction"}) {
        auto *action = window->findChild<QObject *>(QString::fromLatin1(name));
        QVERIFY(action);
        QTRY_VERIFY(action->property("enabled").toBool());
        const auto originalPrivacy = model->currentSession()->privatePane();
        QVERIFY(QMetaObject::invokeMethod(action, "trigger"));
        auto *review = window->findChild<QObject *>(QStringLiteral("paneChangeReview"));
        QVERIFY(review);
        QTRY_VERIFY(review->property("opened").toBool());
        QCOMPARE(model->currentSession()->privatePane(), originalPrivacy);
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(!review->property("visible").toBool());
        QCOMPARE(model->currentSession()->privatePane(), originalPrivacy);
    }
    auto *alertSession = model->currentSession();
    QVERIFY(alertSession);
    Q_EMIT model->outputWatchAlertRequested(alertSession, QStringLiteral("First watch"), QStringLiteral("First alert body"));
    Q_EMIT model->outputWatchAlertRequested(alertSession, QStringLiteral("Second watch"), QStringLiteral("Second alert body"));
    auto *alertDialog = window->findChild<QObject *>(QStringLiteral("outputWatchAlertDialog"));
    QTRY_VERIFY(alertDialog && alertDialog->property("visible").toBool());
    auto *alertMessage = alertDialog->findChild<QObject *>(QStringLiteral("outputWatchAlertMessage"));
    QVERIFY(alertMessage);
    QCOMPARE(alertMessage->property("text").toString(), QStringLiteral("First alert body"));
    QVERIFY(QMetaObject::invokeMethod(alertDialog, "accept"));
    QTRY_COMPARE(alertMessage->property("text").toString(), QStringLiteral("Second alert body"));
    QVERIFY(alertDialog->property("visible").toBool());
    QVERIFY(QMetaObject::invokeMethod(alertDialog, "accept"));
    QTRY_VERIFY(!alertDialog->property("visible").toBool());
    const auto reviewWorkgroup = QStringLiteral("Review prompt UI ") + QUuid::createUuid().toString(QUuid::WithoutBraces);
    QVERIFY(model->saveWorkgroupRecipe(reviewWorkgroup, {QVariantMap{
        {QStringLiteral("kind"), QStringLiteral("peer")}, {QStringLiteral("id"), QStringLiteral("review")},
        {QStringLiteral("name"), QStringLiteral("Review")},
        {QStringLiteral("command"), QStringLiteral("printf %s \\(codeReviewModelFlag) \\(codeReviewPrompt)")},
        {QStringLiteral("mode"), QStringLiteral("code-review")}}}, {}));
    QVERIFY(!model->enterWorkgroup(model->currentSession(), reviewWorkgroup));
    auto *reviewPrompt = window->findChild<QObject *>(QStringLiteral("workgroupReviewPromptDialog"));
    QTRY_VERIFY(reviewPrompt && reviewPrompt->property("visible").toBool());
    auto *reviewText = reviewPrompt->findChild<QObject *>(QStringLiteral("workgroupReviewPrompt"));
    auto *reviewCommand = reviewPrompt->findChild<QObject *>(QStringLiteral("workgroupReviewCommandPreview"));
    auto *reviewModel = reviewPrompt->findChild<QObject *>(QStringLiteral("workgroupReviewModel"));
    auto *savedPromptName = reviewPrompt->findChild<QObject *>(QStringLiteral("savedPromptName"));
    auto *savedPromptPicker = reviewPrompt->findChild<QObject *>(QStringLiteral("savedReviewPromptPicker"));
    QVERIFY(reviewText && reviewCommand && reviewModel && savedPromptName && savedPromptPicker);
    QVERIFY(reviewText->setProperty("text", QString(4097, QLatin1Char('x'))));
    QTRY_COMPARE(reviewText->property("text").toString().size(), 4096);
    QVERIFY(reviewText->setProperty("text", QStringLiteral("Review this change")));
    QVERIFY(reviewModel->setProperty("text", QStringLiteral("sonnet")));
    QTRY_VERIFY(reviewCommand->property("text").toString().contains(QStringLiteral("Review this change")));
    QTRY_VERIFY(reviewCommand->property("text").toString().contains(QStringLiteral("--model 'sonnet'")));
    const QString savedReviewPromptName = QStringLiteral("Review-") + QUuid::createUuid().toString(QUuid::WithoutBraces);
    const auto removeSavedReviewPrompt = qScopeGuard([model, savedReviewPromptName] {
        (void)model->removeWorkgroupReviewPrompt(savedReviewPromptName);
    });
    QVERIFY(savedPromptName->setProperty("text", savedReviewPromptName));
    QVERIFY(QMetaObject::invokeMethod(reviewPrompt, "savePrompt"));
    QVariantList savedPromptRows;
    QTRY_VERIFY(([&] {
        savedPromptRows = reviewPrompt->property("savedPrompts").toList();
        return std::any_of(savedPromptRows.cbegin(), savedPromptRows.cend(), [&](const QVariant &row) {
            return row.toMap().value(QStringLiteral("name")).toString() == savedReviewPromptName;
        });
    })());
    int savedReviewPromptIndex = -1;
    for (qsizetype index = 0; index < savedPromptRows.size(); ++index) {
        if (savedPromptRows.at(index).toMap().value(QStringLiteral("name")).toString() == savedReviewPromptName)
            savedReviewPromptIndex = int(index);
    }
    QVERIFY(savedReviewPromptIndex >= 0);
    QVERIFY(savedPromptPicker->setProperty("currentIndex", savedReviewPromptIndex));
    QVERIFY(QMetaObject::invokeMethod(reviewPrompt, "removePrompt"));
    QTRY_VERIFY(([&] {
        const auto remaining = reviewPrompt->property("savedPrompts").toList();
        return std::none_of(remaining.cbegin(), remaining.cend(), [&](const QVariant &row) {
            return row.toMap().value(QStringLiteral("name")).toString() == savedReviewPromptName;
        });
    })());
    QVERIFY(QMetaObject::invokeMethod(reviewPrompt, "reject"));
    QTRY_VERIFY(!reviewPrompt->property("visible").toBool());
    const auto savedReviewRecipes = model->workgroupRecipes();
    const auto savedReview = std::find_if(savedReviewRecipes.cbegin(), savedReviewRecipes.cend(), [&](const QVariant &row) {
        return row.toMap().value(QStringLiteral("name")).toString() == reviewWorkgroup;
    });
    QVERIFY(savedReview != savedReviewRecipes.cend());
    QVERIFY(model->removeWorkgroupRecipe(reviewWorkgroup, savedReview->toMap().value(QStringLiteral("revision")).toString()));
    const auto gitWorkgroup = QStringLiteral("Git navigator UI ") + QUuid::createUuid().toString(QUuid::WithoutBraces);
    auto *gitWorkgroupMain = model->currentSession();
    const auto cleanupGitWorkgroup = qScopeGuard([model, gitWorkgroup, gitWorkgroupMain] {
        if (!model->activeWorkgroup(gitWorkgroupMain).isEmpty()) model->exitWorkgroup(gitWorkgroupMain);
        const auto recipes = model->workgroupRecipes();
        const auto recipe = std::find_if(recipes.cbegin(), recipes.cend(), [&](const QVariant &row) {
            return row.toMap().value(QStringLiteral("name")).toString() == gitWorkgroup;
        });
        if (recipe != recipes.cend())
            model->removeWorkgroupRecipe(gitWorkgroup, recipe->toMap().value(QStringLiteral("revision")).toString());
    });
    QVERIFY(model->saveWorkgroupRecipe(gitWorkgroup, {QVariantMap{
        {QStringLiteral("kind"), QStringLiteral("peer")}, {QStringLiteral("id"), QStringLiteral("git")},
        {QStringLiteral("name"), QStringLiteral("Git")}, {QStringLiteral("command"), QString{}}}}, {}));
    QVERIFY(model->enterWorkgroup(model->currentSession(), gitWorkgroup));
    QVERIFY(model->workgroupToolbarItems(gitWorkgroupMain).contains(QStringLiteral("git-navigator")));
    auto *gitWorkgroupContent = fixture.manager.paneContent(model->currentTab()->paneForSession(gitWorkgroupMain));
    QVERIFY(gitWorkgroupContent);
    const bool gitNavigatorVisible = QTest::qWaitFor([gitWorkgroupContent] {
        return findVisibleVisualItem(gitWorkgroupContent, QStringLiteral("workgroupToolbarItem_git-navigator"));
    }, 5000);
    QVERIFY(gitNavigatorVisible);
    auto *gitNavigatorButton = findVisibleVisualItem(gitWorkgroupContent, QStringLiteral("workgroupToolbarItem_git-navigator"));
    QVERIFY(QMetaObject::invokeMethod(gitNavigatorButton, "click"));
    auto *gitNavigator = window->findChild<QObject *>(QStringLiteral("workgroupGitNavigatorDialog"));
    QTRY_VERIFY(gitNavigator && gitNavigator->property("visible").toBool());
    auto *gitStatus = gitNavigator->findChild<QObject *>(QStringLiteral("workgroupGitStatus"));
    QTRY_VERIFY(gitStatus && !gitStatus->property("text").toString().isEmpty());
    QVERIFY(QMetaObject::invokeMethod(gitNavigator, "reject"));
    QTRY_VERIFY(!gitNavigator->property("visible").toBool());
    QVERIFY(model->exitWorkgroup(model->currentSession()));
    const auto gitRecipes = model->workgroupRecipes();
    const auto gitRecipe = std::find_if(gitRecipes.cbegin(), gitRecipes.cend(), [&](const QVariant &row) {
        return row.toMap().value(QStringLiteral("name")).toString() == gitWorkgroup;
    });
    QVERIFY(gitRecipe != gitRecipes.cend());
    QVERIFY(model->removeWorkgroupRecipe(gitWorkgroup, gitRecipe->toMap().value(QStringLiteral("revision")).toString()));
    Q_EMIT model->outputWatchAlertRequested(alertSession, QStringLiteral("Private watch"), QStringLiteral("Private alert body"));
    QTRY_VERIFY(alertDialog->property("visible").toBool());
    alertSession->setPrivatePane(true);
    QTRY_VERIFY(!alertDialog->property("visible").toBool());
    alertSession->setPrivatePane(false);
    Q_EMIT model->outputWatchAlertRequested(nullptr, QStringLiteral("Ended session"), QStringLiteral("This alert survives pane closure"));
    QTRY_VERIFY(alertDialog->property("visible").toBool());
    QCOMPARE(alertMessage->property("text").toString(), QStringLiteral("This alert survives pane closure"));
    QVERIFY(QMetaObject::invokeMethod(alertDialog, "accept"));
    QTRY_VERIFY(!alertDialog->property("visible").toBool());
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

void WindowManagerTest::quickSelectBatchJoiners()
{
    Windows fixture;
    auto *window = fixture.open();
    QVERIFY(window);
    const auto joinerOptions = window->property("quickSelectJoinerOptions").toList();
    QCOMPARE(joinerOptions.size(), 7);
    QStringList joiners;
    for (const auto &option : joinerOptions) {
        joiners.append(option.toMap().value(QStringLiteral("value")).toString());
    }
    for (const auto &joiner : {QStringLiteral("newline"), QStringLiteral("space"), QStringLiteral("comma"), QStringLiteral("empty"),
                               QStringLiteral("json"), QStringLiteral("auto"), QStringLiteral("index")}) {
        QVERIFY(joiners.contains(joiner));
    }
    const auto trailingSpaceOptions = window->property("quickSelectTrailingSpaceOptions").toList();
    QCOMPARE(trailingSpaceOptions.size(), 3);
    QStringList trailingSpaceModes;
    for (const auto &option : trailingSpaceOptions) {
        trailingSpaceModes.append(option.toMap().value(QStringLiteral("value")).toString());
    }
    QCOMPARE(trailingSpaceModes, (QStringList{QStringLiteral("auto"), QStringLiteral("always"), QStringLiteral("never")}));

    const QVariantList outOfOrder{
        QVariantMap{{QStringLiteral("startRow"), 9}, {QStringLiteral("startColumn"), 4}, {QStringLiteral("text"), QStringLiteral("second")}, {QStringLiteral("kind"), QStringLiteral("word")}},
        QVariantMap{{QStringLiteral("startRow"), 3}, {QStringLiteral("startColumn"), 8}, {QStringLiteral("text"), QStringLiteral("first")}, {QStringLiteral("kind"), QStringLiteral("word")}}
    };
    const auto batchText = [window](const QVariantList &entries, const QString &joiner, int index) {
        QString result;
        const bool invoked = QMetaObject::invokeMethod(window, "quickSelectBatchText", Q_RETURN_ARG(QString, result),
                                                       Q_ARG(QVariant, QVariant::fromValue(entries)), Q_ARG(QString, joiner), Q_ARG(int, index));
        return invoked ? result : QStringLiteral("<invoke-failed>");
    };
    const auto outputText = [window](const QVariantList &entries, const QString &joiner, int index, const QString &trailingSpace) {
        QString result;
        const bool invoked = QMetaObject::invokeMethod(window, "quickSelectBatchOutputText", Q_RETURN_ARG(QString, result),
                                                       Q_ARG(QVariant, QVariant::fromValue(entries)), Q_ARG(QString, joiner), Q_ARG(int, index), Q_ARG(QString, trailingSpace));
        return invoked ? result : QStringLiteral("<invoke-failed>");
    };
    QCOMPARE(batchText(outOfOrder, QStringLiteral("newline"), 1), QStringLiteral("first\nsecond"));
    QCOMPARE(batchText(outOfOrder, QStringLiteral("space"), 1), QStringLiteral("first second"));
    QCOMPARE(batchText(outOfOrder, QStringLiteral("comma"), 1), QStringLiteral("first, second"));
    QCOMPARE(batchText(outOfOrder, QStringLiteral("empty"), 1), QStringLiteral("firstsecond"));
    QCOMPARE(batchText(outOfOrder, QStringLiteral("json"), 1), QStringLiteral("[\"first\",\"second\"]"));
    QCOMPARE(batchText(outOfOrder, QStringLiteral("index"), 2), QStringLiteral("second"));
    QCOMPARE(batchText(outOfOrder, QStringLiteral("index"), 3), QString{});
    QCOMPARE(batchText(outOfOrder, QStringLiteral("auto"), 1), QStringLiteral("first second"));
    QCOMPARE(outputText(outOfOrder, QStringLiteral("newline"), 1, QStringLiteral("auto")), QStringLiteral("first\nsecond "));
    QCOMPARE(outputText(outOfOrder, QStringLiteral("comma"), 1, QStringLiteral("never")), QStringLiteral("first, second"));
    QCOMPARE(outputText(outOfOrder, QStringLiteral("index"), 2, QStringLiteral("always")), QStringLiteral("second "));
    QCOMPARE(outputText(outOfOrder, QStringLiteral("index"), 3, QStringLiteral("auto")), QString{});
    const QVariantList oneEntry{outOfOrder.at(1)};
    QCOMPARE(outputText(oneEntry, QStringLiteral("newline"), 1, QStringLiteral("auto")), QStringLiteral("first"));
    QCOMPARE(outputText(oneEntry, QStringLiteral("newline"), 1, QStringLiteral("always")), QStringLiteral("first "));
    const QVariantList pathEntries{
        QVariantMap{{QStringLiteral("startRow"), 2}, {QStringLiteral("startColumn"), 0}, {QStringLiteral("text"), QStringLiteral("src/main.cpp:5")}, {QStringLiteral("kind"), QStringLiteral("path-line")}},
        QVariantMap{{QStringLiteral("startRow"), 2}, {QStringLiteral("startColumn"), 20}, {QStringLiteral("text"), QStringLiteral("src/test.cpp:8")}, {QStringLiteral("kind"), QStringLiteral("path-line")}}
    };
    QCOMPARE(batchText(pathEntries, QStringLiteral("auto"), 1), QStringLiteral("src/main.cpp:5\nsrc/test.cpp:8"));
    const QVariantList numberEntries{
        QVariantMap{{QStringLiteral("startRow"), 2}, {QStringLiteral("startColumn"), 1}, {QStringLiteral("text"), QStringLiteral("22")}, {QStringLiteral("kind"), QStringLiteral("number")}},
        QVariantMap{{QStringLiteral("startRow"), 2}, {QStringLiteral("startColumn"), 8}, {QStringLiteral("text"), QStringLiteral("-1.25")}, {QStringLiteral("kind"), QStringLiteral("number")}}
    };
    QCOMPARE(batchText(numberEntries, QStringLiteral("auto"), 1), QStringLiteral("22 -1.25"));

    const QVariantList capturedEntries{
        QVariantMap{{QStringLiteral("startRow"), 1}, {QStringLiteral("startColumn"), 0}, {QStringLiteral("text"), QStringLiteral("BUG-1")},
                    {QStringLiteral("kind"), QStringLiteral("custom")},
                    {QStringLiteral("captures"), QVariantMap{{QStringLiteral("target"), QStringLiteral("BUG-1")},
                                                              {QStringLiteral("owner"), QStringLiteral("alice")}}}},
        QVariantMap{{QStringLiteral("startRow"), 2}, {QStringLiteral("startColumn"), 0}, {QStringLiteral("text"), QStringLiteral("BUG-2")},
                    {QStringLiteral("kind"), QStringLiteral("custom")},
                    {QStringLiteral("captures"), QVariantMap{{QStringLiteral("target"), QStringLiteral("BUG-2")},
                                                              {QStringLiteral("owner"), QStringLiteral("bob")}}}}
    };
    QVariant batchEntryValue;
    QVERIFY(QMetaObject::invokeMethod(window, "quickSelectBatchActionEntry", Q_RETURN_ARG(QVariant, batchEntryValue),
                                      Q_ARG(QVariant, QVariant::fromValue(capturedEntries)), Q_ARG(QString, QStringLiteral("comma")), Q_ARG(int, 1),
                                      Q_ARG(QString, QStringLiteral("never"))));
    const QVariantMap batchEntry{batchEntryValue.toMap()};
    QCOMPARE(batchEntry.value(QStringLiteral("text")).toString(), QStringLiteral("BUG-1, BUG-2"));
    QCOMPARE(batchEntry.value(QStringLiteral("count")).toInt(), 2);
    QCOMPARE(batchEntry.value(QStringLiteral("captures")).toMap().value(QStringLiteral("owner")).toString(), QStringLiteral("alice, bob"));

    const QVariantMap reviewedHint{{QStringLiteral("kind"), QStringLiteral("custom")},
                                   {QStringLiteral("text"), QStringLiteral("BUG-1")},
                                   {QStringLiteral("startColumn"), 4}, {QStringLiteral("startRow"), 7},
                                   {QStringLiteral("endColumn"), 8}, {QStringLiteral("endRow"), 7},
                                   {QStringLiteral("patternIndex"), 2}, {QStringLiteral("revision"), QStringLiteral("12")},
                                   {QStringLiteral("captures"), QVariantMap{{QStringLiteral("owner"), QStringLiteral("alice")}}}};
    QVariantMap refreshedHint{reviewedHint};
    refreshedHint.insert(QStringLiteral("revision"), QStringLiteral("93"));
    bool hintsMatch{false};
    QVERIFY(QMetaObject::invokeMethod(window, "quickSelectHintsMatch", Q_RETURN_ARG(bool, hintsMatch),
                                      Q_ARG(QVariant, reviewedHint), Q_ARG(QVariant, refreshedHint)));
    QVERIFY(hintsMatch);
    refreshedHint.insert(QStringLiteral("captures"), QVariantMap{{QStringLiteral("owner"), QStringLiteral("mallory")}});
    QVERIFY(QMetaObject::invokeMethod(window, "quickSelectHintsMatch", Q_RETURN_ARG(bool, hintsMatch),
                                      Q_ARG(QVariant, reviewedHint), Q_ARG(QVariant, refreshedHint)));
    QVERIFY(!hintsMatch);
}

void WindowManagerTest::quickSelectHintLabels()
{
    Windows fixture;
    auto *window = fixture.open();
    QVERIFY(window);
    const auto hint = [window](int index, int count, const QString &alphabet) {
        QString result;
        const bool invoked = QMetaObject::invokeMethod(window, "quickSelectHint", Q_RETURN_ARG(QString, result), Q_ARG(int, index), Q_ARG(int, count), Q_ARG(QString, alphabet));
        return invoked ? result : QStringLiteral("<invoke-failed>");
    };
    QCOMPARE(hint(0, 2, QStringLiteral("ab")), QStringLiteral("a"));
    QCOMPARE(hint(1, 2, QStringLiteral("ab")), QStringLiteral("b"));
    QCOMPARE(hint(0, 3, QStringLiteral("ab")), QStringLiteral("aa"));
    QCOMPARE(hint(1, 3, QStringLiteral("ab")), QStringLiteral("ab"));
    QCOMPARE(hint(2, 3, QStringLiteral("ab")), QStringLiteral("ba"));
    QCOMPARE(hint(4, 5, QStringLiteral("abc")), QStringLiteral("bb"));
    QCOMPARE(hint(5, 5, QStringLiteral("abc")), QString{});
}

void WindowManagerTest::quickSelectUppercaseHints()
{
    Windows fixture;
    auto *window = fixture.open();
    QVERIFY(window);
    const QVariantList entries{
        QVariantMap{{QStringLiteral("hint"), QStringLiteral("a")}},
        QVariantMap{{QStringLiteral("hint"), QStringLiteral("bb")}},
        QVariantMap{{QStringLiteral("hint"), QStringLiteral("c1")}},
        QVariantMap{{QStringLiteral("hint"), QStringLiteral("D")}}
    };
    const auto targetIndex = [window](const QVariantList &candidates, const QString &typed) {
        int result = -1;
        const bool invoked = QMetaObject::invokeMethod(window, "quickSelectUppercaseTargetIndex", Q_RETURN_ARG(int, result),
                                                       Q_ARG(QVariant, QVariant::fromValue(candidates)), Q_ARG(QString, typed));
        return invoked ? result : -2;
    };

    QCOMPARE(targetIndex(entries, QStringLiteral("A")), 0);
    QCOMPARE(targetIndex(entries, QStringLiteral("BB")), 1);
    QCOMPARE(targetIndex(entries, QStringLiteral("C1")), 2);
    QCOMPARE(targetIndex(entries, QStringLiteral("A1")), -1);
    QCOMPARE(targetIndex(entries, QStringLiteral("B")), -1);
    QCOMPARE(targetIndex(entries, QStringLiteral("bB")), -1);
    QCOMPARE(targetIndex(entries, QStringLiteral("a")), -1);
    QCOMPARE(targetIndex(entries, QStringLiteral("D")), -1);

    const QVariantList caseAmbiguousEntries{
        QVariantMap{{QStringLiteral("hint"), QStringLiteral("a")}},
        QVariantMap{{QStringLiteral("hint"), QStringLiteral("A")}}
    };
    QCOMPARE(targetIndex(caseAmbiguousEntries, QStringLiteral("A")), -1);
}

void WindowManagerTest::quickSelectTargetKindFilters()
{
    Windows fixture;
    auto *window = fixture.open();
    QVERIFY(window);
    const auto options = window->property("quickSelectKindOptions").toList();
    QStringList kinds;
    for (const auto &option : options)
        kinds.append(option.toMap().value(QStringLiteral("value")).toString());
    QCOMPARE(kinds, (QStringList{QStringLiteral("all"), QStringLiteral("url"), QStringLiteral("path"), QStringLiteral("path-line"),
                                QStringLiteral("ip"), QStringLiteral("number"), QStringLiteral("hash"), QStringLiteral("word"), QStringLiteral("custom")}));

    const QVariantMap urlEntry{{QStringLiteral("kind"), QStringLiteral("url")}};
    const QVariantMap numberEntry{{QStringLiteral("kind"), QStringLiteral("number")}};
    const auto matchesKind = [window](const QVariantMap &entry, const QString &kind) {
        bool result = false;
        const bool invoked = QMetaObject::invokeMethod(window, "quickSelectKindMatches", Q_RETURN_ARG(bool, result),
                                                       Q_ARG(QVariant, QVariant::fromValue(entry)), Q_ARG(QString, kind));
        return invoked && result;
    };
    QVERIFY(matchesKind(urlEntry, QStringLiteral("all")));
    QVERIFY(matchesKind(urlEntry, QStringLiteral("url")));
    QVERIFY(matchesKind(numberEntry, QStringLiteral("number")));
    QVERIFY(!matchesKind(numberEntry, QStringLiteral("url")));
}

void WindowManagerTest::quickSelectFileReferenceParsing()
{
    const auto msvc = parseQuickSelectFileReference(QStringLiteral("C:/Build Output/source file.cpp(23,7)"));
    QCOMPARE(msvc.path, QStringLiteral("C:/Build Output/source file.cpp"));
    QCOMPARE(msvc.line, 23);
    QCOMPARE(msvc.column, 7);

    const auto relative = parseQuickSelectFileReference(QStringLiteral("src/Feature Module/test file.cpp(5)"));
    QCOMPARE(relative.path, QStringLiteral("src/Feature Module/test file.cpp"));
    QCOMPARE(relative.line, 5);
    QCOMPARE(relative.column, 0);

    const auto dotNet = parseQuickSelectFileReference(QStringLiteral("/tmp/My Project/Program.cs :line 41"));
    QCOMPARE(dotNet.path, QStringLiteral("/tmp/My Project/Program.cs"));
    QCOMPARE(dotNet.line, 41);
    QCOMPARE(dotNet.column, 0);

    const auto python = parseQuickSelectFileReference(QStringLiteral("File '/tmp/My Project/app.py', line 31"));
    QCOMPARE(python.path, QStringLiteral("/tmp/My Project/app.py"));
    QCOMPARE(python.line, 31);
    QCOMPARE(python.column, 0);

    const auto colon = parseQuickSelectFileReference(QStringLiteral("src/main.cpp:11:4"));
    QCOMPARE(colon.path, QStringLiteral("src/main.cpp"));
    QCOMPARE(colon.line, 11);
    QCOMPARE(colon.column, 4);
}

void WindowManagerTest::quickSelectActionsAndTemplateValidation()
{
    const auto matcherCommand{parseQuickSelectMatcherCommand(QStringLiteral("python3 \"/tmp/matcher with spaces.py\" --kind issue"))};
    QVERIFY(matcherCommand.valid);
    QCOMPARE(matcherCommand.program, QStringLiteral("python3"));
    QCOMPARE(matcherCommand.arguments,
             QStringList({QStringLiteral("/tmp/matcher with spaces.py"), QStringLiteral("--kind"), QStringLiteral("issue")}));
    QVERIFY(!parseQuickSelectMatcherCommand(QString{}).valid);
    QVERIFY(!parseQuickSelectMatcherCommand(QStringLiteral("python3") + QChar::Null).valid);

    const QString urlTemplate{QStringLiteral("https://search.example.test/find?q={{target}}")};
    QCOMPARE(validateQuickSelectUrlTemplate(urlTemplate), QuickSelectUrlTemplateError::None);

    const QUrl url{resolveQuickSelectUrlTemplate(urlTemplate, QStringLiteral("a b/c?d&x=é%"))};
    QCOMPARE(url.toString(QUrl::FullyEncoded), QStringLiteral("https://search.example.test/find?q=a%20b%2Fc%3Fd%26x%3D%C3%A9%25"));
    QVERIFY(!resolveQuickSelectUrlTemplate(urlTemplate, {}).isValid());
    QVERIFY(!resolveQuickSelectUrlTemplate(urlTemplate, QString(4097, QLatin1Char('x'))).isValid());
    QVERIFY(!resolveQuickSelectUrlTemplate(urlTemplate, QStringLiteral("bad") + QChar::Null + QStringLiteral("target")).isValid());
    const QVariantMap captures{{QStringLiteral("owner"), QStringLiteral("alice & bob")}, {QStringLiteral("issue"), QStringLiteral("BUG-27")}};
    const QString captureUrlTemplate{QStringLiteral("https://issues.example.test/{{group:owner}}/{{target}}?id={{group:issue}}")};
    QCOMPARE(validateQuickSelectUrlTemplate(captureUrlTemplate), QuickSelectUrlTemplateError::None);
    QCOMPARE(resolveQuickSelectUrlTemplate(captureUrlTemplate, QStringLiteral("BUG-27"), captures).toString(QUrl::FullyEncoded),
             QStringLiteral("https://issues.example.test/alice%20%26%20bob/BUG-27?id=BUG-27"));
    QVERIFY(!resolveQuickSelectUrlTemplate(QStringLiteral("https://issues.example.test/{{target}}/{{group:missing}}"),
                                           QStringLiteral("BUG-27"), captures).isValid());
    QCOMPARE(validateQuickSelectUrlTemplate(QStringLiteral("https://{{group:owner}}.example.test/{{target}}")), QuickSelectUrlTemplateError::TargetInHost);
    QCOMPARE(validateQuickSelectUrlTemplate(QStringLiteral("https://issues.example.test/{{group:bad-name}}/{{target}}")),
             QuickSelectUrlTemplateError::InvalidPlaceholder);

    QCOMPARE(validateQuickSelectUrlTemplate(QStringLiteral("https://search.example.test/?q=none")), QuickSelectUrlTemplateError::MissingTarget);
    QCOMPARE(validateQuickSelectUrlTemplate(QStringLiteral("https://search.example.test/?a={{target}}&b={{target}}")),
             QuickSelectUrlTemplateError::MultipleTargets);
    QCOMPARE(validateQuickSelectUrlTemplate(QStringLiteral("javascript:alert({{target}}")), QuickSelectUrlTemplateError::InvalidUrl);
    QCOMPARE(validateQuickSelectUrlTemplate(QStringLiteral("ftp://search.example.test/?q={{target}}")), QuickSelectUrlTemplateError::UnsupportedScheme);
    QCOMPARE(validateQuickSelectUrlTemplate(QStringLiteral("https://user:pass@search.example.test/?q={{target}}")),
             QuickSelectUrlTemplateError::Credentials);
    QCOMPARE(validateQuickSelectUrlTemplate(QStringLiteral("https://@search.example.test/?q={{target}}")), QuickSelectUrlTemplateError::Credentials);
    QCOMPARE(validateQuickSelectUrlTemplate(QStringLiteral("https://{{target}}.search.example.test/")), QuickSelectUrlTemplateError::TargetInHost);
    QCOMPARE(validateQuickSelectUrlTemplate(QStringLiteral("https://my-kwing-target.example.test/?q={{target}}")), QuickSelectUrlTemplateError::None);

    const auto actions{parseQuickSelectActions(QStringLiteral(
        "Issue tracker = https://issues.example.test/browse/{{target}}\nWeb search = https://search.example.test/?q={{target}}\nOpen in editor = command:code --goto \"{{target}}\""))};
    QCOMPARE(actions.error, QuickSelectActionsError::None);
    QCOMPARE(actions.actions.size(), 3);
    QCOMPARE(actions.actions.at(0).name, QStringLiteral("Issue tracker"));
    QCOMPARE(actions.actions.at(1).urlTemplate, QStringLiteral("https://search.example.test/?q={{target}}"));
    QCOMPARE(actions.actions.at(2).kind, QStringLiteral("command"));
    QCOMPARE(actions.actions.at(2).program, QStringLiteral("code"));
    QCOMPARE(actions.actions.at(2).arguments, QStringList({QStringLiteral("--goto"), QStringLiteral("{{target}}")}));
    const auto command{resolveQuickSelectCommand(actions.actions.at(2).program, actions.actions.at(2).arguments, QStringLiteral("src/a file.cpp:11"))};
    QVERIFY(command.valid);
    QCOMPARE(command.program, QStringLiteral("code"));
    QCOMPARE(command.arguments, QStringList({QStringLiteral("--goto"), QStringLiteral("src/a file.cpp:11")}));
    const auto captureActions{parseQuickSelectActions(QStringLiteral(
        "Owner issue = command:issue-tool show {{target}} --owner {{group:owner}} --id {{group:issue}}\n"
        "Owner URL = https://issues.example.test/{{target}}?owner={{group:owner}}\n"
        "Custom handler = handler:python3 -u \"/home/user/handle targets.py\" --format json"))};
    QCOMPARE(captureActions.error, QuickSelectActionsError::None);
    QCOMPARE(captureActions.actions.size(), 3);
    QCOMPARE(captureActions.actions.at(2).kind, QStringLiteral("handler"));
    QCOMPARE(captureActions.actions.at(2).program, QStringLiteral("python3"));
    QCOMPARE(captureActions.actions.at(2).arguments,
             QStringList({QStringLiteral("-u"), QStringLiteral("/home/user/handle targets.py"), QStringLiteral("--format"), QStringLiteral("json")}));
    const auto captureCommand{resolveQuickSelectCommand(captureActions.actions.first().program,
                                                        captureActions.actions.first().arguments,
                                                        QStringLiteral("BUG-27"),
                                                        captures)};
    QVERIFY(captureCommand.valid);
    QCOMPARE(captureCommand.arguments,
             QStringList({QStringLiteral("show"), QStringLiteral("BUG-27"), QStringLiteral("--owner"), QStringLiteral("alice & bob"),
                          QStringLiteral("--id"), QStringLiteral("BUG-27")}));
    QVERIFY(!resolveQuickSelectCommand(QStringLiteral("issue-tool"),
                                       {QStringLiteral("show"), QStringLiteral("{{target}}"), QStringLiteral("--owner"), QStringLiteral("{{group:missing}}")},
                                       QStringLiteral("BUG-27"), captures)
                 .valid);
    QVERIFY(!resolveQuickSelectCommand(QStringLiteral("issue-tool"),
                                       {QStringLiteral("show"), QStringLiteral("{{target}}"), QStringLiteral("--owner"), QStringLiteral("{{group:owner}}")},
                                       QStringLiteral("BUG-27"), QVariantMap{{QStringLiteral("owner"), QString(9000, QLatin1Char('x'))}})
                 .valid);
    const QVariantList handlerEntries{
        QVariantMap{{QStringLiteral("text"), QStringLiteral("BUG-28")}, {QStringLiteral("kind"), QStringLiteral("custom")},
                    {QStringLiteral("startRow"), 5}, {QStringLiteral("startColumn"), 8},
                    {QStringLiteral("endRow"), 5}, {QStringLiteral("endColumn"), 13},
                    {QStringLiteral("captures"), QVariantMap{{QStringLiteral("owner"), QStringLiteral("bob")}}},
                    {QStringLiteral("url"), QUrl(QStringLiteral("https://issues.example.test/BUG-28"))}},
        QVariantMap{{QStringLiteral("text"), QStringLiteral("BUG-27")}, {QStringLiteral("kind"), QStringLiteral("custom")},
                    {QStringLiteral("startRow"), 4}, {QStringLiteral("startColumn"), 8},
                    {QStringLiteral("endRow"), 4}, {QStringLiteral("endColumn"), 13},
                    {QStringLiteral("captures"), captures}, {QStringLiteral("revision"), QStringLiteral("77")},
                    {QStringLiteral("patternIndex"), 2},
                    {QStringLiteral("metadata"), QVariantMap{{QStringLiteral("ownerId"), 42}, {QStringLiteral("source"), QStringLiteral("custom matcher")}}}}
    };
    const QJsonDocument handlerDocument{QJsonDocument::fromJson(quickSelectHandlerPayload(handlerEntries))};
    QVERIFY(handlerDocument.isObject());
    QCOMPARE(handlerDocument.object().value(QStringLiteral("version")).toInt(), 1);
    const QJsonArray handlerMatches = handlerDocument.object().value(QStringLiteral("matches")).toArray();
    QCOMPARE(handlerMatches.size(), 2);
    const QJsonObject handlerMatch{handlerMatches.first().toObject()};
    QCOMPARE(handlerMatch.value(QStringLiteral("text")).toString(), QStringLiteral("BUG-27"));
    QCOMPARE(handlerMatch.value(QStringLiteral("start")).toObject().value(QStringLiteral("row")).toInt(), 4);
    QCOMPARE(handlerMatch.value(QStringLiteral("patternIndex")).toInt(), 2);
    QCOMPARE(handlerMatch.value(QStringLiteral("captures")).toObject().value(QStringLiteral("owner")).toString(), QStringLiteral("alice & bob"));
    QCOMPARE(handlerMatch.value(QStringLiteral("metadata")).toObject().value(QStringLiteral("ownerId")).toInt(), 42);
    QCOMPARE(handlerMatch.value(QStringLiteral("metadata")).toObject().value(QStringLiteral("source")).toString(), QStringLiteral("custom matcher"));
    QVERIFY(!handlerMatch.contains(QStringLiteral("revision")));
    QCOMPARE(handlerMatches.at(1).toObject().value(QStringLiteral("url")).toString(), QStringLiteral("https://issues.example.test/BUG-28"));
    QVariantList tooManyHandlerEntries;
    for (int index{0}; index < 65; ++index) {
        tooManyHandlerEntries.append(handlerEntries.first());
    }
    QVERIFY(quickSelectHandlerPayload(tooManyHandlerEntries).isEmpty());
    QVariantList oversizedHandlerEntries;
    for (int index{0}; index < 64; ++index) {
        oversizedHandlerEntries.append(QVariantMap{{QStringLiteral("text"), QString(8192, QLatin1Char('x'))},
                                                   {QStringLiteral("kind"), QStringLiteral("word")},
                                                   {QStringLiteral("startRow"), index}, {QStringLiteral("startColumn"), 0},
                                                   {QStringLiteral("endRow"), index}, {QStringLiteral("endColumn"), 8191}});
    }
    QVERIFY(quickSelectHandlerPayload(oversizedHandlerEntries).isEmpty());
    QVariantList bidiHandlerEntries{handlerEntries.last()};
    const QString bidiTarget{QStringLiteral("BUG-") + QChar{ushort{0x202e}} + QStringLiteral("27")};
    QVariantMap bidiEntry{bidiHandlerEntries.first().toMap()};
    bidiEntry.insert(QStringLiteral("text"), bidiTarget);
    bidiHandlerEntries[0] = bidiEntry;
    const QByteArray bidiPayload{quickSelectHandlerPayload(bidiHandlerEntries)};
    QVERIFY(bidiPayload.contains("\\u202e"));
    QCOMPARE(QJsonDocument::fromJson(bidiPayload).object().value(QStringLiteral("matches")).toArray().first().toObject()
                 .value(QStringLiteral("text")).toString(), bidiTarget);
    QCOMPARE(parseQuickSelectActions(QStringLiteral("Custom handler = handler:python3 --pattern {{target}}\n")).error,
             QuickSelectActionsError::InvalidHandler);
    const auto windowsLineEndings{parseQuickSelectActions(QStringLiteral(
        "Search = https://search.example.test/?q={{target}}\r\nIssues = https://issues.example.test/{{target}}\r\n"))};
    QCOMPARE(windowsLineEndings.error, QuickSelectActionsError::None);
    QCOMPARE(windowsLineEndings.actions.size(), 2);
    const auto clipboardActions{parseQuickSelectActions(QStringLiteral(
        "Primary = clipboard:primary\nSystem = clipboard:standard\nBuild label = buffer:build-label"))};
    QCOMPARE(clipboardActions.error, QuickSelectActionsError::None);
    QCOMPARE(clipboardActions.actions.at(0).kind, QStringLiteral("primary"));
    QCOMPARE(clipboardActions.actions.at(1).kind, QStringLiteral("clipboard"));
    QCOMPARE(clipboardActions.actions.at(2).kind, QStringLiteral("buffer"));
    QCOMPARE(clipboardActions.actions.at(2).bufferName, QStringLiteral("build-label"));
    QCOMPARE(parseQuickSelectActions(QStringLiteral("Invalid buffer = buffer:bad/name")).error,
             QuickSelectActionsError::InvalidBufferName);
    QCOMPARE(parseQuickSelectActions(QStringLiteral("Search = https://search.example.test/?q={{target}}\nsearch = https://other.example/?q={{target}}")).error,
             QuickSelectActionsError::DuplicateName);
    QCOMPARE(parseQuickSelectActions(QStringLiteral("-invalid = https://search.example.test/?q={{target}}\n")).error,
             QuickSelectActionsError::InvalidName);
    QCOMPARE(parseQuickSelectActions(QStringLiteral("Invalid action line")).error, QuickSelectActionsError::InvalidLine);
    QCOMPARE(parseQuickSelectActions(QStringLiteral("Search = javascript:alert({{target}}\n")).error,
             QuickSelectActionsError::InvalidTemplate);
    QCOMPARE(parseQuickSelectActions(QStringLiteral("Editor = command:{{target}} --open\n")).error,
             QuickSelectActionsError::InvalidCommand);
    QCOMPARE(parseQuickSelectActions(QStringLiteral("Editor = command:code --open\n")).error,
             QuickSelectActionsError::InvalidCommand);
    QString tooManyActions;
    for (int index{0}; index < 17; ++index) {
        if (index > 0) {
            tooManyActions.append(QLatin1Char('\n'));
        }
        tooManyActions.append(QStringLiteral("Action %1 = https://search.example.test/?q={{target}}").arg(index));
    }
    QCOMPARE(parseQuickSelectActions(tooManyActions).error, QuickSelectActionsError::TooManyActions);
}

void WindowManagerTest::quickSelectNamedBuffers()
{
    Windows fixture;
    auto *window = fixture.open();
    QVERIFY(window);
    auto *desktop = qobject_cast<DesktopIntegration *>(window->property("desktopIntegration").value<QObject *>());
    QVERIFY(desktop);

    QSignalSpy changed(desktop, &DesktopIntegration::quickSelectBuffersChanged);
    QVERIFY(desktop->storeQuickSelectBuffer(QStringLiteral("build-label"), QStringLiteral("release candidate")));
    QCOMPARE(desktop->quickSelectBuffer(QStringLiteral("build-label")), QStringLiteral("release candidate"));
    QCOMPARE(desktop->quickSelectBufferNames(), QStringList{QStringLiteral("build-label")});
    QVERIFY(desktop->storeQuickSelectBuffer(QStringLiteral("build-label"), QStringLiteral("stable")));
    QCOMPARE(desktop->quickSelectBuffer(QStringLiteral("build-label")), QStringLiteral("stable"));
    QCOMPARE(changed.size(), 2);

    for (int index{0}; index < 15; ++index) {
        QVERIFY(desktop->storeQuickSelectBuffer(QStringLiteral("buffer-%1").arg(index), QStringLiteral("value")));
    }
    QVERIFY(!desktop->storeQuickSelectBuffer(QStringLiteral("overflow"), QStringLiteral("value")));
    QVERIFY(!desktop->storeQuickSelectBuffer(QStringLiteral("bad/name"), QStringLiteral("value")));
    QVERIFY(!desktop->storeQuickSelectBuffer(QStringLiteral("large"), QString(32769, QLatin1Char('x'))));
    QCOMPARE(desktop->quickSelectBufferNames().size(), 16);

    desktop->clearQuickSelectBuffers();
    QVERIFY(desktop->quickSelectBufferNames().isEmpty());
    QVERIFY(desktop->quickSelectBuffer(QStringLiteral("build-label")).isEmpty());

    const QString largestBuffer(32768, QLatin1Char('x'));
    for (int index{0}; index < 8; ++index) {
        QVERIFY(desktop->storeQuickSelectBuffer(QStringLiteral("large-%1").arg(index), largestBuffer));
    }
    QVERIFY(!desktop->storeQuickSelectBuffer(QStringLiteral("over-byte-limit"), QStringLiteral("x")));

    desktop->clearQuickSelectBuffers();
    QVERIFY(desktop->storeQuickSelectBuffer(QStringLiteral("private-check"), QStringLiteral("temporary")));
    auto *model = fixture.manager.sessions(window);
    QVERIFY(model);
    QVERIFY(model->currentSession());
    model->currentSession()->setPrivatePane(true);
    QVERIFY(desktop->quickSelectBufferNames().isEmpty());
}

void WindowManagerTest::quickSelectMultiActionSummary()
{
    Windows fixture;
    auto *window = fixture.open();
    QVERIFY(window);

    const QVariantMap commandAction{
        {QStringLiteral("kind"), QStringLiteral("command")},
        {QStringLiteral("program"), QStringLiteral("git")},
        {QStringLiteral("arguments"), QVariantList{QStringLiteral("show"), QStringLiteral("two words; $(still data)")}}
    };
    QString summary;
    QVERIFY(QMetaObject::invokeMethod(window, "quickSelectActionSummary", Q_RETURN_ARG(QString, summary),
                                      Q_ARG(QVariant, QVariant::fromValue(commandAction))));
    QVERIFY(summary.contains(QStringLiteral("Run without a shell")));
    QVERIFY(summary.contains(QStringLiteral("[\"git\",\"show\",\"two words; $(still data)\"]")));

    const QVariantMap matchEntry{{QStringLiteral("text"), QStringLiteral("BUG-27")},
                                 {QStringLiteral("captures"), QVariantMap{{QStringLiteral("owner"), QStringLiteral("alice & bob")}}}};
    const QVariantMap captureAction{{QStringLiteral("name"), QStringLiteral("Issue owner")},
                                    {QStringLiteral("kind"), QStringLiteral("command")},
                                    {QStringLiteral("configuration"), QStringLiteral("command:issue-tool show {{target}} --owner {{group:owner}}")},
                                    {QStringLiteral("program"), QStringLiteral("issue-tool")},
                                    {QStringLiteral("arguments"), QStringList{QStringLiteral("show"), QStringLiteral("{{target}}"), QStringLiteral("--owner"),
                                                                                QStringLiteral("{{group:owner}}")}}};
    QVariant resolvedAction;
    QVERIFY(QMetaObject::invokeMethod(window, "resolveQuickSelectAction", Q_RETURN_ARG(QVariant, resolvedAction),
                                      Q_ARG(QVariant, QVariant::fromValue(matchEntry)), Q_ARG(QVariant, QVariant::fromValue(captureAction)),
                                      Q_ARG(QVariant, QVariant::fromValue(QVariantList{QVariant::fromValue(matchEntry)}))));
    const QVariantMap resolved{resolvedAction.toMap()};
    QCOMPARE(resolved.value(QStringLiteral("arguments")).toStringList(),
             QStringList({QStringLiteral("show"), QStringLiteral("BUG-27"), QStringLiteral("--owner"), QStringLiteral("alice & bob")}));

    const QVariantMap handlerEntry{{QStringLiteral("text"), QStringLiteral("BUG-27")}, {QStringLiteral("kind"), QStringLiteral("custom")},
                                   {QStringLiteral("startRow"), 3}, {QStringLiteral("startColumn"), 4},
                                   {QStringLiteral("endRow"), 3}, {QStringLiteral("endColumn"), 9},
                                   {QStringLiteral("captures"), QVariantMap{{QStringLiteral("owner"), QStringLiteral("alice")}}}};
    const QVariantMap handlerAction{{QStringLiteral("name"), QStringLiteral("Custom handler")},
                                    {QStringLiteral("kind"), QStringLiteral("handler")},
                                    {QStringLiteral("configuration"), QStringLiteral("handler:target-tool --format=json")},
                                    {QStringLiteral("program"), QStringLiteral("target-tool")},
                                    {QStringLiteral("arguments"), QStringList{QStringLiteral("--format=json")}}};
    QVERIFY(QMetaObject::invokeMethod(window, "resolveQuickSelectAction", Q_RETURN_ARG(QVariant, resolvedAction),
                                      Q_ARG(QVariant, QVariant::fromValue(handlerEntry)), Q_ARG(QVariant, QVariant::fromValue(handlerAction)),
                                      Q_ARG(QVariant, QVariant::fromValue(QVariantList{QVariant::fromValue(handlerEntry)}))));
    const QVariantMap resolvedHandler{resolvedAction.toMap()};
    QVERIFY(!resolvedHandler.value(QStringLiteral("handlerPayload")).toString().isEmpty());
    const QJsonDocument resolvedHandlerPayload{QJsonDocument::fromJson(resolvedHandler.value(QStringLiteral("handlerPayload")).toString().toUtf8())};
    QCOMPARE(resolvedHandlerPayload.object().value(QStringLiteral("matches")).toArray().first().toObject().value(QStringLiteral("text")).toString(),
             QStringLiteral("BUG-27"));
    QVERIFY(QMetaObject::invokeMethod(window, "quickSelectActionSummary", Q_RETURN_ARG(QString, summary),
                                      Q_ARG(QVariant, QVariant::fromValue(resolvedHandler))));
    QVERIFY(summary.contains(QStringLiteral("Send reviewed target JSON")));

    const QVariantMap bufferAction{
        {QStringLiteral("kind"), QStringLiteral("buffer")},
        {QStringLiteral("bufferName"), QStringLiteral("build-label")}
    };
    QVERIFY(QMetaObject::invokeMethod(window, "quickSelectActionSummary", Q_RETURN_ARG(QString, summary),
                                      Q_ARG(QVariant, QVariant::fromValue(bufferAction))));
    QVERIFY(summary.contains(QStringLiteral("Save to named buffer")));
    QVERIFY(summary.contains(QStringLiteral("build-label")));
}

void WindowManagerTest::quickSelectHintOffsets()
{
    Windows fixture;
    auto *window = fixture.open();
    QVERIFY(window);
    const auto hint = [window](int index, int count, const QString &alphabet, int offset) {
        QString result;
        const bool invoked = QMetaObject::invokeMethod(window, "quickSelectHintWithOffset", Q_RETURN_ARG(QString, result), Q_ARG(int, index),
                                                       Q_ARG(int, count), Q_ARG(QString, alphabet), Q_ARG(int, offset));
        return invoked ? result : QStringLiteral("<invoke-failed>");
    };
    QCOMPARE(hint(0, 2, QStringLiteral("abc"), 0), QStringLiteral("a"));
    QCOMPARE(hint(0, 2, QStringLiteral("abc"), 1), QStringLiteral("b"));
    QCOMPARE(hint(1, 2, QStringLiteral("abc"), 1), QStringLiteral("c"));
    QCOMPARE(hint(0, 3, QStringLiteral("ab"), 1), QStringLiteral("ab"));
    QCOMPARE(hint(1, 3, QStringLiteral("ab"), 1), QStringLiteral("ba"));
    QCOMPARE(hint(2, 3, QStringLiteral("ab"), 1), QStringLiteral("bb"));
    QCOMPARE(hint(0, 2, QStringLiteral("abc"), -1), QStringLiteral("a"));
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

    QVERIFY(!fixture.manager.restoreWorkspaceSet(name, currentRevision + QStringLiteral("stale"), false,
                                                  replacedReview.value(QStringLiteral("muxReviewRevision")).toString()));
    firstModel->currentSession()->setPrivatePane(true);
    QVERIFY(!fixture.manager.saveWorkspaceSet(QStringLiteral("Private panes must not be saved"), {}));
    firstModel->currentSession()->setPrivatePane(false);

    QVERIFY(fixture.manager.restoreWorkspaceSet(name, currentRevision, false,
                                                 replacedReview.value(QStringLiteral("muxReviewRevision")).toString()));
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

void WindowManagerTest::workspaceSetStaleMultiplexerReview()
{
    Windows fixture;
    QVERIFY(fixture.open());
    QVERIFY(fixture.open());
    const auto name = QStringLiteral("Stale multiplexer targets across windows");
    QVERIFY(fixture.manager.saveWorkspaceSet(name, {}));

    const auto filename = QStringLiteral("set-%1.json").arg(QString::fromLatin1(
        QCryptographicHash::hash(name.toUtf8(), QCryptographicHash::Sha256).toHex()));
    const auto path = QDir(QStandardPaths::writableLocation(QStandardPaths::AppDataLocation))
                          .filePath(QStringLiteral("workspace-sets/") + filename);
    QFile file(path);
    QVERIFY(file.open(QIODevice::ReadOnly));
    auto set = QJsonDocument::fromJson(file.readAll()).object();
    file.close();
    auto windows = set.value(QStringLiteral("windows")).toArray();
    QCOMPARE(windows.size(), 2);
    const auto missingTmux = QStringLiteral("kwing-stale-tmux-") + QUuid::createUuid().toString(QUuid::Id128);
    const auto missingZellij = QStringLiteral("kwing-stale-zellij-") + QUuid::createUuid().toString(QUuid::Id128);
    const QStringList providers{QStringLiteral("tmux"), QStringLiteral("zellij")};
    const QStringList sessions{missingTmux, missingZellij};
    for (qsizetype index = 0; index < windows.size(); ++index) {
        auto entry = windows.at(index).toObject();
        auto layout = entry.value(QStringLiteral("layout")).toObject();
        auto tabs = layout.value(QStringLiteral("tabs")).toArray();
        auto tab = tabs.first().toObject();
        auto tree = tab.value(QStringLiteral("tree")).toObject();
        tree.insert(QStringLiteral("context"), providers.at(index));
        tree.insert(QStringLiteral("muxSession"), sessions.at(index));
        tab.insert(QStringLiteral("tree"), tree);
        tabs.replace(0, tab);
        layout.insert(QStringLiteral("tabs"), tabs);
        entry.insert(QStringLiteral("layout"), layout);
        windows.replace(index, entry);
    }
    set.insert(QStringLiteral("windows"), windows);
    QVERIFY(file.open(QIODevice::WriteOnly | QIODevice::Truncate));
    const auto bytes = QJsonDocument(set).toJson(QJsonDocument::Compact);
    QCOMPARE(file.write(bytes), bytes.size());
    file.close();

    const auto review = fixture.manager.reviewWorkspaceSet(name);
    QVERIFY(review.value(QStringLiteral("valid")).toBool());
    QVERIFY(review.value(QStringLiteral("needsReplacement")).toBool());
    const auto missing = review.value(QStringLiteral("missingMuxTargets")).toList();
    QCOMPARE(missing.size(), 2);
    for (qsizetype index = 0; index < missing.size(); ++index) {
        const auto target = missing.at(index).toMap();
        QCOMPARE(target.value(QStringLiteral("window")).toInt(), static_cast<int>(index) + 1);
        QCOMPARE(target.value(QStringLiteral("provider")).toString(), providers.at(index));
        QCOMPARE(target.value(QStringLiteral("session")).toString(), sessions.at(index));
        const auto windowReview = review.value(QStringLiteral("windows")).toList().at(index).toMap();
        const auto pane = windowReview.value(QStringLiteral("review")).toMap().value(QStringLiteral("panes")).toList().constFirst().toMap();
        QVERIFY(pane.value(QStringLiteral("issue")).toString().contains(QStringLiteral("unavailable")));
    }

    const auto revision = review.value(QStringLiteral("revision")).toString();
    const auto muxReviewRevision = review.value(QStringLiteral("muxReviewRevision")).toString();
    QCOMPARE(muxReviewRevision.size(), 64);
    QVERIFY(!fixture.manager.restoreWorkspaceSet(name, revision, true, muxReviewRevision + QStringLiteral("stale")));
    QCOMPARE(fixture.manager.count(), 2);
    QVERIFY(!fixture.manager.restoreWorkspaceSet(name, revision, false, muxReviewRevision));
    QCOMPARE(fixture.manager.count(), 2);
    QVERIFY(fixture.manager.restoreWorkspaceSet(name, revision, true, muxReviewRevision));
    QCOMPARE(fixture.manager.count(), 4);
    const auto finalReview = fixture.manager.reviewWorkspaceSet(name);
    QVERIFY(fixture.manager.removeWorkspaceSet(name, finalReview.value(QStringLiteral("revision")).toString()));
}

void WindowManagerTest::quickTerminalShortcutPortal()
{
#if !defined(Q_OS_LINUX)
    QSKIP("The XDG shortcut portal is a Linux desktop integration.");
#else
    auto bus = QDBusConnection::sessionBus();
    if (!bus.isConnected() || !bus.registerService(QStringLiteral("org.freedesktop.portal.Desktop")))
        QSKIP("A private D-Bus session without a running desktop portal is required.");
    const auto cleanup = qScopeGuard([&bus] {
        bus.unregisterObject(QStringLiteral("/org/freedesktop/portal/desktop"));
        bus.unregisterService(QStringLiteral("org.freedesktop.portal.Desktop"));
    });
    Q_UNUSED(cleanup)

    FakeGlobalShortcutPortal fake;
    QVERIFY(bus.registerObject(QStringLiteral("/org/freedesktop/portal/desktop"), &fake,
                               QDBusConnection::ExportAllSlots | QDBusConnection::ExportAllProperties));
    {
        QuickTerminalShortcutPortal portal(QStringLiteral("Summon Quick Terminal"));
        QSignalSpy activated(&portal, &QuickTerminalShortcutPortal::activated);
        QTRY_VERIFY_WITH_TIMEOUT(portal.supported(), 3000);
        QTRY_COMPARE_WITH_TIMEOUT(portal.triggerDescription(), QStringLiteral("F12"), 3000);
        QVERIFY(fake.receivedBinding());

        fake.activateShortcut();
        QTRY_COMPARE_WITH_TIMEOUT(activated.count(), 1, 3000);
        QVERIFY(portal.configure());
        QTRY_COMPARE_WITH_TIMEOUT(fake.configureCalls(), 1, 3000);
    }

    fake.setVersion(1);
    {
        QuickTerminalShortcutPortal portal(QStringLiteral("Summon Quick Terminal"));
        QTRY_VERIFY_WITH_TIMEOUT(portal.supported(), 3000);
        QTRY_COMPARE_WITH_TIMEOUT(portal.triggerDescription(), QStringLiteral("F12"), 3000);
        const auto bindings = fake.bindCalls();
        QVERIFY(portal.configure());
        QTRY_COMPARE_WITH_TIMEOUT(fake.bindCalls(), bindings + 1, 3000);
        QCOMPARE(fake.configureCalls(), 1);
    }
#endif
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
    QVERIFY(fixture.manager.restoreWorkspaceSet(importedName, importedReview.value(QStringLiteral("revision")).toString(), false,
                                                 importedReview.value(QStringLiteral("muxReviewRevision")).toString()));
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
    QTest::keyClick(visibleWindow, Qt::Key_P, Qt::ControlModifier | Qt::ShiftModifier);
    auto *actionPicker = visibleWindow->findChild<QObject *>(QStringLiteral("actionPicker"));
    QTRY_VERIFY(actionPicker && actionPicker->property("opened").toBool());
    QTest::keyClick(visibleWindow, Qt::Key_Escape);
    QTRY_VERIFY(!actionPicker->property("opened").toBool());
    QTRY_VERIFY(visibleWindow->property("terminalActionsEnabled").toBool());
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

    QVERIFY(firstModel->setTabGroup(firstModel->currentTab(), QStringLiteral("Build")));
    QVERIFY(firstModel->toggleTabGroup(QStringLiteral("Build")));
    firstModel->currentTab()->setTabColor(QStringLiteral("#2365ae"));
    firstModel->currentTab()->setCustomIcon(QStringLiteral("network-server"));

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
    QVERIFY(fixture.manager.restoreWorkspaceSet(recoveryName, review.value(QStringLiteral("revision")).toString(), false,
                                                 review.value(QStringLiteral("muxReviewRevision")).toString()));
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

    // Start with no window and a fresh checkpoint. An explicit launch must leave it untouched.
    auto closeAll = [&fixture] {
        for (auto *window : QGuiApplication::topLevelWindows()) {
            if (auto *model = fixture.manager.sessions(qobject_cast<QQuickWindow *>(window))) model->closeAll(true);
        }
        return QTest::qWaitFor([&fixture] { return fixture.manager.count() == 0; }, 5000);
    };
    QVERIFY(closeAll());
    QVERIFY(recoveryFile.open(QIODevice::WriteOnly));
    QCOMPARE(recoveryFile.write(savedBytes), savedBytes.size());
    recoveryFile.close();
    auto *startup = fixture.manager.launch({.startup = true});
    QVERIFY(startup);
    QCOMPARE(startup->property("pendingRecovery").toString(), recoveryName);
    QVERIFY(closeAll());
    fixture.settings.setAutoRecoverWorkspaces(true);
    startup = fixture.manager.launch({.launch = {.command = QStringList{QStringLiteral("/bin/cat")}}, .startup = true});
    QVERIFY(startup);
    QVERIFY(startup->property("pendingRecovery").toString().isEmpty());
    QVERIFY(QFileInfo::exists(recoveryPath));
    QVERIFY(closeAll());
    QVERIFY(fixture.manager.launch({.startup = true}));
    QCOMPARE(fixture.manager.count(), 2);
    QVERIFY(!QFileInfo::exists(recoveryPath));
    QVERIFY(closeAll());

    const auto id = windows.first().toObject().value(QStringLiteral("recoveryId")).toString();
    QFile single(QDir(QStandardPaths::writableLocation(QStandardPaths::AppDataLocation))
                     .filePath(QStringLiteral("workspace-recovery-%1.json").arg(id)));
    QVERIFY(single.open(QIODevice::WriteOnly));
    QVERIFY(single.write(QJsonDocument(windows.first().toObject().value(QStringLiteral("layout")).toObject()).toJson()) > 0);
    single.close();
    startup = fixture.manager.launch({.startup = true});
    QVERIFY(startup);
    QCOMPARE(fixture.manager.count(), 1);
    QCOMPARE(fixture.manager.sessions(startup)->count(), 1);
    QVERIFY(!single.exists());
    auto *recovered = fixture.manager.sessions(startup);
    QCOMPARE(recovered->collapsedGroups(), QStringList{QStringLiteral("Build")});
    QCOMPARE(recovered->currentTab()->tabColor(), QStringLiteral("#2365ae"));
    QCOMPARE(recovered->currentTab()->customIcon(), QStringLiteral("network-server"));
    QVERIFY(recovered->currentSession()->executable() != QStringLiteral("/bin/cat"));
    fixture.settings.setAutoRecoverWorkspaces(false);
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

void WindowManagerTest::outputWatchCoprocessLifecycle()
{
    Windows fixture;
    auto *window = fixture.open();
    QVERIFY(window);
    auto *session = fixture.manager.sessions(window)->currentSession();
    QVERIFY(session);
    QVERIFY(session->validOutputWatchAction(QStringLiteral("run-coprocess"),
        QStringLiteral("sed -n \"/^REMOTE:{1}$/s/^REMOTE:/LOCAL:/p\""), {}));
    QVERIFY(session->validOutputWatchAction(QStringLiteral("run-silent-coprocess"),
        QStringLiteral("sed -n \"s/^SOURCE:/REPLY:/p\""), {}));
    QVERIFY(!session->validOutputWatchAction(QStringLiteral("run-coprocess"), QString{}, {}));
    QVERIFY(!session->validOutputWatchAction(QStringLiteral("run-coprocess"), QStringLiteral("sed {x}"), {}));
    QVERIFY(!session->validOutputWatchAction(QStringLiteral("run-coprocess"), QStringLiteral("{1} --worker"), {}));

    QSignalSpy rawOutput(session, &Session::outputChunkReceived);
    QVERIFY(session->addConfiguredRegexOutputRule(QStringLiteral("Start regular coprocess"),
        QStringLiteral("BEGIN-COPROCESS-([^\\r\\n]+)"), false, QStringLiteral("run-coprocess"),
        QStringLiteral("sed -u -n \"/^REMOTE:{1}$/s/^REMOTE:/LOCAL:/p\""), {}, false));
    session->feed("BEGIN-COPROCESS-alpha beta\r\n");
    QTRY_VERIFY_WITH_TIMEOUT(session->outputWatchCoprocessRunning(), 5000);
    session->feed("REMOTE:alpha beta\n");
    const auto rawContains = [&rawOutput](const QByteArray &needle) {
        for (const auto &row : rawOutput) {
            if (!row.isEmpty() && row.constFirst().toByteArray().contains(needle)) return true;
        }
        return false;
    };
    const bool receivedLocal = QTest::qWaitFor([&rawContains] { return rawContains("LOCAL:alpha beta"); }, 5000);
    if (!receivedLocal) {
        QByteArray receivedBytes;
        for (const auto &row : rawOutput) {
            if (!row.isEmpty()) receivedBytes.append(row.constFirst().toByteArray());
        }
        qWarning().noquote() << "Coprocess output chunks:" << QString::fromUtf8(receivedBytes);
    }
    QVERIFY(receivedLocal);
    QVERIFY(session->stopOutputWatchCoprocess());
    QTRY_VERIFY_WITH_TIMEOUT(!session->outputWatchCoprocessRunning(), 5000);

    QVERIFY(session->addConfiguredRegexOutputRule(QStringLiteral("Start silent coprocess"),
        QStringLiteral("BEGIN-SILENT"), false, QStringLiteral("run-silent-coprocess"),
        QStringLiteral("sed -u -n \"s/^SOURCE:/REPLY:/p\""), {}, false));
    session->feed("BEGIN-SILENT\r\n");
    QTRY_VERIFY_WITH_TIMEOUT(session->outputWatchCoprocessRunning() && session->terminalOutputSuppressed(), 5000);
    rawOutput.clear();
    session->feed("SOURCE:beta\r\n");
    QTRY_VERIFY_WITH_TIMEOUT(rawContains("REPLY:beta"), 5000);
    bool complete = false;
    QVERIFY(!session->recentHistorySample(complete).contains(QStringLiteral("SOURCE:beta")));

    session->setPrivatePane(true);
    QTRY_VERIFY_WITH_TIMEOUT(!session->outputWatchCoprocessRunning(), 5000);
    QVERIFY(!session->terminalOutputSuppressed());
}

void WindowManagerTest::terminalShortcutPriority()
{
    Windows fixture;
    auto *window = fixture.open();
    QVERIFY(window);
    window->requestActivate();
    QVERIFY(QTest::qWaitForWindowActive(window));
    auto *model = fixture.manager.sessions(window);
    QVERIFY(model->launchTab({}, QStringLiteral("Transfer test")));
    QVERIFY(model->splitPane(model->currentSession(), Qt::RightEdge, {}, QStringLiteral("Transfer test")));
    QTRY_VERIFY(qobject_cast<TerminalView *>(window->activeFocusItem()));
    QPointer<TerminalSession> current = model->currentSession();
    QTRY_COMPARE(current->state(), Session::State::Running);
    const auto check = [&] {
        QCOMPARE(model->count(), 2);
        QCOMPARE(model->currentIndex(), 1);
        QCOMPARE(model->currentTab()->paneCount(), 2);
        QCOMPARE(model->currentSession(), current.data());
        QVERIFY(qobject_cast<TerminalView *>(window->activeFocusItem()));
    };
    for (const bool toolbar : {false, true}) {
        fixture.settings.setShowKeyToolBar(toolbar);
        if (toolbar) {
            current->feed("\x1b[?1049h");
        }
        QTest::qWait(80);
        for (int key = Qt::Key_A; key <= Qt::Key_Z; ++key) {
            QTest::keyClick(window, Qt::Key(key), Qt::AltModifier);
        }
        QTest::keyClick(window, Qt::Key_Left, Qt::ShiftModifier);
        QTest::keyClick(window, Qt::Key_1, Qt::AltModifier);
        QTest::keyClick(window, Qt::Key_Tab, Qt::ControlModifier);
        QTest::keyClick(window, Qt::Key_PageUp, Qt::ControlModifier);
        QTest::keyClick(window, Qt::Key_Left, Qt::ControlModifier | Qt::ShiftModifier);
        QTest::keyClick(window, Qt::Key_S, Qt::ControlModifier | Qt::AltModifier);
        QTest::keyClick(window, Qt::Key_W, Qt::ControlModifier | Qt::ShiftModifier);
        QTest::qWait(200); // Include delayed ToolButton.animateClick activation.
        check();
        QVERIFY(current);
    }
    fixture.settings.setShortcutMode(TerminalView::ApplicationFirst);
    QTest::keyClick(window, Qt::Key_Left, Qt::ShiftModifier);
    QTRY_COMPARE(model->currentIndex(), 0);
    fixture.settings.setShortcutMode(TerminalView::TerminalFirst);
    QVERIFY(QMetaObject::invokeMethod(window, "showFind"));
    QTest::keyClick(window, Qt::Key_A);
    auto *next = window->findChild<QObject *>(QStringLiteral("findNextAction"));
    QVERIFY(next);
    QTRY_VERIFY(next->property("enabled").toBool());
    QVERIFY(QMetaObject::invokeMethod(window, "focusTerminal"));
    QTRY_VERIFY(!next->property("enabled").toBool());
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
    QVERIFY(kinds(fixture.manager.shortcutDiagnostics(&model)).contains(QStringLiteral("prefix")));
    QVERIFY(kinds(fixture.manager.shortcutDiagnostics(&model)).contains(QStringLiteral("terminal")));
    QVERIFY(kinds(fixture.manager.shortcutDiagnostics(&model,QStringLiteral("Ctrl+K, Ctrl+C"))).contains(QStringLiteral("exact")));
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
    auto *errorMessageLoader = firstWindow->findChild<QObject *>(QStringLiteral("desktopErrorMessageLoader"));
    QVERIFY(errorMessageLoader);
    QVERIFY(!errorMessageLoader->property("item").value<QObject *>());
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
    QVERIFY(a->addConfiguredRegexOutputRule(QStringLiteral("Capture for export"),QStringLiteral("CAPTURE_EXPORT"),false,
        QStringLiteral("capture-output"),{}, {},false));
    a->feed("CAPTURE_EXPORT reviewed line\r\n");
    QVERIFY(a->addConfiguredRegexOutputRule(QStringLiteral("Annotate for export"),QStringLiteral("CAPTURE_ANNOTATE (.+)"),false,
        QStringLiteral("annotate"),QStringLiteral("Review deployment {1}"),{},false));
    a->feed("CAPTURE_ANNOTATE production\r\n");
    const auto hasAnnotationCapture = [a] {
        for (const auto &entry : a->outputWatchCaptures()) {
            const auto capture = entry.toMap();
            if (capture.value(QStringLiteral("ruleName")).toString() == QLatin1String("Annotate for export")
                && capture.value(QStringLiteral("annotation")).toString() == QLatin1String("Review deployment production")) {
                return true;
            }
        }
        return false;
    };
    QTRY_VERIFY_WITH_TIMEOUT(hasAnnotationCapture(), 5000);
    const auto captureReview=desktop->reviewOutputWatchCaptures(a);
    QVERIFY(captureReview.value(QStringLiteral("valid")).toBool());
    QVERIFY(captureReview.value(QStringLiteral("preview")).toString().contains(QStringLiteral("CAPTURE_EXPORT reviewed line")));
    QVERIFY(captureReview.value(QStringLiteral("preview")).toString().contains(QStringLiteral("Review deployment production")));
    const auto capturesPath=exportDir.filePath(QStringLiteral("watch-captures.txt"));
    desktop->exportOutputWatchCaptures(QUrl::fromLocalFile(capturesPath),a,captureReview.value(QStringLiteral("revision")).toString());
    QTRY_VERIFY(QFile::exists(capturesPath));
    QFile capturesFile{capturesPath};
    QVERIFY(capturesFile.open(QIODevice::ReadOnly));
    const auto captureBytes=capturesFile.readAll();
    QVERIFY(captureBytes.contains("CAPTURE_EXPORT reviewed line"));
    QVERIFY(captureBytes.contains("Review deployment production"));
    const auto staleCaptureReview=desktop->reviewOutputWatchCaptures(a);
    QVERIFY(staleCaptureReview.value(QStringLiteral("valid")).toBool());
    QVERIFY(a->addConfiguredRegexOutputRule(QStringLiteral("Capture after review"),QStringLiteral("CAPTURE_AFTER_REVIEW"),false,
        QStringLiteral("capture-output"),{}, {},false));
    a->feed("CAPTURE_AFTER_REVIEW changed after review\r\n");
    const auto hasChangedCapture = [a] {
        for (const auto &entry : a->outputWatchCaptures()) {
            if (entry.toMap().value(QStringLiteral("line")).toString()
                == QLatin1String("CAPTURE_AFTER_REVIEW changed after review")) return true;
        }
        return false;
    };
    QTRY_VERIFY_WITH_TIMEOUT(hasChangedCapture(), 5000);
    const auto staleCapturePath=exportDir.filePath(QStringLiteral("stale-captures.txt"));
    desktop->exportOutputWatchCaptures(QUrl::fromLocalFile(staleCapturePath),a,
        staleCaptureReview.value(QStringLiteral("revision")).toString());
    QVERIFY(!QFile::exists(staleCapturePath));
    QVERIFY(desktop->errorString().contains(QStringLiteral("changed"),Qt::CaseInsensitive));
    desktop->clearError();
    const auto stalePath=exportDir.filePath(QStringLiteral("stale.txt"));
    desktop->exportOutput(QUrl::fromLocalFile(stalePath),a,false,revision+QLatin1Char('x'));
    QVERIFY(!QFile::exists(stalePath));
    QVERIFY(!desktop->errorString().isEmpty());
    QTRY_VERIFY_WITH_TIMEOUT(errorMessageLoader->property("item").value<QObject *>(), 5000);
    auto *errorMessage = errorMessageLoader->property("item").value<QObject *>();
    QCOMPARE(errorMessage->objectName(), QStringLiteral("desktopErrorMessage"));
    QVERIFY(errorMessage->property("visible").toBool());
    desktop->clearError();
    QTRY_VERIFY_WITH_TIMEOUT(!errorMessageLoader->property("item").value<QObject *>(), 5000);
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
    QVERIFY(!desktop->reviewOutputWatchCaptures(a).value(QStringLiteral("valid")).toBool());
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

    // Typing a query starts a debounced live search without pressing Enter.
    const QString liveQuery = QStringLiteral("live-search-auto-refresh-7f3a");
    const QString smartCaseQuery = QStringLiteral("Live-search-auto-refresh-7f3a");
    a->feed(liveQuery.toUtf8() + QByteArray("\r\n") + smartCaseQuery.toUtf8() + QByteArray("\r\n"));
    b->feed(liveQuery.toUpper().toUtf8() + QByteArray("\r\n"));
    auto *historyAction = firstWindow->findChild<QObject *>(QStringLiteral("paneHistoryAction"));
    QVERIFY(historyAction && historyAction->property("enabled").toBool());
    QVERIFY(QMetaObject::invokeMethod(historyAction, "trigger"));
    auto *historyDialog = firstWindow->findChild<QObject *>(QStringLiteral("paneHistorySearch"));
    QVERIFY(historyDialog);
    QTRY_VERIFY(historyDialog->property("visible").toBool());
    auto *queryField = historyDialog->findChild<QObject *>(QStringLiteral("paneHistoryQuery"));
    auto *queryItem = qobject_cast<QQuickItem *>(queryField);
    QVERIFY(queryItem);
    QTRY_VERIFY(queryItem->hasActiveFocus());
    auto *searchWindow = queryItem->window();
    QVERIFY(searchWindow);
    for (const auto character : liveQuery)
        QTest::keyClick(searchWindow, character.toLatin1());
    QTRY_COMPARE(queryField->property("text").toString(), liveQuery);
    auto *liveSearch = historyDialog->findChild<QObject *>(QStringLiteral("workspaceHistorySearch"));
    QVERIFY(liveSearch);
    QTRY_VERIFY_WITH_TIMEOUT(liveSearch->property("started").toBool(), 5000);
    QTRY_VERIFY_WITH_TIMEOUT(!liveSearch->property("busy").toBool(), 15000);
    const auto insensitiveHits = liveSearch->property("hits").toList();
    QCOMPARE(insensitiveHits.size(), 2);
    auto *matchCase = historyDialog->findChild<QObject *>(QStringLiteral("historyMatchCase"));
    QVERIFY(matchCase);
    QVERIFY(QMetaObject::invokeMethod(matchCase, "toggle"));
    QVERIFY(!liveSearch->property("started").toBool());
    QTRY_VERIFY_WITH_TIMEOUT(liveSearch->property("started").toBool(), 5000);
    QTRY_VERIFY_WITH_TIMEOUT(!liveSearch->property("busy").toBool(), 15000);
    const auto sensitiveHits = liveSearch->property("hits").toList();
    QCOMPARE(sensitiveHits.size(), 1);
    QCOMPARE(sensitiveHits.constFirst().toMap().value(QStringLiteral("id")).toString(), aId);
    QVERIFY(QMetaObject::invokeMethod(matchCase, "toggle"));
    QVERIFY(!liveSearch->property("started").toBool());
    QTRY_VERIFY_WITH_TIMEOUT(liveSearch->property("started").toBool(), 5000);
    QTRY_VERIFY_WITH_TIMEOUT(!liveSearch->property("busy").toBool(), 15000);
    QCOMPARE(liveSearch->property("hits").toList().size(), 2);

    // Smart case makes a query with uppercase text case-sensitive by default.
    queryItem->forceActiveFocus();
    QTest::keyClick(searchWindow, Qt::Key_A, Qt::ControlModifier);
    for (const auto character : smartCaseQuery)
        QTest::keyClick(searchWindow, character.toLatin1());
    QTRY_COMPARE(queryField->property("text").toString(), smartCaseQuery);
    QVERIFY(!liveSearch->property("started").toBool());
    QTRY_VERIFY_WITH_TIMEOUT(liveSearch->property("started").toBool(), 5000);
    QTRY_VERIFY_WITH_TIMEOUT(!liveSearch->property("busy").toBool(), 15000);
    const auto smartCaseHits = liveSearch->property("hits").toList();
    QCOMPARE(smartCaseHits.size(), 1);
    QCOMPARE(smartCaseHits.constFirst().toMap().value(QStringLiteral("id")).toString(), aId);
    QCOMPARE(smartCaseHits.constFirst().toMap().value(QStringLiteral("count")).toInt(), 1);
    auto *smartCase = historyDialog->findChild<QObject *>(QStringLiteral("historySmartCase"));
    QVERIFY(smartCase);
    QVERIFY(QMetaObject::invokeMethod(smartCase, "toggle"));
    QVERIFY(!liveSearch->property("started").toBool());
    QTRY_VERIFY_WITH_TIMEOUT(liveSearch->property("started").toBool(), 5000);
    QTRY_VERIFY_WITH_TIMEOUT(!liveSearch->property("busy").toBool(), 15000);
    QCOMPARE(liveSearch->property("hits").toList().size(), 2);
    QVERIFY(QMetaObject::invokeMethod(historyDialog, "close"));

    // Search a long retained history in short slices while the event loop
    // continues to deliver unrelated timers.
    const QString longHistoryNeedle = QStringLiteral("large-history-tail-marker-51c9");
    a->feed(QByteArray("bulk history row for mapped search\r\n").repeated(100000)
            + longHistoryNeedle.toUtf8() + QByteArray("\r\n"));
    int heartbeatCount = 0;
    QTimer heartbeat;
    heartbeat.setInterval(2);
    connect(&heartbeat, &QTimer::timeout, &heartbeat, [&heartbeatCount] { ++heartbeatCount; });
    heartbeat.start();
    QVERIFY(search.startFiltered(&fixture.manager, first, false, longHistoryNeedle, false, true, false));
    QTRY_VERIFY_WITH_TIMEOUT(!search.busy(), 45000);
    heartbeat.stop();
    QVERIFY(heartbeatCount > 1);
    QCOMPARE(search.limited(), 0);
    QCOMPARE(search.hits().size(), 1);
    QCOMPARE(search.hits().constFirst().toMap().value(QStringLiteral("id")).toString(), aId);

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
    fixture.settings.setScrollbackLines(12345);
    QTRY_COMPARE(target->scrollbackLines(), 12345);
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QVERIFY(fixture.presets.savePreset(
        QStringLiteral("Split task"),
        {.command = {QStringLiteral("/bin/false")}, .environment = {QStringLiteral("KWI_SESSION_ID=preset-value"), QStringLiteral("KWI_SPLIT_RECIPE=named")}},
        true, {}, {}, 0, -1, {}, {}, QStringLiteral("beam"), 1, 777));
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
    QCOMPARE(created->presetCursorStyle(), explicitPreset ? QStringLiteral("beam") : target->presetCursorStyle());
    QCOMPARE(created->presetCursorBlinking(), explicitPreset ? 1 : target->presetCursorBlinking());
    QCOMPARE(created->presetScrollbackLines(), explicitPreset ? 777 : -2);
    QTRY_COMPARE(created->scrollbackLines(), explicitPreset ? 777 : 12345);
    fixture.settings.setScrollbackLines(23456);
    QTRY_COMPARE(target->scrollbackLines(), 23456);
    QTRY_COMPARE(created->scrollbackLines(), explicitPreset ? 777 : 23456);
    QCOMPARE(fixture.manager.launch({.splitEdge = Qt::BottomEdge, .targetId = created->id()}), window);
    QCOMPARE(model->currentTab()->paneCount(), 3);
}

// Single-pane startup skips hidden pane chrome and status messages until needed.
void WindowManagerTest::deferredPaneChromeAndStatusMessages()
{
    Windows fixture;
    auto *window = fixture.open();
    QVERIFY(window);
    auto *model = fixture.manager.sessions(window);
    auto *target = model->currentSession();
    QVERIFY(target);

    const QStringList lazyStatusLoaders{
        QStringLiteral("recordingStatusLoader"),
        QStringLiteral("sessionSharingStatusLoader"),
        QStringLiteral("recoveryStatusLoader"),
        QStringLiteral("reconnectStatusLoader"),
    };
    for (const auto &name : lazyStatusLoaders) {
        auto *loader = window->findChild<QObject *>(name);
        QVERIFY2(loader, qPrintable(name));
        QVERIFY(!loader->property("active").toBool());
        QVERIFY(!loader->property("visible").toBool());
        QVERIFY(!loader->property("item").value<QObject *>());
    }

    auto *recordingLoader = window->findChild<QObject *>(QStringLiteral("recordingStatusLoader"));
    QVERIFY(target->startRecording());
    QTRY_VERIFY(recordingLoader->property("item").value<QObject *>());
    QTRY_VERIFY(recordingLoader->property("visible").toBool());
    auto *recordingMessage = window->findChild<QObject *>(QStringLiteral("recordingStatusMessage"));
    QVERIFY(recordingMessage);
    QTRY_VERIFY(recordingMessage->property("visible").toBool());
    target->pauseRecording(true);
    QTRY_VERIFY(recordingMessage->property("text").toString().contains(QStringLiteral("paused")));
    target->stopRecording();
    QTRY_VERIFY(!recordingMessage->property("visible").toBool());
    QTRY_VERIFY(!recordingLoader->property("visible").toBool());

    QVERIFY(window->setProperty("pendingRecovery", QStringLiteral("recovery-fixture")));
    auto *recoveryLoader = window->findChild<QObject *>(QStringLiteral("recoveryStatusLoader"));
    QTRY_VERIFY(recoveryLoader->property("item").value<QObject *>());
    QTRY_VERIFY(recoveryLoader->property("visible").toBool());
    auto *recoveryMessage = window->findChild<QObject *>(QStringLiteral("recoveryStatusMessage"));
    QVERIFY(recoveryMessage);
    QTRY_VERIFY(recoveryMessage->property("visible").toBool());
    QVERIFY(window->setProperty("pendingRecovery", QString{}));
    QTRY_VERIFY(!recoveryMessage->property("visible").toBool());
    QTRY_VERIFY(!recoveryLoader->property("visible").toBool());

    auto *sharingAction = window->findChild<QObject *>(QStringLiteral("sessionShareAction"));
    QTRY_VERIFY(sharingAction);
    QVERIFY(QMetaObject::invokeMethod(sharingAction, "trigger"));
    auto *sharing = window->findChild<SessionShare *>(QStringLiteral("sessionSharingService"));
    QVERIFY(sharing);
    QVERIFY(sharing->host(model, false, true));
    auto *sharingLoader = window->findChild<QObject *>(QStringLiteral("sessionSharingStatusLoader"));
    QTRY_VERIFY(sharingLoader->property("item").value<QObject *>());
    QTRY_VERIFY(sharingLoader->property("visible").toBool());
    auto *sharingMessage = window->findChild<QObject *>(QStringLiteral("sessionSharingStatusMessage"));
    QVERIFY(sharingMessage);
    QTRY_VERIFY(sharingMessage->property("visible").toBool());
    sharing->stop();
    QTRY_VERIFY(!sharingMessage->property("visible").toBool());
    QTRY_VERIFY(!sharingLoader->property("visible").toBool());

    auto *targetContent = fixture.manager.paneContent(model->currentTab()->paneForSession(target));
    QVERIFY(targetContent);
    auto *headerLoader = targetContent->findChild<QObject *>(QStringLiteral("paneHeaderLoader"));
    QVERIFY(headerLoader);
    QVERIFY(!headerLoader->property("active").toBool());
    QVERIFY(!headerLoader->property("item").value<QObject *>());
    auto *statusLoader = targetContent->findChild<QObject *>(QStringLiteral("sessionStatusMessagesLoader"));
    QVERIFY(statusLoader);
    QVERIFY(!statusLoader->property("active").toBool());
    QVERIFY(!statusLoader->property("item").value<QObject *>());

    const LaunchOptions options{.launch = {.command = QStringList{QStringLiteral("/bin/sh"), QStringLiteral("-c"), QStringLiteral("exit 9")}},
                                .splitEdge = Qt::RightEdge,
                                .targetId = target->id(),
                                .hold = true};
    QCOMPARE(fixture.manager.launch(options), window);
    auto *exited = model->currentSession();
    QVERIFY(exited && exited != target);
    QTRY_COMPARE(exited->state(), Session::State::Exited);
    QCOMPARE(exited->exitCode(), 9);

    QTRY_VERIFY(headerLoader->property("active").toBool());
    QTRY_VERIFY(headerLoader->property("item").value<QObject *>());
    auto *exitedContent = fixture.manager.paneContent(model->currentTab()->paneForSession(exited));
    QVERIFY(exitedContent);
    auto *exitStatusLoader = exitedContent->findChild<QObject *>(QStringLiteral("sessionStatusMessagesLoader"));
    QVERIFY(exitStatusLoader);
    QTRY_VERIFY(exitStatusLoader->property("active").toBool());
    auto *exitMessage = exitStatusLoader->findChild<QObject *>(QStringLiteral("sessionExitMessage"));
    QVERIFY(exitMessage);
    QTRY_VERIFY(exitMessage->property("visible").toBool());
    QVERIFY(exitMessage->property("text").toString().contains(QStringLiteral("9")));

    const TerminalLaunch reconnectLaunch{
        .program = QStringLiteral("/bin/sh"),
        .arguments = {QStringLiteral("-c"), QStringLiteral("exit 255")},
    };
    const LaunchOptions reconnectOptions{
        .launch = {.command = QStringList{reconnectLaunch.program, reconnectLaunch.arguments.at(0), reconnectLaunch.arguments.at(1)}},
        .splitEdge = Qt::RightEdge,
        .targetId = target->id(),
        .hold = true};
    QCOMPARE(fixture.manager.launch(reconnectOptions), window);
    auto *reconnecting = model->currentSession();
    QVERIFY(reconnecting && reconnecting != target);
    QTRY_COMPARE(reconnecting->state(), Session::State::Exited);
    QCOMPARE(reconnecting->exitCode(), 255);
    reconnecting->setSshReconnect(reconnectLaunch);
    auto *reconnectLoader = window->findChild<QObject *>(QStringLiteral("reconnectStatusLoader"));
    QTRY_VERIFY(reconnectLoader->property("item").value<QObject *>());
    QTRY_VERIFY(reconnectLoader->property("visible").toBool());
    auto *reconnectMessage = window->findChild<QObject *>(QStringLiteral("reconnectStatusMessage"));
    QVERIFY(reconnectMessage);
    QTRY_VERIFY(reconnectMessage->property("visible").toBool());
    QVERIFY(reconnectMessage->property("text").toString().contains(QStringLiteral("reconnect"), Qt::CaseInsensitive));
    reconnecting->cancelReconnect();
    QTRY_VERIFY(!reconnectMessage->property("visible").toBool());
    QTRY_VERIFY(!reconnectLoader->property("visible").toBool());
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
    auto *menuItems = menu->property("contentItem").value<QQuickItem *>();
    QVERIFY(menuItems);
    auto *menuWindow = menuItems->window();
    QVERIFY(menuWindow);
    QCOMPARE(menuWindow, window);
    {
        AccessibleActivation accessibility;
        auto *popupAccessible = QAccessible::queryAccessibleInterface(menuWindow);
        QVERIFY(popupAccessible);
        auto *accessibleMenu = findAccessibleDescendant(popupAccessible, QStringLiteral("Application Menu"), QAccessible::PopupMenu);
        QVERIFY(accessibleMenu);
        const QStringList accessibleNames{
            QStringLiteral("Find an Action…"),
            QStringLiteral("File"),
            QStringLiteral("Edit"),
            QStringLiteral("View"),
            QStringLiteral("Tabs"),
            QStringLiteral("Panes"),
            QStringLiteral("Output"),
            QStringLiteral("Tools"),
            QStringLiteral("Settings"),
            QStringLiteral("Help"),
            QStringLiteral("Quit"),
        };
        for (const auto &name : accessibleNames) {
            auto *item = findAccessibleDescendant(popupAccessible, name, QAccessible::MenuItem);
            QVERIFY2(item, qPrintable(QStringLiteral("Missing accessible menu item: %1").arg(name)));
            QCOMPARE(item->role(), QAccessible::MenuItem);
        }
    }
    QTest::keyClick(menuWindow, Qt::Key_Escape);
    QTRY_VERIFY(!menu->property("visible").toBool());
    QTRY_COMPARE(window->activeFocusItem(), terminal);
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
    QCOMPARE(popupWindow, window);
    QVERIFY(QTest::qWaitForWindowExposed(popupWindow));
    // The grouped application menu is shorter than the old flat list. A
    // natural-size popup may now fit the terminal; test independent popup and
    // screen bounds, not an obsolete minimum height.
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
    QCOMPARE(popupWindow, window);
    QVERIFY(QTest::qWaitForWindowExposed(popupWindow));

    // Dispatch File > New Tab through the popup, including the nested menu.
    auto *fileRow = itemAt(menu, 2);
    auto *fileMenu = fileRow->property("subMenu").value<QObject *>();
    QTest::mouseClick(popupWindow, Qt::LeftButton, Qt::NoModifier, fileRow->mapToScene(fileRow->boundingRect().center()).toPoint());
    QTRY_VERIFY(fileMenu->property("opened").toBool());
    auto *newTab = itemAt(fileMenu, 0);
    QVERIFY(newTab && newTab->isEnabled() && newTab->window());
    QVERIFY(QTest::qWaitForWindowExposed(newTab->window()));
    {
        AccessibleActivation accessibility;
        auto *submenuAccessible = QAccessible::queryAccessibleInterface(newTab->window());
        QVERIFY(submenuAccessible);
        auto *accessibleNewTab = findAccessibleDescendant(submenuAccessible, QStringLiteral("New Tab"), QAccessible::MenuItem);
        QVERIFY(accessibleNewTab);
        QCOMPARE(accessibleNewTab->role(), QAccessible::MenuItem);
    }
    QTest::mouseClick(newTab->window(), Qt::LeftButton, Qt::NoModifier, newTab->mapToScene(newTab->boundingRect().center()).toPoint());
    QTRY_COMPARE(fixture.manager.sessions(window)->count(), 2);
    QTRY_VERIFY(!menu->property("visible").toBool());

    QVERIFY(QMetaObject::invokeMethod(button, "click"));
    QTRY_VERIFY(menu->property("opened").toBool());
    popupWindow = items->window();
    QCOMPARE(popupWindow, window);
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
    // The menu's WheelHandler owns scrolling, so check the content offset directly.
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
    QTRY_VERIFY(qobject_cast<TerminalView *>(window->activeFocusItem()));
    // Rename is deliberately an application-priority shortcut.
    fixture.settings.setShortcutMode(TerminalView::ApplicationFirst);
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
    application.setOrganizationDomain(QStringLiteral("snapetech_org.github.io"));
    application.setQuitOnLastWindowClosed(false);
    KLocalizedString::setApplicationDomain("kwi");
    DesktopIntegration::initializeApplicationIcon();
    WindowManagerTest test;

    return QTest::qExec(&test, argc, argv);
}

#include "windowmanagertest.moc"
