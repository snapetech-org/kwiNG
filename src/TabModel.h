// SPDX-FileCopyrightText: 2026 Eike Hein <hein@kde.org>
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

#pragma once

#include <QAbstractListModel>
#include <atomic>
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
struct WorkgroupUsageGaugeState;

class TabModel final : public QAbstractListModel
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Tab models are provided by the application.")
    Q_PROPERTY(QVariantList availableContainers READ availableContainers NOTIFY availableContainersChanged)
    Q_PROPERTY(bool containersRefreshing READ containersRefreshing NOTIFY availableContainersChanged)
    Q_PROPERTY(QVariantList closedTabs READ closedTabs NOTIFY closedTabsChanged)
    Q_PROPERTY(bool unsavedWork MEMBER m_unsavedWork NOTIFY unsavedWorkChanged)
    Q_PROPERTY(QStringList collapsedGroups READ collapsedGroups NOTIFY collapsedGroupsChanged)
    Q_PROPERTY(int pinnedCount READ pinnedCount NOTIFY pinBoundaryChanged)
    Q_PROPERTY(int count READ count NOTIFY countChanged)
    Q_PROPERTY(int currentIndex READ currentIndex WRITE setCurrentIndex NOTIFY currentIndexChanged)
    Q_PROPERTY(Kwi::TerminalTab *currentTab READ currentTab NOTIFY currentIndexChanged)
    Q_PROPERTY(Kwi::TerminalSession *currentSession READ currentSession NOTIFY currentSessionChanged)
    Q_PROPERTY(bool inputBroadcastActive READ inputBroadcastActive NOTIFY inputBroadcastChanged)
    Q_PROPERTY(bool inputBroadcastPaused READ inputBroadcastPaused NOTIFY inputBroadcastChanged)
    Q_PROPERTY(QString inputBroadcastStatus READ inputBroadcastStatus NOTIFY inputBroadcastChanged)
    Q_PROPERTY(QStringList inputBroadcastRecipientIds READ inputBroadcastRecipientIds NOTIFY inputBroadcastChanged)
    Q_PROPERTY(int inputBroadcastRecipientLimit READ inputBroadcastRecipientLimit CONSTANT)
    Q_PROPERTY(QStringList groupCommandHistory READ groupCommandHistory NOTIFY groupCommandHistoryChanged)
    Q_PROPERTY(QVariantList savedInputRecipientSets READ savedInputRecipientSets NOTIFY savedInputRecipientSetsChanged)
    Q_PROPERTY(QVariantList activePeerShortcuts READ activePeerShortcuts NOTIFY workgroupChanged)
    Q_PROPERTY(QVariantList activeWorkgroupToolbarShortcuts READ activeWorkgroupToolbarShortcuts NOTIFY workgroupChanged)

