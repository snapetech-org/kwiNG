// SPDX-FileCopyrightText: 2026 Eike Hein <hein@kde.org>
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

#pragma once

#include <QElapsedTimer>
#include <QHash>
#include <QObject>
#include <QPointer>
#include <QString>
#include <QStringList>
#include <QUrl>
#include <QtQmlIntegration/qqmlintegration.h>

Q_MOC_INCLUDE("TerminalSession.h")

class KNotification;
class QEvent;
class QWindow;

namespace Kwi
{
class TabModel;
class TerminalSession;

class DesktopIntegration final : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Desktop services belong to their window or embedded host.")
    Q_PROPERTY(QString errorString READ errorString NOTIFY errorChanged)
    Q_PROPERTY(bool windowBlocked READ windowBlocked NOTIFY windowBlockedChanged)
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
    [[nodiscard]] static bool canOpenUrl(const QUrl &url);
    Q_INVOKABLE void openUrl(const QUrl &url);
    Q_INVOKABLE void saveOutput(const QUrl &url, Kwi::TerminalSession *session);
    Q_INVOKABLE void printSelectedText(Kwi::TerminalSession *session, const QString &revision);
    Q_INVOKABLE QString selectionExportRevision(Kwi::TerminalSession *session);
    Q_INVOKABLE void exportOutput(const QUrl &url, Kwi::TerminalSession *session, bool structured, const QString &selectionRevision);
    Q_INVOKABLE void dismissAlert(Kwi::TerminalSession *session);
    Q_INVOKABLE void openTabDirectory(Kwi::TerminalSession *session);
    Q_INVOKABLE void openCurrentDirectory(Kwi::TerminalSession *session);
    [[nodiscard]] QString errorString() const;
    Q_INVOKABLE void clearError();

Q_SIGNALS:
    void errorChanged();
    void windowBlockedChanged();
    void contextHelpEnabledChanged();
    void contextHelpRequested();
    void bareAltReleased();
    void sessionActivationRequested(Kwi::TerminalSession *session);

private:
    bool eventFilter(QObject *object, QEvent *event) override;
    void notifyBell(TerminalSession *session);
    void notify(TerminalSession *session, const QString &event, const QString &title, const QString &text);
    void dismissNotification(TerminalSession *session);
    void dismissCurrentNotification(bool acknowledgeBell = true);
    void activateSession(TerminalSession *session, const QString &activationToken);
    void watchSession(TerminalSession *session);
    void setError(const QString &error);
    void launchHostCommand(const QString &program, const QStringList &arguments);

    TabModel *m_sessions;
    QPointer<QWindow> m_window{};
    QHash<TerminalSession *, QPointer<KNotification>> m_notifications{};
    QElapsedTimer m_lastNotification{};
    QString m_error{};
    bool m_sessionFocused;
    bool m_windowBlocked{false};
    bool m_contextHelpEnabled{false};
    bool m_bareAltPressed{false};
};
}
