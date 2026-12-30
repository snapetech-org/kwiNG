// SPDX-FileCopyrightText: 2026 Eike Hein <hein@kde.org>
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

#pragma once

#include <QAbstractListModel>
#include <QByteArray>
#include <QHash>
#include <QList>
#include <QLockFile>
#include <QPointer>
#include <QString>
#include <QStringList>
#include <QVariant>
#include <QVariantMap>
#include <QUrl>
#include <QTimer>
#include <QtQmlIntegration/qqmlintegration.h>
#include <memory>
#include <optional>

Q_MOC_INCLUDE("TerminalSession.h")
Q_MOC_INCLUDE("TerminalTab.h")

namespace Kwi
{
struct LaunchRequest;
class TerminalSettings;
class TerminalPresets;
class TerminalSession;
class TerminalTab;
class PaneNode;
class ContainerRegistry;

class TabModel final : public QAbstractListModel
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Tab models are provided by the application.")
    Q_PROPERTY(QVariantList availableContainers READ availableContainers NOTIFY availableContainersChanged)
    Q_PROPERTY(bool containersRefreshing READ containersRefreshing NOTIFY availableContainersChanged)
    Q_PROPERTY(QVariantList closedTabs READ closedTabs NOTIFY closedTabsChanged)
    Q_PROPERTY(int count READ count NOTIFY countChanged)
    Q_PROPERTY(bool desktopWallpaperRequired READ desktopWallpaperRequired NOTIFY desktopWallpaperRequiredChanged)
    Q_PROPERTY(int currentIndex READ currentIndex WRITE setCurrentIndex NOTIFY currentIndexChanged)
    Q_PROPERTY(Kwi::TerminalTab *currentTab READ currentTab NOTIFY currentIndexChanged)
    Q_PROPERTY(Kwi::TerminalSession *currentSession READ currentSession NOTIFY currentSessionChanged)
    Q_PROPERTY(bool keyboardBroadcastActive READ keyboardBroadcastActive NOTIFY keyboardBroadcastChanged)
    Q_PROPERTY(bool keyboardBroadcastPaused READ keyboardBroadcastPaused NOTIFY keyboardBroadcastChanged)

public:
    enum Roles {
        TabRole = Qt::UserRole + 1
    };

    enum class CloseScope {
        Session,
        Tab,
        Tabs,
        Window,
        Application
    };
    Q_ENUM(CloseScope)

    TabModel(TerminalSettings *settings, TerminalPresets *presets, QObject *parent = nullptr);
    ~TabModel() override;

    [[nodiscard]] int rowCount(const QModelIndex &parent = {}) const override;
    [[nodiscard]] QVariant data(const QModelIndex &index, int role) const override;
    [[nodiscard]] QHash<int, QByteArray> roleNames() const override;

