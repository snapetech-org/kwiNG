// SPDX-FileCopyrightText: 2026 Eike Hein <hein@kde.org>
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

#pragma once

#include "settings/LaunchSettings.h"

#include <QHash>
#include <QByteArray>
#include <QList>
#include <QObject>
#include <QPointer>
#include <QPair>
#include <QKeySequence>
#include <QAction>
#include <QString>
#include <QTimer>
#include <QUrl>
#include <QUuid>
#include <QVariantList>
#include <QVariantMap>
#include <QQuickWindow>
#include <QtQmlIntegration/qqmlintegration.h>
#include <memory>
#include <optional>

class QAbstractItemModel;
class QAction;
class QEvent;
class QKeyEvent;
class QQuickItem;
class QQmlApplicationEngine;
class QLockFile;

Q_MOC_INCLUDE(<QAbstractItemModel>)
Q_MOC_INCLUDE("TabModel.h")
Q_MOC_INCLUDE("settings/PresetEditor.h")
Q_MOC_INCLUDE("settings/AutomationGrantStore.h")
Q_MOC_INCLUDE("settings/ClipboardHistoryStore.h")
Q_MOC_INCLUDE("TerminalTab.h")
Q_MOC_INCLUDE("TerminalSession.h")
Q_MOC_INCLUDE("PaneNode.h")
Q_MOC_INCLUDE(<QQuickItem>)

namespace Kwi
{
class TerminalSettings;
class TerminalPresets;
class PresetEditor;
class TerminalPaletteModel;
class TabModel;
class ProfileSync;
class AccountProfileSync;
class TerminalSession;
class AutomationGrantStore;
class ClipboardHistoryStore;
class TerminalTab;
class PaneNode;

struct LaunchOptions {
    LaunchRequest launch{};
    QString presetName{};
    QString title{};
    std::optional<Qt::Edge> splitEdge{};
    std::optional<bool> suppressApplicationTitle{};
    QUuid targetId{};
    bool hold{false};
    bool newTab{false};
    bool fullscreen{false};
    bool quickTerminal{false};
    bool startup{false};
};

class WindowManager final : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Window managers are provided by the application.")
    Q_PROPERTY(Kwi::TerminalTab *draggedTab READ draggedTab NOTIFY dragChanged)
    Q_PROPERTY(Kwi::PaneNode *draggedPane READ draggedPane NOTIFY dragChanged)
    Q_PROPERTY(QString quickTerminalGlobalShortcut READ quickTerminalGlobalShortcut NOTIFY quickTerminalShortcutChanged)
    Q_PROPERTY(bool quickTerminalGlobalShortcutSupported READ quickTerminalGlobalShortcutSupported NOTIFY quickTerminalShortcutChanged)
    Q_PROPERTY(Kwi::AutomationGrantStore *automationGrantStore READ automationGrantStore CONSTANT)
    Q_PROPERTY(Kwi::ClipboardHistoryStore *clipboardHistoryStore READ clipboardHistoryStore CONSTANT)

public:
    WindowManager(TerminalSettings *settings,
                  TerminalPresets *presets,
                  TerminalPaletteModel *palettes,
                  QObject *parent = nullptr,
                  AutomationGrantStore *automationGrantStore = nullptr,
                  ClipboardHistoryStore *clipboardHistoryStore = nullptr);
    ~WindowManager() override;