public:
    static constexpr int MaxInputBroadcastRecipients = 256;
    static constexpr int GroupCommandHistoryLimit = 20;
    static constexpr int SavedInputRecipientSetLimit = 20;

    enum Roles {
        TabRole = Qt::UserRole + 1
    };

    enum class CloseScope {
        Session,
        Tab,
        Window,
        Application,
        Tabs
    };
    Q_ENUM(CloseScope)

    TabModel(TerminalSettings *settings, TerminalPresets *presets, QObject *parent = nullptr);
    ~TabModel() override;

    [[nodiscard]] int rowCount(const QModelIndex &parent = {}) const override;
    [[nodiscard]] QVariant data(const QModelIndex &index, int role) const override;
    [[nodiscard]] QHash<int, QByteArray> roleNames() const override;

    [[nodiscard]] int count() const;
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
    [[nodiscard]] Q_INVOKABLE QVariantList workgroupRecipes() const;
    Q_INVOKABLE bool saveWorkgroupRecipe(const QString &name, const QVariantList &sessions, const QString &revision,
                                         bool autoReviewWhenIdle = false, bool autoSendClippingsWhenIdle = false,
                                         const QStringList &mainToolbarItems = {}, bool configureMainToolbar = false,
                                         const QVariantMap &mainToolbarShortcuts = {},
                                         const QString &mainFileCommand = {}, const QString &mainUsageCommand = {},
                                         int mainUsageInterval = 60);
    Q_INVOKABLE bool removeWorkgroupRecipe(const QString &name, const QString &revision);
    [[nodiscard]] Q_INVOKABLE QString activeWorkgroup(Kwi::TerminalSession *session) const;
    [[nodiscard]] Q_INVOKABLE QStringList workgroupToolbarItems(Kwi::TerminalSession *session) const;
    [[nodiscard]] Q_INVOKABLE QVariantMap workgroupUsageGauge(Kwi::TerminalSession *session) const;
    Q_INVOKABLE void refreshWorkgroupUsageGauge(Kwi::TerminalSession *session);
    [[nodiscard]] Q_INVOKABLE bool workgroupAutoReviewWhenIdle(Kwi::TerminalSession *session) const;
    [[nodiscard]] Q_INVOKABLE bool workgroupAutoSendClippingsWhenIdle(Kwi::TerminalSession *session) const;
    [[nodiscard]] Q_INVOKABLE bool canSetWorkgroupAutoReviewWhenIdle(Kwi::TerminalSession *session) const;
    [[nodiscard]] Q_INVOKABLE bool canSetWorkgroupAutoSendClippingsWhenIdle(Kwi::TerminalSession *session) const;
    Q_INVOKABLE bool setWorkgroupAutoReviewWhenIdle(Kwi::TerminalSession *session, bool enabled);
    Q_INVOKABLE bool setWorkgroupAutoSendClippingsWhenIdle(Kwi::TerminalSession *session, bool enabled);
    [[nodiscard]] QVariantList activePeerShortcuts() const;
    [[nodiscard]] QVariantList activeWorkgroupToolbarShortcuts() const;
    [[nodiscard]] Q_INVOKABLE QVariantList workgroupClippings(Kwi::TerminalSession *session) const;
    [[nodiscard]] Q_INVOKABLE QVariantMap workgroupClippingArchiveStatus(Kwi::TerminalSession *session) const;
    Q_INVOKABLE QString addWorkgroupClipping(Kwi::TerminalSession *session, const QString &title, const QString &detail);
    Q_INVOKABLE QString addTypedWorkgroupClipping(Kwi::TerminalSession *session, const QString &type,
                                                  const QString &title, const QString &detail);
    Q_INVOKABLE bool removeWorkgroupClipping(Kwi::TerminalSession *session, const QString &id);
    Q_INVOKABLE bool archiveWorkgroupClippings(Kwi::TerminalSession *session);
    Q_INVOKABLE bool previousWorkgroupClippingArchive(Kwi::TerminalSession *session);
    Q_INVOKABLE bool nextWorkgroupClippingArchive(Kwi::TerminalSession *session);
    Q_INVOKABLE bool copyWorkgroupClippings(Kwi::TerminalSession *session, const QStringList &ids) const;
    Q_INVOKABLE bool sendWorkgroupClippings(Kwi::TerminalSession *session, const QStringList &ids);
    Q_INVOKABLE void requestWorkgroupClippings(Kwi::TerminalSession *session);
    Q_INVOKABLE void requestWorkgroupReviewPrompt(Kwi::TerminalSession *session);
    [[nodiscard]] Q_INVOKABLE QVariantList workgroupReviewPrompts() const;
    Q_INVOKABLE bool saveWorkgroupReviewPrompt(const QString &name, const QString &text);
    Q_INVOKABLE bool removeWorkgroupReviewPrompt(const QString &name);
    [[nodiscard]] Q_INVOKABLE QString workgroupReviewSystemPrompt(Kwi::TerminalSession *contextSession = nullptr) const;
    Q_INVOKABLE bool saveWorkgroupReviewSystemPrompt(const QString &text, Kwi::TerminalSession *contextSession = nullptr);
    [[nodiscard]] Q_INVOKABLE QString workgroupReviewModel() const;
    [[nodiscard]] Q_INVOKABLE QVariantList previewWorkgroupReviewCommands(const QString &name, const QString &prompt,
                                                                          const QString &model,
                                                                          Kwi::TerminalSession *contextSession = nullptr) const;
    Q_INVOKABLE void requestWorkgroupGitNavigator(Kwi::TerminalSession *session);
    [[nodiscard]] Q_INVOKABLE bool workgroupGitSupported(Kwi::TerminalSession *session) const;
    Q_INVOKABLE void requestWorkgroupGitNavigatorAction(Kwi::TerminalSession *session, const QString &action);
    [[nodiscard]] Q_INVOKABLE quint64 refreshWorkgroupGitSnapshot(Kwi::TerminalSession *session, const QString &base);
    Q_INVOKABLE bool copyWorkgroupGitBranch(Kwi::TerminalSession *session, const QString &branch) const;
    [[nodiscard]] Q_INVOKABLE QString previewWorkgroupFileCommand(Kwi::TerminalSession *session, const QString &file, const QString &baseRevision) const;
    Q_INVOKABLE bool runWorkgroupFileCommand(Kwi::TerminalSession *session, const QString &file, const QString &baseRevision);
    Q_INVOKABLE bool enterWorkgroup(Kwi::TerminalSession *session, const QString &name);
    Q_INVOKABLE bool enterWorkgroupWithReviewPrompt(Kwi::TerminalSession *session, const QString &name, const QString &prompt,
                                                     const QString &model, const QString &revision);
    Q_INVOKABLE bool exitWorkgroup(Kwi::TerminalSession *session);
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
    [[nodiscard]] Q_INVOKABLE QVariantList filterSshHosts(const QString &groupPath, const QString &tagQuery) const;
    [[nodiscard]] Q_INVOKABLE QStringList sshGroupPaths() const;
    [[nodiscard]] Q_INVOKABLE QVariantMap sshGroupSettings(const QString &groupPath) const;
    [[nodiscard]] Q_INVOKABLE QVariantMap resolveSshSettings(const QString &groupPath, const QString &userOverride,
                                                              int portOverride, const QString &jumpHostOverride,
                                                              const QString &destination, const QString &environmentRules = {},
                                                              const QString &identityFileOverride = {}, bool useDefaultIdentity = false,
                                                              const QString &proxyType = {}, const QString &proxyHost = {},
                                                              int proxyPort = 0, bool useDefaultProxy = false) const;
    [[nodiscard]] Q_INVOKABLE bool validSshEnvironmentRules(const QString &rules) const;
    [[nodiscard]] Q_INVOKABLE QString canonicalSshIdentityFilePath(const QString &path) const;
    [[nodiscard]] Q_INVOKABLE QString canonicalSshProxyHost(const QString &host) const;
    [[nodiscard]] Q_INVOKABLE bool sshProxyHelperAvailable() const;
    [[nodiscard]] QByteArray teamDocument(const QString &kind,const QString &name,bool command,bool directory,bool container,bool appearance) const;
    [[nodiscard]] QVariantMap teamReview(const QString &kind,const QString &name,const QByteArray &bytes) const;
    bool applySyncedPreset(const QString &name,const QByteArray &expected,const QByteArray &incoming);
    bool teamImport(const QString &kind,const QString &name,const QByteArray &bytes,const QString &revision,
                    bool replace,bool command,bool directory,bool container,bool appearance);
    [[nodiscard]] Q_INVOKABLE QStringList syncableProfiles() const;
    [[nodiscard]] Q_INVOKABLE QStringList teamNames(const QString &kind) const;
    [[nodiscard]] Q_INVOKABLE QStringList sshAliases() const;
    Q_INVOKABLE bool saveSshHost(const QString &name, const QString &destination, const QString &groupPath = {},
                                  const QStringList &tags = {}, const QString &userOverride = {}, int portOverride = 0,
                                  const QString &jumpHostOverride = {}, const QString &environmentRules = {},
                                  const QString &identityFileOverride = {}, bool useDefaultIdentity = false,
                                  const QString &proxyType = {}, const QString &proxyHost = {}, int proxyPort = 0,
                                  bool useDefaultProxy = false);
    Q_INVOKABLE bool saveSshGroupSettings(const QString &groupPath, const QString &user, int port, const QString &jumpHost,
                                          const QString &environmentRules = {}, const QString &identityFile = {},
                                          bool useDefaultIdentity = false, const QString &proxyType = {},
                                          const QString &proxyHost = {}, int proxyPort = 0, bool useDefaultProxy = false);
    Q_INVOKABLE bool removeSshHost(const QString &name);
    Q_INVOKABLE bool connectSsh(const QString &destination);
    Q_INVOKABLE bool connectSshWithReconnect(const QString &destination);
    Q_INVOKABLE bool openAgentAction(const QString &mode, const QUrl &file, int lifetime, bool confirmEach, bool confirmed);
    [[nodiscard]] Q_INVOKABLE bool remoteProviderAvailable(const QString &mode) const;
    Q_INVOKABLE bool connectRemote(const QString &mode, const QString &destination, int localPort, const QString &targetHost, int targetPort);
    Q_INVOKABLE bool connectSshWithReconnectProfile(const QString &destination, const QString &user, int port,
                                                     const QString &jumpHost, const QStringList &environment = {},
                                                     const QString &identityFile = {}, const QString &proxyType = {},
                                                     const QString &proxyHost = {}, int proxyPort = 0);
    Q_INVOKABLE bool connectRemoteWithSshProfile(const QString &mode, const QString &destination, int localPort,
                                                  const QString &targetHost, int targetPort, const QString &user,
                                                  int sshPort, const QString &jumpHost, const QStringList &environment = {},
                                                  const QString &identityFile = {}, const QString &proxyType = {},
                                                  const QString &proxyHost = {}, int proxyPort = 0);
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
    Q_INVOKABLE void scanLocalFiles(const QString &directory, bool hidden, const QString &filter, const QString &cursor, bool previous);
    Q_INVOKABLE void cancelLocalScan();
    [[nodiscard]] Q_INVOKABLE QVariantMap previewLocalFile(const QString &path) const;
    Q_INVOKABLE QVariantMap saveLocalFile(const QString &path, const QString &revision, const QString &text);
    Q_INVOKABLE QVariantMap saveLocalCopy(const QString &source, const QString &name, const QString &text, bool crlf, bool bom);
    Q_INVOKABLE bool openLocalShell(const QString &directory);
    [[nodiscard]] Q_INVOKABLE bool validDraft(const QString &text) const;
    [[nodiscard]] Q_INVOKABLE QVariantMap templateInfo(const QString &text) const;
    [[nodiscard]] Q_INVOKABLE QVariantMap expandTemplate(const QString &text, const QStringList &values, bool rawAccepted) const;
    Q_INVOKABLE bool copyDraft(const QString &text) const;
    Q_INVOKABLE QString commandTimelineHook(const QString &shell) const;
    Q_INVOKABLE QString previewPaneOutput(const QString &paneId,bool confirmed);
    Q_INVOKABLE QVariantList terminalAdvice(const QString &reviewedText,const QString &shell) const;
    Q_INVOKABLE bool pasteDraft(const QString &paneId, const QString &text);
    [[nodiscard]] Q_INVOKABLE QString currentPaneId() const;
    [[nodiscard]] Q_INVOKABLE bool hasPrivatePanes() const;
    [[nodiscard]] Q_INVOKABLE QVariantList inputRecipients() const;
    [[nodiscard]] bool inputBroadcastActive() const { return !m_inputBroadcastSource.isNull(); }
    [[nodiscard]] bool inputBroadcastPaused() const { return m_inputBroadcastPaused; }
    [[nodiscard]] QString inputBroadcastStatus() const { return m_inputBroadcastStatus; }
    [[nodiscard]] QStringList inputBroadcastRecipientIds() const;
    [[nodiscard]] int inputBroadcastRecipientLimit() const { return MaxInputBroadcastRecipients; }
    [[nodiscard]] QStringList groupCommandHistory() const;
    Q_INVOKABLE bool addGroupCommandToHistory(const QString &command, bool persistAcrossRestarts = false);
    Q_INVOKABLE bool clearGroupCommandHistory();
    [[nodiscard]] QVariantList savedInputRecipientSets() const;
    Q_INVOKABLE bool saveInputRecipientSet(const QString &name, const QStringList &recipientIds, bool persistAcrossRestarts = false);
    Q_INVOKABLE bool exportInputRecipientSet(const QString &name, const QUrl &file) const;
    [[nodiscard]] Q_INVOKABLE QVariantMap previewInputRecipientSetImport(const QUrl &file) const;
    Q_INVOKABLE bool importInputRecipientSet(const QString &name, const QStringList &targetKeys, bool persistAcrossRestarts = false);
    Q_INVOKABLE bool removeInputRecipientSet(const QString &name);
    Q_INVOKABLE bool startInputBroadcast(const QVariantList &recipients, bool acknowledgeRemoteRisk = false);
    Q_INVOKABLE bool pauseInputBroadcast();
    Q_INVOKABLE bool resumeInputBroadcast();
    Q_INVOKABLE void stopInputBroadcast(const QString &reason = {});
    Q_INVOKABLE QVariantMap pasteToPanes(const QVariantList &recipients, const QString &text, bool acknowledgeRemoteRisk = false);
    Q_INVOKABLE QVariantMap submitToPanes(const QVariantList &recipients, const QString &text, bool acknowledgeRemoteRisk = false);
    [[nodiscard]] Q_INVOKABLE QVariantMap searchPaneHistory(const QString &query, bool matchCase, bool wholeWord);
    [[nodiscard]] QList<QPointer<TerminalSession>> sessionSnapshot() const;

    Q_INVOKABLE QVariantMap elevationSettings() const;
    Q_INVOKABLE QStringList elevationCommand(const QString &provider, const QString &account, const QString &file) const;
    Q_INVOKABLE bool openElevation(const QString &provider, const QString &account, const QString &file,
                                   bool split, bool accent, const QStringList &reviewed);
    bool launchReviewedProvider(const QStringList &args,const QString &title);
    bool launchTab(const LaunchRequest &request,
                   const QString &presetName = {},
                   bool hold = false,
                   const QString &title = {},
                   bool sshReconnect = false,
                   bool startImmediately = false);
    void adoptSession(TerminalSession *session, int index = -1);
    void adoptTab(TerminalTab *tab, int index = -1);
    [[nodiscard]] TerminalTab *takeTab(int index);
    [[nodiscard]] PaneNode *takePane(TerminalSession *session);
    bool adoptPane(PaneNode *pane, TerminalSession *target, Qt::Edge edge);
    bool splitPane(TerminalSession *target, Qt::Edge edge, const LaunchRequest &request, const QString &presetName = {}, bool hold = false);
    Q_INVOKABLE bool splitPane(Qt::Edge edge);
    Q_INVOKABLE void movePaneToTab(Kwi::TerminalSession *session);
    Q_INVOKABLE void closePane(Kwi::TerminalSession *session);

    Q_INVOKABLE bool saveLayout() const;
    Q_INVOKABLE bool restoreLayout();
    [[nodiscard]] Q_INVOKABLE QVariantList workspaceEntries() const;
    [[nodiscard]] QVariantList recoveryEntries() const;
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
    [[nodiscard]] int pinnedCount() const;
    [[nodiscard]] Q_INVOKABLE QStringList tabGroups() const;
    [[nodiscard]] Q_INVOKABLE QString localTabDirectory(Kwi::TerminalSession *session) const;
    Q_INVOKABLE bool copyTabDirectory(Kwi::TerminalSession *session) const;
    Q_INVOKABLE bool newTabHere(Kwi::TerminalSession *session);
    Q_INVOKABLE bool splitTabPane(Kwi::TerminalSession *session, Qt::Edge edge);
    [[nodiscard]] Q_INVOKABLE bool canDuplicateTab(Kwi::TerminalTab *tab) const;
    Q_INVOKABLE bool duplicateTab(Kwi::TerminalTab *tab);
    [[nodiscard]] Q_INVOKABLE int closeCandidateCount(Kwi::TerminalTab *keep, bool following) const;
    Q_INVOKABLE void requestCloseTabs(Kwi::TerminalTab *keep, bool following);
    Q_INVOKABLE bool setTabPinned(Kwi::TerminalTab *tab, bool pinned);
    [[nodiscard]] QStringList collapsedGroups() const { return m_collapsedGroups; }
    Q_INVOKABLE bool toggleTabGroup(const QString &group);
    [[nodiscard]] QList<TerminalTab *> orderedSelection(const QVariantList &tabs) const;
    Q_INVOKABLE bool updateTabs(const QVariantList &tabs, const QString &operation, const QString &group);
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
    bool blockUnsavedClose();
    Q_INVOKABLE void closeAll(bool force = false);
    void requestCloseConfirmation(CloseScope scope, TerminalSession *session = nullptr);