    [[nodiscard]] int count() const;
    [[nodiscard]] bool desktopWallpaperRequired() const;
    [[nodiscard]] int currentIndex() const;
    void setCurrentIndex(int index);
    [[nodiscard]] TerminalTab *currentTab() const;
    [[nodiscard]] TerminalSession *currentSession() const;
    [[nodiscard]] Q_INVOKABLE Kwi::TerminalTab *tabAt(int index) const;
    [[nodiscard]] Q_INVOKABLE Kwi::TerminalTab *tabForSession(Kwi::TerminalSession *session) const;
    [[nodiscard]] Q_INVOKABLE int indexOfTab(Kwi::TerminalTab *tab) const;
    [[nodiscard]] Q_INVOKABLE int indexOf(Kwi::TerminalSession *session) const;
    Q_INVOKABLE void activateSession(Kwi::TerminalSession *session);
    [[nodiscard]] Q_INVOKABLE QVariantList entries() const;
    [[nodiscard]] Q_INVOKABLE QVariantList paneEntries() const;
    Q_INVOKABLE bool activatePaneId(const QString &id);
    [[nodiscard]] Q_INVOKABLE QVariantList snippets() const;
    Q_INVOKABLE QVariantList macroRecipes() const;
    Q_INVOKABLE bool saveMacroRecipe(const QString &name,const QVariantList &steps,const QString &revision);
    Q_INVOKABLE bool removeMacroRecipe(const QString &name,const QString &revision);
    Q_INVOKABLE bool saveSnippet(const QString &name, const QString &text, const QString &group = {}, const QStringList &tags = {});
    Q_INVOKABLE bool removeSnippet(const QString &name);
    Q_INVOKABLE bool exportWorkflow(bool hosts, const QUrl &file) const;
    [[nodiscard]] Q_INVOKABLE QVariantMap reviewWorkflowImport(bool hosts, const QUrl &file) const;
    Q_INVOKABLE bool importWorkflow(bool hosts, const QUrl &file, const QString &revision, const QStringList &selected, bool replace);
    Q_INVOKABLE QVariantList portableWorkflowEntries(const QString &kind) const;
    Q_INVOKABLE bool exportPortableWorkflow(const QString &kind, const QUrl &file) const;
    Q_INVOKABLE QVariantMap reviewPortableWorkflow(const QString &kind, const QUrl &file) const;
    Q_INVOKABLE bool importPortableWorkflow(const QString &kind, const QUrl &file, const QString &revision, const QStringList &selected, bool replace);
    [[nodiscard]] Q_INVOKABLE QVariantList sshHosts() const;
    [[nodiscard]] QByteArray teamDocument(const QString &kind,const QString &name,bool command,bool directory,bool container,bool appearance,
                                          bool profileKeyboardMappings = true) const;
    [[nodiscard]] QVariantMap teamReview(const QString &kind,const QString &name,const QByteArray &bytes) const;
    bool applySyncedPreset(const QString &name,const QByteArray &expected,const QByteArray &incoming);
    bool teamImport(const QString &kind,const QString &name,const QByteArray &bytes,const QString &revision,
                    bool replace,bool command,bool directory,bool container,bool appearance,bool profileKeyboardMappings = true);
    [[nodiscard]] Q_INVOKABLE QStringList syncableProfiles() const;
    [[nodiscard]] Q_INVOKABLE QStringList teamNames(const QString &kind) const;
    [[nodiscard]] Q_INVOKABLE QStringList sshAliases() const;
    Q_INVOKABLE bool saveSshHost(const QString &name, const QString &destination, const QString &group = {}, const QStringList &tags = {},
                                 const QString &identityFile = {}, const QString &certificateFile = {}, const QString &identityAgent = {},
                                 int port = 0, bool replaceExisting = true);
    Q_INVOKABLE bool removeSshHost(const QString &name);
    [[nodiscard]] Q_INVOKABLE QVariantList sshHostGroups() const;
    [[nodiscard]] Q_INVOKABLE QVariantMap sshHostGroupSettings(const QString &group) const;
    Q_INVOKABLE bool saveSshHostGroup(const QString &group, const QString &user, int port, const QString &jumpHost);
    Q_INVOKABLE bool connectSavedSshHost(const QString &name, bool reconnect);
    Q_INVOKABLE bool connectSavedRemoteHost(const QString &name, const QString &mode, int localPort,
                                            const QString &targetHost, int targetPort);
    [[nodiscard]] Q_INVOKABLE QVariantList defaultKnownHostFiles() const;
    [[nodiscard]] Q_INVOKABLE QVariantMap inspectKnownHost(const QString &destination, int port,
                                                           const QString &knownHostsFile, const QString &hostKeyAlias) const;
    Q_INVOKABLE bool removeKnownHost(const QString &destination, int port, const QString &revision, bool confirmed,
                                     const QString &knownHostsFile, const QString &hostKeyAlias);
    Q_INVOKABLE bool connectSsh(const QString &destination);
    Q_INVOKABLE bool connectSshWithReconnect(const QString &destination);
    Q_INVOKABLE bool openAgentAction(const QString &mode, const QUrl &file, int lifetime, bool confirmEach, bool confirmed);
    [[nodiscard]] Q_INVOKABLE bool remoteProviderAvailable(const QString &mode) const;
    Q_INVOKABLE bool connectRemote(const QString &mode, const QString &destination, int localPort, const QString &targetHost, int targetPort);
    [[nodiscard]] Q_INVOKABLE bool consoleProviderAvailable(const QString &mode) const;
    [[nodiscard]] Q_INVOKABLE QStringList serialDevices() const;
    [[nodiscard]] Q_INVOKABLE QString serialProvider() const;
    [[nodiscard]] Q_INVOKABLE QVariantList serialProfiles() const;
    Q_INVOKABLE bool saveSerialProfile(const QString &name, int baud, int dataBits, int stopBits,
                                       const QString &parity, const QString &flow, const QString &revision);
    Q_INVOKABLE bool removeSerialProfile(const QString &name, const QString &revision);
    Q_INVOKABLE bool openMux(const QString &name, bool create);
    Q_INVOKABLE bool openSerial(const QString &device, int baud, int dataBits = 8, int stopBits = 1, const QString &parity = QStringLiteral("n"), const QString &flow = QStringLiteral("n"));
    Q_INVOKABLE bool openTelnet(const QString &host, int port, bool confirmed);
    [[nodiscard]] Q_INVOKABLE QVariantMap localSystemSnapshot() const;
    [[nodiscard]] Q_INVOKABLE QString localBrowserStart() const;
    [[nodiscard]] Q_INVOKABLE QVariantMap localFiles(const QString &directory, bool hidden) const;
    [[nodiscard]] Q_INVOKABLE QVariantMap previewLocalFile(const QString &path) const;
    Q_INVOKABLE QVariantMap saveLocalFile(const QString &path, const QString &revision, const QString &text);
    Q_INVOKABLE bool openLocalShell(const QString &directory);
    [[nodiscard]] Q_INVOKABLE bool validDraft(const QString &text) const;
    [[nodiscard]] Q_INVOKABLE QVariantMap templateInfo(const QString &text) const;
    [[nodiscard]] Q_INVOKABLE QVariantMap expandTemplate(const QString &text, const QStringList &values, bool rawAccepted) const;
    Q_INVOKABLE bool copyDraft(const QString &text) const;
    Q_INVOKABLE QString commandTimelineHook(const QString &shell) const;
    Q_INVOKABLE QString previewPaneOutput(const QString &paneId,bool confirmed);
    Q_INVOKABLE QVariantList terminalAdvice(const QString &reviewedText,const QString &shell) const;
    Q_INVOKABLE bool pasteDraft(const QString &paneId, const QString &text);
    Q_INVOKABLE bool sendReviewedInput(const QString &paneId, const QString &text);
    [[nodiscard]] Q_INVOKABLE QString currentPaneId() const;
    [[nodiscard]] Q_INVOKABLE bool hasPrivatePanes() const;
    [[nodiscard]] Q_INVOKABLE QVariantList inputRecipients() const;
    Q_INVOKABLE QVariantMap pasteToPanes(const QVariantList &recipients, const QString &text);
    Q_INVOKABLE QVariantMap submitToPanes(const QVariantList &recipients, const QString &text);
    [[nodiscard]] bool keyboardBroadcastActive() const;
    [[nodiscard]] bool keyboardBroadcastPaused() const;
    Q_INVOKABLE QVariantMap beginKeyboardBroadcast(const QVariantList &recipients, bool remoteConfirmed = false);
    Q_INVOKABLE QVariantMap sendKeyboardBroadcastKey(int key, int modifiers, const QString &text);
    Q_INVOKABLE bool pauseKeyboardBroadcast();
    Q_INVOKABLE bool resumeKeyboardBroadcast();
    Q_INVOKABLE bool excludeKeyboardBroadcastPane(const QString &id);
    Q_INVOKABLE void stopKeyboardBroadcast();
    [[nodiscard]] Q_INVOKABLE QVariantMap searchPaneHistory(const QString &query, bool matchCase, bool wholeWord);
    [[nodiscard]] QList<QPointer<TerminalSession>> sessionSnapshot() const;