    QQuickWindow *launch(const LaunchOptions &options);
    // A profile-only model persists across desktop windows; create it only
    // when a sync workflow is used.
    Q_INVOKABLE TabModel *profileSyncModel();
    Q_INVOKABLE PresetEditor *presetEditorFor(Kwi::TabModel *sessions);
    Q_INVOKABLE bool summonQuickTerminal();
    Q_INVOKABLE bool minimizeQuickTerminal();
    [[nodiscard]] QString quickTerminalGlobalShortcut() const;
    [[nodiscard]] bool quickTerminalGlobalShortcutSupported() const;
    [[nodiscard]] AutomationGrantStore *automationGrantStore() const { return m_automationGrantStore; }
    [[nodiscard]] ClipboardHistoryStore *clipboardHistoryStore() const { return m_clipboardHistoryStore; }
    Q_INVOKABLE bool configureQuickTerminalGlobalShortcut();
    [[nodiscard]] QVariantList describeSessions() const;
    [[nodiscard]] Q_INVOKABLE QVariantList workspaceSetEntries() const;
    [[nodiscard]] Q_INVOKABLE QVariantMap reviewWorkspaceSet(const QString &name) const;
    [[nodiscard]] Q_INVOKABLE QVariantMap previewLiveWorkspacePane(const QString &name, const QString &revision,
                                                                   const QString &paneId, bool confirmed) const;
    [[nodiscard]] Q_INVOKABLE QVariantMap reviewWorkspaceSetImport(const QString &name, const QUrl &file) const;
    Q_INVOKABLE bool saveWorkspaceSet(const QString &name, const QString &expectedRevision);
    Q_INVOKABLE bool exportWorkspaceSet(const QString &name, const QString &revision, const QUrl &file) const;
    Q_INVOKABLE bool importWorkspaceSet(const QString &name, const QUrl &file, const QString &revision, bool replace);
    Q_INVOKABLE bool removeWorkspaceSet(const QString &name, const QString &revision);
    Q_INVOKABLE QUrl terminalFileTransferDefaultUrl(const QString &fileName) const;
    Q_INVOKABLE bool saveTerminalFileTransfer(const QUrl &destination, const QByteArray &contents) const;
    Q_INVOKABLE bool restoreWorkspaceSet(const QString &name, const QString &revision, bool allowReplacement);
    Q_INVOKABLE bool switchWorkspaceSet(const QString &name, const QString &revision, bool allowReplacement);
    Q_INVOKABLE bool switchPreviousWorkspace();
    [[nodiscard]] bool focusSession(const QUuid &id);
    [[nodiscard]] QList<QPair<QPointer<TerminalSession>, QString>> historySearchTargets(const TabModel *scope) const;
    [[nodiscard]] bool historySearchContains(const TerminalSession *session) const;
    Q_INVOKABLE bool focusHistorySession(const QString &id);
    Q_INVOKABLE QVariantList shortcutDiagnostics(QAbstractItemModel *model, const QString &probe = {}) const;
    Q_INVOKABLE QVariantList shortcutBindingRows(QAbstractItemModel *model) const;
    Q_INVOKABLE bool setShortcutReleasePhase(QAbstractItemModel *model, const QString &actionId, int slot, bool enabled);
    Q_INVOKABLE QVariantMap pendingShortcutEdits(QAbstractItemModel *model) const;
    Q_INVOKABLE void restoreShortcutEdits(QAbstractItemModel *model, const QVariantMap &edits) const;
    Q_INVOKABLE bool captureNextKeyEvent(QQuickWindow *window);
    Q_INVOKABLE bool captureKeyPressAndRelease(QQuickWindow *window);
    Q_INVOKABLE bool cancelKeyEventCapture(QQuickWindow *window);
    Q_INVOKABLE void configureCustomKeyboardModeRoutes(QQuickWindow *window,
                                                       const QVariantList &modes,
                                                       const QString &activeModeId,
                                                       const QVariantList &modeResolutionOrder,
                                                       const QString &activePresetName,
                                                       const QVariantList &profileKeyboardMappings,
                                                       bool enabled);

    [[nodiscard]] int count() const;
    [[nodiscard]] TabModel *sessions(const QQuickWindow *window) const;
    [[nodiscard]] Q_INVOKABLE QQuickItem *paneContent(Kwi::PaneNode *pane);
    Q_INVOKABLE void setProfileBlurRegions(QQuickWindow *window, const QVariantList &rectangles, bool overrideApplicationSetting);
    Q_INVOKABLE void detachPane(Kwi::TabModel *source, Kwi::TerminalSession *session);

