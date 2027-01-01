// SPDX-FileCopyrightText: 2026 Eike Hein <hein@kde.org>
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

#pragma once

#include "settings/LaunchSettings.h"

#include <QHash>
#include <QList>
#include <QObject>
#include <QPointer>
#include <QPair>
#include <QString>
#include <QTimer>
#include <QUrl>
#include <QUuid>
#include <QVariantList>
#include <QVariantMap>
#include <QtQmlIntegration/qqmlintegration.h>
#include <memory>
#include <optional>

class QAbstractItemModel;
class QAction;
class QEvent;
class QQuickWindow;
class QQuickItem;
class QQmlApplicationEngine;
class QLockFile;

Q_MOC_INCLUDE(<QAbstractItemModel>)
Q_MOC_INCLUDE("TabModel.h")
Q_MOC_INCLUDE("settings/PresetEditor.h")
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
class TerminalTab;
class PaneNode;
class QuickTerminalShortcutPortal;

struct LaunchOptions {
    LaunchRequest launch{};
    QString presetName{};
    QString title{};
    std::optional<Qt::Edge> splitEdge{};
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

public:
    WindowManager(TerminalSettings *settings, TerminalPresets *presets, TerminalPaletteModel *palettes, QObject *parent = nullptr);
    ~WindowManager() override;

    QQuickWindow *launch(const LaunchOptions &options);
    // A profile-only model persists across desktop windows; create it only
    // when a sync workflow is used.
    Q_INVOKABLE TabModel *profileSyncModel();
    Q_INVOKABLE QString guideBase() const;
    Q_INVOKABLE QVariantMap appliedShortcutNames() const;
    Q_INVOKABLE PresetEditor *presetEditorFor(Kwi::TabModel *sessions);
    Q_INVOKABLE bool summonQuickTerminal();
    Q_INVOKABLE bool minimizeQuickTerminal();
    [[nodiscard]] QString quickTerminalGlobalShortcut() const;
    [[nodiscard]] bool quickTerminalGlobalShortcutSupported() const;
    Q_INVOKABLE bool configureQuickTerminalGlobalShortcut();
    [[nodiscard]] QVariantList describeSessions() const;
    [[nodiscard]] QVariantMap workgroupClippingAction(const QString &operation, const QString &sessionId, const QString &type = {},
                                                       const QString &title = {}, const QString &detail = {}, const QString &clippingId = {});
    [[nodiscard]] Q_INVOKABLE QVariantList workspaceSetEntries() const;
    [[nodiscard]] Q_INVOKABLE QVariantMap reviewWorkspaceSet(const QString &name) const;
    [[nodiscard]] Q_INVOKABLE QVariantMap previewLiveWorkspacePane(const QString &name, const QString &revision,
                                                                   const QString &paneId, bool confirmed) const;
    [[nodiscard]] Q_INVOKABLE QVariantMap reviewWorkspaceSetImport(const QString &name, const QUrl &file) const;
    Q_INVOKABLE bool saveWorkspaceSet(const QString &name, const QString &expectedRevision);
    Q_INVOKABLE bool exportWorkspaceSet(const QString &name, const QString &revision, const QUrl &file) const;
    Q_INVOKABLE bool importWorkspaceSet(const QString &name, const QUrl &file, const QString &revision, bool replace);
    Q_INVOKABLE bool removeWorkspaceSet(const QString &name, const QString &revision);
    Q_INVOKABLE bool restoreWorkspaceSet(const QString &name, const QString &revision, bool allowReplacement,
                                         const QString &muxReviewRevision);
    Q_INVOKABLE bool switchWorkspaceSet(const QString &name, const QString &revision, bool allowReplacement);
    Q_INVOKABLE bool switchPreviousWorkspace();
    [[nodiscard]] bool focusSession(const QUuid &id);
    [[nodiscard]] QList<QPair<QPointer<TerminalSession>, QString>> historySearchTargets(const TabModel *scope) const;
    [[nodiscard]] bool historySearchContains(const TerminalSession *session) const;
    Q_INVOKABLE bool focusHistorySession(const QString &id);
    Q_INVOKABLE QVariantList panePickerEntries(Kwi::TabModel *source) const;
    Q_INVOKABLE int pendingBellTabs(Kwi::TabModel *source) const;
    Q_INVOKABLE bool focusPickedPane(Kwi::TabModel *source, const QString &id);
    Q_INVOKABLE QVariantList shortcutDiagnostics(QAbstractItemModel *model, const QString &probe = {}) const;
    Q_INVOKABLE QVariantMap pendingShortcutEdits(QAbstractItemModel *model) const;
    Q_INVOKABLE void restoreShortcutEdits(QAbstractItemModel *model, const QVariantMap &edits) const;

    [[nodiscard]] int count() const;
    [[nodiscard]] TabModel *sessions(const QQuickWindow *window) const;
    [[nodiscard]] Q_INVOKABLE QQuickItem *paneContent(Kwi::PaneNode *pane);
    [[nodiscard]] Q_INVOKABLE QVariantList tabDestinations(Kwi::TabModel *source) const;
    Q_INVOKABLE bool moveTabToWindow(Kwi::TabModel *source, Kwi::TerminalTab *tab, const QString &windowId);
    Q_INVOKABLE bool detachTabs(Kwi::TabModel *source, const QVariantList &tabs);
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
    void panePickerChanged();
    void presetActionsChanged();
    void quickTerminalShortcutChanged();
    void automationSessionsChanged();
    void actionDefinitionsReady();

private:
    class WindowContext;
    [[nodiscard]] WindowContext *createWindow();
    [[nodiscard]] WindowContext *createWindowContext();
    [[nodiscard]] bool createWindowSurface(WindowContext *context);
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
    void initializeActionDefinitions();
    void requestQuit(WindowContext *context, bool force);
    void cancelQuit(const TabModel *source);
    [[nodiscard]] QList<QPointer<TerminalSession>> sessionSnapshot() const;
    void scheduleWorkspaceSetRecoverySnapshot();
    void writeWorkspaceSetRecoverySnapshot();
    void removeWorkspaceSetRecoverySnapshot();
    bool eventFilter(QObject *watched, QEvent *event) override;

    TerminalSettings *m_settings;
    TerminalPresets *m_presets;
    TerminalPaletteModel *m_palettes;
    std::unique_ptr<QQmlApplicationEngine> m_engine;
    ProfileSync *m_folderSync{};
    AccountProfileSync *m_accountSync{};
    bool m_actionDefinitionsLoaded{};
    QPointer<QObject> m_definitions;
    TabModel *m_profileModel{};
    QHash<QString, QObject *> m_presetActions{};
    QHash<PaneNode *, QQuickItem *> m_paneContents{};
    QList<WindowContext *> m_windows{};
    QPointer<QQuickWindow> m_activeWindow{};
    QPointer<QQuickWindow> m_quickWindow{};
    QAction *m_quickTerminalShortcutAction{};
    QuickTerminalShortcutPortal *m_quickTerminalShortcutPortal{};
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