    bool launchReviewedProvider(const QStringList &args,const QString &title);
    bool launchTab(const LaunchRequest &request,
                   const QString &presetName = {},
                   bool hold = false,
                   const QString &title = {},
                   bool sshReconnect = false,
                   std::optional<bool> suppressApplicationTitle = {});
    void adoptSession(TerminalSession *session, int index = -1);
    void adoptTab(TerminalTab *tab, int index = -1);
    [[nodiscard]] TerminalTab *takeTab(int index);
    [[nodiscard]] PaneNode *takePane(TerminalSession *session);
    bool adoptPane(PaneNode *pane, TerminalSession *target, Qt::Edge edge);
    bool splitPane(TerminalSession *target,
                   Qt::Edge edge,
                   const LaunchRequest &request,
                   const QString &presetName = {},
                   bool hold = false,
                   std::optional<bool> suppressApplicationTitle = {});
    Q_INVOKABLE bool splitPane(Qt::Edge edge);
    Q_INVOKABLE void movePaneToTab(Kwi::TerminalSession *session);
    Q_INVOKABLE void closePane(Kwi::TerminalSession *session);

    Q_INVOKABLE bool saveLayout() const;
    Q_INVOKABLE bool restoreLayout();
    [[nodiscard]] Q_INVOKABLE QVariantList workspaceEntries() const;
    [[nodiscard]] QByteArray workspaceDocument(const QString &name = {}) const;
    [[nodiscard]] QByteArray portableWorkspaceDocument(const QByteArray &bytes) const;
    [[nodiscard]] QString refreshRecoverySnapshot();
    static bool removeRecoverySnapshotById(const QString &id);
    [[nodiscard]] QVariantMap reviewWorkspaceDocument(const QByteArray &bytes) const;
    bool restoreWorkspaceDocument(const QByteArray &bytes, const QString &revision, bool allowReplacement);
    Q_INVOKABLE bool saveWorkspace(const QString &name) const;
    [[nodiscard]] Q_INVOKABLE QVariantMap reviewWorkspace(const QString &name) const;
    Q_INVOKABLE bool restoreWorkspace(const QString &name, const QString &revision, bool allowReplacement);
    [[nodiscard]] Q_INVOKABLE QVariantList workspacePresets() const;
    [[nodiscard]] Q_INVOKABLE QVariantMap reviewWorkspacePlan(const QString &name, const QString &sourceRevision, const QVariantList &choices) const;
    Q_INVOKABLE bool restoreWorkspacePlan(const QString &name, const QString &sourceRevision, const QString &planRevision,
                                         const QVariantList &choices, bool allowReplacement);
    Q_INVOKABLE bool removeWorkspace(const QString &name, const QString &revision) const;
    Q_INVOKABLE bool exportWorkspace(const QString &name, const QString &revision, const QUrl &file) const;
    [[nodiscard]] Q_INVOKABLE QVariantMap reviewWorkspaceImport(const QString &name, const QUrl &file) const;
    Q_INVOKABLE bool importWorkspace(const QString &name, const QUrl &file, const QString &revision, bool replace) const;
    [[nodiscard]] QVariantList availableContainers() const;
    [[nodiscard]] bool containersRefreshing() const;
    Q_INVOKABLE void refreshContainers();
    Q_INVOKABLE bool newTabInContainer(const QString &type, const QString &name);
    Q_INVOKABLE void newTab();
    Q_INVOKABLE bool newTabWithPreset(const QString &name);
    Q_INVOKABLE void newWindow();
    Q_INVOKABLE void closeApplication(bool force = false);
    Q_INVOKABLE void detachTab(int index);
    Q_INVOKABLE void moveTab(int from, int to);
    Q_INVOKABLE bool setTabPinned(Kwi::TerminalTab *tab, bool pinned);
    Q_INVOKABLE bool setTabGroup(Kwi::TerminalTab *tab, const QString &group);
    Q_INVOKABLE bool sortTabs(const QString &mode);
    [[nodiscard]] QVariantList closedTabs() const;
    Q_INVOKABLE bool reopenClosedTab(const QString &id);
    Q_INVOKABLE void clearClosedTabs();
    Q_INVOKABLE void activateLastUsed(bool reverse = false);
    void finishHistoryTraversal();