    [[nodiscard]] TerminalTab *draggedTab() const;
    [[nodiscard]] PaneNode *draggedPane() const;
    [[nodiscard]] Q_INVOKABLE QString beginTabDrag(Kwi::TabModel *source, Kwi::TerminalTab *tab);
    [[nodiscard]] Q_INVOKABLE QString beginPaneDrag(Kwi::TabModel *source, Kwi::TerminalSession *session);
    [[nodiscard]] Q_INVOKABLE bool acceptsDrag(const QString &token) const;
    [[nodiscard]] Q_INVOKABLE bool acceptsPaneDrop(const QString &token, Kwi::TabModel *destination, Kwi::TerminalSession *target) const;
    Q_INVOKABLE bool dropTab(const QString &token, Kwi::TabModel *destination, int insertionIndex);
    Q_INVOKABLE bool dropPane(const QString &token, Kwi::TabModel *destination, Kwi::TerminalSession *target, Qt::Edge edge);
    Q_INVOKABLE void finishDrag(const QString &token, int action);

Q_SIGNALS:
    void dragChanged();
    void presetActionsChanged();
    void quickTerminalShortcutChanged();
    void automationSessionsChanged();
    void keyboardEventCaptureStateChanged(QQuickWindow *window, bool armed);
    void keyboardEventCaptured(QQuickWindow *window, const QVariantMap &event);
    void customKeyboardShortcutActivated(QQuickWindow *window,
                                         const QString &modeId,
                                         const QString &actionId,
                                         bool entersMode,
                                         const QVariantMap &payload);

private:
    bool eventFilter(QObject *watched, QEvent *event) override;
    bool startKeyEventCapture(QQuickWindow *window, bool waitForRelease);
    QVariantMap keyEventDetails(const QKeyEvent &event, const QString &phase) const;
    struct PhysicalKeyboardStroke {
        quint32 nativeScanCode{};
        quint32 modifiers{};
    };
    struct CustomKeyboardRoute {
        QKeySequence sequence;
        QString modeId;
        QString actionId;
        bool entersMode{false};
        QVariantMap payload;
        bool physical{false};
        quint32 nativeScanCode{};
        quint32 physicalModifiers{};
        QList<PhysicalKeyboardStroke> physicalSequence;
        bool triggerOnRelease{false};
        int sequenceTimeoutMs{1000};
    };
    struct PendingKeyboardKey {
        int key{};
        Qt::KeyboardModifiers modifiers{};
        QString text{};
        bool autoRepeat{false};
        ushort count{1};
        quint32 nativeScanCode{};
        quint32 nativeVirtualKey{};
    };
    struct PendingKeyboardRelease {
        CustomKeyboardRoute route;
        PendingKeyboardKey key;
        QPointer<QQuickItem> target;
    };
    struct PendingApplicationShortcutRelease {
        QPointer<QAction> action;
        QPointer<QQuickWindow> window;
        QPointer<QQuickItem> focusItem;
        QKeySequence shortcut;
        int slot{-1};
        PendingKeyboardKey key;
    };
    struct CustomKeyboardRouteState {
        QList<CustomKeyboardRoute> routes;
        QString activeModeId;
        QList<QKeyCombination> pending;
        QList<PendingKeyboardKey> pendingEvents;
        QPointer<QQuickItem> pendingTarget;
        CustomKeyboardRoute pendingExact;
        QList<PendingKeyboardRelease> pendingReleases;
        QPointer<QTimer> sequenceTimer;
        QString unknownKeyPolicy{QStringLiteral("passthrough")};
        bool hasPendingExact{false};
        bool enabled{false};
    };
    void dispatchCustomKeyboardRoute(QQuickWindow *window,
                                     const CustomKeyboardRoute &route,
                                     const PendingKeyboardKey &key,
                                     bool released = false);
    class WindowContext;
    [[nodiscard]] WindowContext *createWindow();
    void initializeWindow(WindowContext *context);
    [[nodiscard]] WindowContext *contextForSessions(const TabModel *sessionModel) const;
    void activate(WindowContext *context, bool fullscreen = false);
    QQuickWindow *toggleQuickTerminal();
    void setActiveWindow(QQuickWindow *window);
    void detach(WindowContext *source, TerminalTab *tab);
    [[nodiscard]] QString beginDrag(TabModel *source, TerminalTab *tab, PaneNode *pane);
    void completeDrop(const QString &token);
    void clearDrag();
    void disposeWindow(WindowContext *context);
    void updateProgress();
    void updatePresetActions();
    void requestQuit(WindowContext *context, bool force);
    void cancelQuit(const TabModel *source);
    [[nodiscard]] QList<QPointer<TerminalSession>> sessionSnapshot() const;
    void scheduleWorkspaceSetRecoverySnapshot();
    void writeWorkspaceSetRecoverySnapshot();
    void removeWorkspaceSetRecoverySnapshot();