Q_SIGNALS:
    void unsavedWorkChanged();
    void unsavedCloseBlocked();
    void pinBoundaryChanged();
    void collapsedGroupsChanged();
    void countChanged();
    void localFilesReady(const QVariantMap &page);
    void tabPaneCountChanged();
    void closedTabsChanged();
    void currentIndexChanged();
    void currentSessionChanged();
    void inputBroadcastChanged();
    void groupCommandHistoryChanged();
    void savedInputRecipientSetsChanged();
    void closeConfirmationRequested(quint64 requestId, Kwi::TabModel::CloseScope scope, const QString &title);
    void closeConfirmationCancelled(quint64 requestId);
    void closeRequestCancelled();
    void allClosed();
    void sessionAdded(Kwi::TerminalSession *session);
    void sessionRemoved(Kwi::TerminalSession *session);
    void outputWatchCredentialVaultRequested(Kwi::TerminalSession *session, const QString &label);
    void outputWatchTextSendRequested(Kwi::TerminalSession *session, const QString &text);
    void outputWatchAlertRequested(Kwi::TerminalSession *session, const QString &title, const QString &message);
    void outputWatchAttentionRequested();
    void workgroupsChanged();
    void workgroupChanged();
    void workgroupUsageGaugeChanged(Kwi::TerminalSession *session);
    void workgroupReviewPromptRequested(Kwi::TerminalSession *session, const QString &name);
    void workgroupGitNavigatorRequested(Kwi::TerminalSession *session);
    void workgroupGitNavigatorActionRequested(Kwi::TerminalSession *session, const QString &action);
    void workgroupClippingsRequested(Kwi::TerminalSession *session);
    void workgroupClippingsChanged(const QString &name);
    void workgroupGitSnapshotReady(Kwi::TerminalSession *session, quint64 requestId, const QVariantMap &snapshot);
    void availableContainersChanged();
    void newWindowRequested(const QString &presetName, const QString &contextDirectory, const QString &inheritedContainer);
    void quitRequested(bool force);
    void detachRequested(Kwi::TerminalTab *tab);