    Q_INVOKABLE void confirmClose(quint64 requestId, bool doNotAskAgain = false);
    Q_INVOKABLE void cancelClose(quint64 requestId = 0);
    Q_INVOKABLE void closeTab(int index);
    Q_INVOKABLE void closeOtherTabs();
    Q_INVOKABLE void closeTabsAfter();
    Q_INVOKABLE void closeAll(bool force = false);
    void requestCloseConfirmation(CloseScope scope, TerminalSession *session = nullptr, bool confirmsMultipleTabs = false);

Q_SIGNALS:
    void countChanged();
    void desktopWallpaperRequiredChanged();
    void closedTabsChanged();
    void currentIndexChanged();
    void currentSessionChanged();
    void closeConfirmationRequested(quint64 requestId, Kwi::TabModel::CloseScope scope, const QString &title, bool confirmsMultipleTabs);
    void closeConfirmationCancelled(quint64 requestId);
    void closeRequestCancelled();
    void allClosed();
    void sessionAdded(Kwi::TerminalSession *session);
    void sessionRemoved(Kwi::TerminalSession *session);
    void availableContainersChanged();
    void keyboardBroadcastChanged();
    void newWindowRequested(const QString &presetName, const QString &contextDirectory, const QString &inheritedContainer);
    void quitRequested(bool force);
    void detachRequested(Kwi::TerminalTab *tab);

private:
    bool restorePreparedWorkspace(const QByteArray &bytes, bool allowReplacement);
    void scheduleRecoverySnapshot();
    void writeRecoverySnapshot();
    void removeRecoverySnapshot();
    [[nodiscard]] QByteArray readWorkspaceSource(const QString &name) const;
    struct CloseRequest {
        quint64 id{0};
        CloseScope scope{CloseScope::Session};
        QPointer<TerminalSession> session{};
        QPointer<TerminalTab> tab{};
        bool confirmsMultipleTabs{false};
        QList<QPointer<TerminalTab>> tabs{};
    };
    struct KeyboardBroadcastTarget {
        QPointer<TerminalSession> session;
        QString revision;
        bool remote{false};
    };