    TerminalSettings *m_settings;
    TerminalPresets *m_presets;
    TerminalPaletteModel *m_palettes;
    AutomationGrantStore *m_automationGrantStore{};
    ClipboardHistoryStore *m_clipboardHistoryStore{};
    std::unique_ptr<QQmlApplicationEngine> m_engine;
    ProfileSync *m_folderSync{};
    AccountProfileSync *m_accountSync{};
    TabModel *m_profileModel{};
    QHash<QString, QObject *> m_presetActions{};
    QHash<PaneNode *, QQuickItem *> m_paneContents{};
    QList<WindowContext *> m_windows{};
    QPointer<QQuickWindow> m_activeWindow{};
    QPointer<QQuickWindow> m_quickWindow{};
    QPointer<QQuickWindow> m_keyEventCaptureWindow{};
    bool m_keyEventCaptureWaitForRelease{};
    int m_keyEventCaptureKey{};
    quint32 m_keyEventCaptureScanCode{};
    quint32 m_keyEventCaptureVirtualKey{};
    QHash<QQuickWindow *, CustomKeyboardRouteState> m_customKeyboardRoutes{};
    QHash<QQuickWindow *, PendingKeyboardKey> m_recentApplicationShortcutKeys{};
    QHash<QQuickWindow *, QList<PendingApplicationShortcutRelease>> m_pendingApplicationShortcutReleases{};
    QHash<QQuickWindow *, QMetaObject::Connection> m_applicationShortcutFocusConnections{};
    QAction *m_quickTerminalShortcutAction{};
    QVariantMap m_lastProgress{};
    QTimer m_workspaceSetRecoveryTimer{};
    QString m_workspaceSetRecoveryPath{};
    std::unique_ptr<QLockFile> m_workspaceSetRecoveryLock{};
    QString m_activeWorkspaceGroupId{};
    QString m_previousWorkspaceGroupId{};
    QHash<QString, QList<QPointer<WindowContext>>> m_hiddenWorkspaceGroups{};
    QHash<QString, QString> m_workspaceGroupLabels{};
    QHash<QString, QString> m_workspaceGroupSetNames{};

    QString m_dragToken{};
    QPointer<TabModel> m_dragSource{};
    QPointer<TerminalTab> m_draggedTab{};
    QPointer<PaneNode> m_draggedPane{};
    // A destroyed leaf must not turn a pane drag into a whole-tab drag.
    bool m_draggingPane{false};
    QPointer<TabModel> m_dropDestination{};
    QPointer<TerminalTab> m_dropBeforeTab{};
    QPointer<TerminalTab> m_dropTargetTab{};
    QPointer<PaneNode> m_dropTargetPane{};
    Qt::Edge m_dropEdge{};
    bool m_dropAtEnd{false};
    bool m_dropRecorded{false};
    bool m_dragFinishing{false};

    quint64 m_quitRequestSerial{0};
    QPointer<TabModel> m_quitRequester{};
};
}