private:
    bool restorePreparedWorkspace(const QByteArray &bytes, bool allowReplacement);
    void scheduleRecoverySnapshot();
    void writeRecoverySnapshot();
    std::shared_ptr<WorkgroupUsageGaugeState> startWorkgroupUsageGauge(TerminalSession *session,
                                                                         const QString &command, int interval);
    void runWorkgroupUsageGauge(TerminalSession *session);
    void removeRecoverySnapshot();
    [[nodiscard]] QByteArray readWorkspaceSource(const QString &name) const;
    struct CloseRequest {
        quint64 id{0};
        CloseScope scope{CloseScope::Session};
        QPointer<TerminalSession> session{};
        QPointer<TerminalTab> tab{};
        bool following{false};
        QList<QPointer<TerminalTab>> targets{};
        QList<QPointer<TerminalSession>> panes{};
        bool selectedOnly{false};
    };

    bool launchProvider(QStringList command, const QString &title);
    void eraseTab(TerminalTab *tab);
    void removeTab(TerminalTab *tab, bool remember = false);
    void removeSession(TerminalSession *session, bool remember = false);
    [[nodiscard]] QList<QPointer<TerminalTab>> closeCandidates(TerminalTab *keep, bool following) const;
    [[nodiscard]] bool matchesCloseRequest(const CloseRequest &request) const;
    [[nodiscard]] QByteArray freshLayout(TerminalTab *tab, QStringList &directories) const;
    void rememberClosedTab(TerminalTab *tab);
    void rememberClosedPane(TerminalTab *tab, TerminalSession *session);
    void pruneCollapsedGroups();
    void reviewTabClosure(CloseRequest request);
    QStringList m_collapsedGroups;
    void moveTabUnchecked(int from, int to);
    void closeProcesses(const QList<TerminalSession *> &sessions);
    void watchSession(TerminalSession &session);
    bool setWorkgroupAutomaticOption(TerminalSession *session, bool reviewOption, bool enabled);
    void requestAutomaticWorkgroupReview(TerminalSession *mainSession);
    void requestAutomaticWorkgroupClippings(TerminalSession *reviewSession);
    void clearVisibleUnreadOutput();
    void unwatchSession(TerminalSession *session);
    void closeTab(TerminalTab *tab, bool force);
    void checkAllClosed();

    std::shared_ptr<std::atomic_bool> m_scanCancel;
    TerminalSettings *m_settings;
    TerminalPresets *m_presets;
    ContainerRegistry *m_containers;
    struct ClosedTab {
        QString id;
        QString label;
        QStringList directories;
        QByteArray layout;
        QPointer<TerminalTab> tab{};
        QPointer<PaneNode> sibling{};
        Qt::Edge edge{Qt::RightEdge};
        qreal ratio{0.5};
    };
    bool m_unsavedWork{false};
    QList<ClosedTab> m_closedTabs;
    QList<TerminalTab *> m_tabs{};
    QList<TerminalTab *> m_activationHistory{};
    QList<QPointer<TerminalSession>> m_closing{};
    QTimer m_recoveryTimer{};
    QString m_recoveryPath{};
    std::unique_ptr<QLockFile> m_recoveryLock{};
    std::optional<CloseRequest> m_pendingClose;
    struct InputBroadcastRecipient {
        QPointer<TerminalSession> session{};
        QString identityRevision;
    };
    bool validateInputBroadcast(bool allowBusySource = false);
    void handleInteractiveInput(TerminalSession &source, const QByteArray &bytes, bool sourceWasBusy);
    QPointer<TerminalSession> m_inputBroadcastSource;
    QString m_inputBroadcastSourceRevision;
    QList<InputBroadcastRecipient> m_inputBroadcastRecipients;
    bool m_inputBroadcastPaused{false};
    QString m_inputBroadcastStatus;
    QStringList m_groupCommandHistory;
    struct SavedInputRecipientSet {
        QString name;
        QStringList recipientIds;
        QStringList targetKeys;
        bool persistent{false};
    };
    QList<SavedInputRecipientSet> m_savedInputRecipientSets;
    struct ActiveWorkgroup {
        struct PeerShortcut {
            QPointer<TerminalSession> session{};
            QString sequence;
        };
        QPointer<TerminalSession> main{};
        QString name;
        QString recipeRevision;
        QStringList mainToolbarItems{};
        QVariantMap mainToolbarShortcuts{};
        std::shared_ptr<WorkgroupUsageGaugeState> mainUsageGauge{};
        struct SessionToolbarItems {
            QPointer<TerminalSession> session{};
            QStringList items{};
            QVariantMap shortcuts{};
            std::shared_ptr<WorkgroupUsageGaugeState> usageGauge{};
        };
        QList<SessionToolbarItems> sessionToolbarItems{};
        struct ReviewPeer {
            QPointer<TerminalSession> session{};
            QString command{};
        };
        QList<ReviewPeer> reviewPeers{};
        QList<QPointer<TerminalSession>> companions{};
        bool autoReviewWhenIdle{false};
        bool mainWasBusy{false};
        QPointer<TerminalSession> reviewSession{};
        QString reviewCommand;
        QString reviewModel;
        bool reviewRequestPending{false};
        bool reviewRequestSawBusy{false};
        bool autoSendClippingsWhenIdle{false};
        bool reviewWasBusy{false};
        struct Clipping {
            QString id;
            QString type;
            QString title;
            QString detail;
            QPointer<TerminalSession> source{};
            bool sentToMain{false};
        };
        struct ArchivedClipping {
            QString id;
            QString type;
            QString title;
            QString detail;
            QString sourceName;
            QPointer<TerminalSession> source{};
            bool sentToMain{false};
        };
        struct ClippingArchive {
            QString id;
            QString archivedAt;
            QList<ArchivedClipping> clippings{};
        };
        QList<Clipping> clippings{};
        QList<ClippingArchive> clippingArchives{};
        int clippingArchiveIndex{-1};
        QList<PeerShortcut> peerShortcuts{};
        struct FileCommand {
            QPointer<TerminalSession> session{};
            QString command;
        };
        QList<FileCommand> fileCommands{};
    };
    void restoreWorkgroupClippingArchives(ActiveWorkgroup &workgroup) const;
    [[nodiscard]] bool persistWorkgroupClippingArchives(const ActiveWorkgroup &workgroup) const;
    QList<ActiveWorkgroup> m_workgroups;
    QHash<TerminalSession *, quint64> m_workgroupGitRequests;
    quint64 m_workgroupGitRequestSerial{0};
    quint64 m_closeRequestSerial{0};
    int m_currentIndex{-1};
    int m_historyIndex{-1};
};
}
