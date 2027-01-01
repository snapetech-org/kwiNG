// SPDX-FileCopyrightText: 2026 Eike Hein <hein@kde.org>
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

#pragma once

#include <QDateTime>
#include <QElapsedTimer>
#include <QHash>
#include <QList>
#include <QObject>
#include <QPointer>
#include <QProcess>
#include <QString>
#include <QStringList>
#include <QUrl>
#include <QVariantList>
#include <QVariantMap>
#include <QtQmlIntegration/qqmlintegration.h>

Q_MOC_INCLUDE("TerminalSession.h")
Q_MOC_INCLUDE("TerminalView.h")

class KNotification;
class QEvent;
class QWindow;

namespace Kwi
{
class TabModel;
class TerminalSession;
class TerminalView;

class DesktopIntegration final : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Desktop services belong to their window or embedded host.")
    Q_PROPERTY(QString errorString READ errorString NOTIFY errorChanged)
    Q_PROPERTY(bool windowBlocked READ windowBlocked NOTIFY windowBlockedChanged)
    Q_PROPERTY(QVariantList attentionHistory READ attentionHistory NOTIFY attentionHistoryChanged)
    Q_PROPERTY(QStringList quickSelectBufferNames READ quickSelectBufferNames NOTIFY quickSelectBuffersChanged)
    Q_PROPERTY(bool contextHelpEnabled MEMBER m_contextHelpEnabled NOTIFY contextHelpEnabledChanged)

public:
    // Call after constructing QGuiApplication and selecting the desktop icon theme.
    static void initializeApplicationIcon();

    enum class Mode {
        Standalone,
        Embedded
    };

    explicit DesktopIntegration(TabModel *sessions, Mode mode = Mode::Standalone, QObject *parent = nullptr);

    void setWindow(QWindow *newWindow);
    [[nodiscard]] QWindow *window() const;
    [[nodiscard]] bool windowBlocked() const;
    void setSessionFocused(bool focused);
    Q_INVOKABLE void toggleFullScreen();
    Q_INVOKABLE bool hasAgentDashboard() const;
    [[nodiscard]] static bool canOpenUrl(const QUrl &url);
    Q_INVOKABLE void openUrl(const QUrl &url);
    Q_INVOKABLE void saveOutput(const QUrl &url, Kwi::TerminalSession *session);
    Q_INVOKABLE void printSelectedText(Kwi::TerminalSession *session, const QString &revision);
    Q_INVOKABLE QString selectionExportRevision(Kwi::TerminalSession *session);
    Q_INVOKABLE void exportOutput(const QUrl &url, Kwi::TerminalSession *session, bool structured, const QString &selectionRevision);
    Q_INVOKABLE QVariantMap reviewOutputWatchCaptures(Kwi::TerminalSession *session);
    Q_INVOKABLE void exportOutputWatchCaptures(const QUrl &url, Kwi::TerminalSession *session, const QString &revision);
    Q_INVOKABLE QVariantMap previewRedactedOutput(Kwi::TerminalSession *session, const QString &selectionRevision, const QStringList &terms);
    Q_INVOKABLE void exportRedactedOutput(const QUrl &url, Kwi::TerminalSession *session, bool structured, const QString &selectionRevision, const QStringList &terms);
    Q_INVOKABLE void dismissAlert(Kwi::TerminalSession *session);
    Q_INVOKABLE void openTabDirectory(Kwi::TerminalSession *session);
    Q_INVOKABLE void openCurrentDirectory(Kwi::TerminalSession *session);
    [[nodiscard]] Q_INVOKABLE QVariantMap reviewQuickSelectFile(Kwi::TerminalSession *session, const QString &text) const;
    Q_INVOKABLE bool openQuickSelectFile(Kwi::TerminalSession *session, const QString &text, const QString &expectedPath, const QString &editorId);
    [[nodiscard]] Q_INVOKABLE QUrl quickSelectUrlFromTemplate(const QString &urlTemplate, const QString &target, const QVariantMap &captures) const;
    [[nodiscard]] Q_INVOKABLE QVariantMap quickSelectCommandFromTemplate(const QString &program,
                                                                          const QVariantList &arguments,
                                                                          const QString &target,
                                                                          const QVariantMap &captures) const;
    [[nodiscard]] Q_INVOKABLE QString quickSelectHandlerPayloadPreview(const QVariantList &entries) const;
    Q_INVOKABLE void startQuickSelectMatcher(Kwi::TerminalView *terminal,
                                             Kwi::TerminalSession *session,
                                             const QString &commandLine,
                                             int requestId);
    Q_INVOKABLE bool runQuickSelectCommand(const QString &program, const QVariantList &arguments);
    Q_INVOKABLE bool runQuickSelectHandler(const QString &program, const QVariantList &arguments, const QVariantList &entries);
    Q_INVOKABLE bool storeQuickSelectBuffer(const QString &name, const QString &text);
    [[nodiscard]] Q_INVOKABLE QStringList quickSelectBufferNames() const;
    [[nodiscard]] Q_INVOKABLE QString quickSelectBuffer(const QString &name) const;
    Q_INVOKABLE void clearQuickSelectBuffers();
    [[nodiscard]] QString errorString() const;
    Q_INVOKABLE void clearError();
    [[nodiscard]] QVariantList attentionHistory() const;
    Q_INVOKABLE bool openAttentionEvent(const QString &id);
    Q_INVOKABLE bool removeAttentionEvent(const QString &id);
    Q_INVOKABLE void clearAttentionHistory();

Q_SIGNALS:
    void errorChanged();
    void windowBlockedChanged();
    void attentionHistoryChanged();
    void quickSelectBuffersChanged();
    void quickSelectMatcherFinished(int requestId, const QVariantList &hints, const QString &error);
    void contextHelpEnabledChanged();
    void contextHelpRequested();
    void bareAltReleased();
    void sessionActivationRequested(Kwi::TerminalSession *session);

private:
    bool eventFilter(QObject *object, QEvent *event) override;
    void notifyBell(TerminalSession *session);
    void notify(TerminalSession *session, const QString &event, const QString &title, const QString &text);
    void recordAttention(TerminalSession *session, const QString &event);
    void dismissNotification(TerminalSession *session);
    void dismissCurrentNotification(bool acknowledgeBell = true);
    void activateSession(TerminalSession *session, const QString &activationToken);
    void watchSession(TerminalSession *session);
    void setError(const QString &error);
    void launchHostCommand(const QString &program, const QStringList &arguments);

    TabModel *m_sessions;
    QPointer<QWindow> m_window{};
    QHash<TerminalSession *, QPointer<KNotification>> m_notifications{};
    QHash<int, QPointer<QProcess>> m_quickSelectMatcherProcesses{};
    struct AttentionEvent {
        QString id;
        QString kind;
        QString sessionId;
        QDateTime created;
    };
    QList<AttentionEvent> m_attentionHistory;
    QHash<QString, QString> m_quickSelectBuffers;
    QElapsedTimer m_lastNotification{};
    QString m_error{};
    bool m_sessionFocused;
    bool m_windowBlocked{false};
    bool m_contextHelpEnabled{false};
    bool m_bareAltPressed{false};
};
}