    bool launchProvider(QStringList command, const QString &title);
    void eraseTab(TerminalTab *tab);
    void removeTab(TerminalTab *tab, bool remember = false);
    void removeSession(TerminalSession *session, bool remember = false);
    void rememberClosedTab(TerminalTab *tab);
    void moveTabUnchecked(int from, int to);
    [[nodiscard]] int pinnedCount() const;
    void closeProcesses(const QList<TerminalSession *> &sessions);
    void watchSession(TerminalSession &session);
    void clearVisibleUnreadOutput();
    void unwatchSession(TerminalSession *session);
    void closeTab(TerminalTab *tab, bool force);
    void closeTabSet(const QList<TerminalTab *> &tabs, const QString &description);
    void requestCloseTabsConfirmation(const QList<QPointer<TerminalTab>> &tabs,
                                      const QString &description,
                                      bool confirmsMultipleTabs);
    void checkAllClosed();

    TerminalSettings *m_settings;
    TerminalPresets *m_presets;
    ContainerRegistry *m_containers;
    struct ClosedTab {
        QString id;
        QString label;
        QStringList directories;
        QByteArray layout;
    };
    QList<ClosedTab> m_closedTabs;
    QList<TerminalTab *> m_tabs{};
    QList<TerminalTab *> m_activationHistory{};
    QList<QPointer<TerminalSession>> m_closing{};
    QTimer m_recoveryTimer{};
    QString m_recoveryPath{};
    std::unique_ptr<QLockFile> m_recoveryLock{};
    std::optional<CloseRequest> m_pendingClose;
    QList<KeyboardBroadcastTarget> m_keyboardBroadcastTargets;
    bool m_keyboardBroadcastActive{false};
    bool m_keyboardBroadcastPaused{false};
    quint64 m_closeRequestSerial{0};
    int m_currentIndex{-1};
    int m_historyIndex{-1};
};
}
