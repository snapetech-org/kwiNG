// SPDX-FileCopyrightText: 2026 Eike Hein <hein@kde.org>
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

#include "DesktopIntegration.h"
#include "OutputSaveJob.h"
#include "TabModel.h"
#include "TerminalSession.h"

#include <KIO/CommandLauncherJob>
#include <KIO/OpenUrlJob>
#include <KLocalizedString>
#include <KNotification>
#include <KSandbox>
#ifdef Q_OS_LINUX
#include <KWaylandExtras>
#endif
#include <KWindowSystem>
#include <QCryptographicHash>
#include <QPrintDialog>
#include <QPrinter>
#include <QTextDocument>
#include <QFontDatabase>
#include <QApplication>
#include <QDialog>
#include <QWidget>
#include <QDir>
#include <QEvent>
#include <QGuiApplication>
#include <QIcon>
#include <QKeyEvent>
#include <QProcess>
#include <QProcessEnvironment>
#include <QUrl>
#include <QWindow>
#include <utility>

namespace Kwi
{
void DesktopIntegration::initializeApplicationIcon()
{
    const QString resourcePath{QStringLiteral(":/icons")};

    // Append the bundled icons so the desktop theme takes precedence.
    if (!QIcon::themeSearchPaths().contains(resourcePath)) {
        QIcon::setThemeSearchPaths(QIcon::themeSearchPaths() << resourcePath);
    }

    if (!QIcon::fallbackSearchPaths().contains(resourcePath)) {
        QIcon::setFallbackSearchPaths(QIcon::fallbackSearchPaths() << resourcePath);
    }

    QGuiApplication::setWindowIcon(QIcon::fromTheme(QStringLiteral("io.github.snapetech_org.kwing")));
}

namespace
{
constexpr qsizetype maximumUrlLength{8192};
constexpr qsizetype maximumNotificationLength{8192};
constexpr qint64 notificationIntervalMs{2000};
}

DesktopIntegration::DesktopIntegration(TabModel *sessions, Mode mode, QObject *parent)
    : QObject{parent}
    , m_sessions{sessions}
    , m_sessionFocused{mode == Mode::Standalone}
{
    connect(sessions, &TabModel::sessionAdded, this, &DesktopIntegration::watchSession);

    const auto snapshot = sessions->sessionSnapshot();

    for (const auto &session : snapshot) {
        watchSession(session);
    }

    connect(sessions, &TabModel::sessionRemoved, this, &DesktopIntegration::dismissNotification);
    connect(sessions, &TabModel::sessionRemoved, this, [this](TerminalSession *session) {
        disconnect(session, nullptr, this, nullptr);
    });

    connect(sessions, &TabModel::currentSessionChanged, this, [this] {
        dismissCurrentNotification();
    });
}

void DesktopIntegration::watchSession(TerminalSession *session)
{
    connect(session, &TerminalSession::bell, this, [this, session] {
        notifyBell(session);
    });

    connect(session, &TerminalSession::notificationRequested, this, [this, session](const QString &title, const QString &body) {
        const QString text{title.isEmpty() ? body : title + QLatin1Char('\n') + body};
        notify(session, QStringLiteral("notification"), i18n("Terminal Notification"), text);
    });

    connect(session, &TerminalSession::activityDetected, this, [this, session] {
        notify(session, QStringLiteral("activity"), i18n("Terminal Activity"), i18n("New output in %1", session->title()));
    });

    connect(session, &TerminalSession::silenceDetected, this, [this, session] {
        notify(session,
               QStringLiteral("silence"),
               i18n("Terminal Silence"),
               i18np("No output in %2 for %1 second", "No output in %2 for %1 seconds", session->silenceSeconds(), session->title()));
    });
}

void DesktopIntegration::setWindow(QWindow *newWindow)
{
    if (m_window) {
        m_window->removeEventFilter(this);
        disconnect(m_window, nullptr, this, nullptr);
    }

    m_window = newWindow;
    m_bareAltPressed = false;
    if (m_windowBlocked) {
        m_windowBlocked = false;
        Q_EMIT windowBlockedChanged();
    }

    if (newWindow) {
        newWindow->installEventFilter(this);
        connect(newWindow, &QWindow::activeChanged, this, [this] {
            // Returning to the window alone does not identify the ringing tab.
            dismissCurrentNotification(false);
        });
    }
}

QWindow *DesktopIntegration::window() const
{
    return m_window;
}

bool DesktopIntegration::windowBlocked() const
{
    return m_windowBlocked;
}

bool DesktopIntegration::eventFilter(QObject *object, QEvent *event)
{
    if (object != m_window) {
        return QObject::eventFilter(object, event);
    }

    switch (event->type()) {
    case QEvent::WindowBlocked:
    case QEvent::WindowUnblocked:
        m_windowBlocked = event->type() == QEvent::WindowBlocked;
        m_bareAltPressed = false;
        Q_EMIT windowBlockedChanged();
        break;
    case QEvent::FocusOut:
    case QEvent::WindowDeactivate:
    case QEvent::MouseButtonPress:
    case QEvent::TouchBegin:
        m_bareAltPressed = false;
        break;
    case QEvent::ShortcutOverride:
    case QEvent::KeyPress: {
        const auto *key = static_cast<QKeyEvent *>(event);
        // Window shortcuts outside a modal Quick popup are suppressed. Only
        // claim F1 while the active workspace tool has opted in to help.
        if (m_contextHelpEnabled && !m_windowBlocked && key->key() == Qt::Key_F1 && key->modifiers() == Qt::NoModifier) {
            m_bareAltPressed = false;
            event->accept();
            if (event->type() == QEvent::KeyPress && !key->isAutoRepeat()) {
                Q_EMIT contextHelpRequested();
            }
            return true;
        }
        const bool bareAlt = key->key() == Qt::Key_Alt && !(key->modifiers() & ~Qt::AltModifier);
        if (!bareAlt || (event->type() == QEvent::KeyPress && !key->isAutoRepeat())) {
            m_bareAltPressed = bareAlt;
        }
        break;
    }
    case QEvent::KeyRelease: {
        const auto *key = static_cast<QKeyEvent *>(event);
        if (key->key() == Qt::Key_Alt && !key->isAutoRepeat() && std::exchange(m_bareAltPressed, false)) {
            Q_EMIT bareAltReleased();
        }
        break;
    }
    default:
        break;
    }

    return QObject::eventFilter(object, event);
}

void DesktopIntegration::setSessionFocused(bool focused)
{
    if (m_sessionFocused != focused) {
        m_sessionFocused = focused;
        dismissCurrentNotification();
    }
}

void DesktopIntegration::toggleFullScreen()
{
    if (!m_window) {
        return;
    }

    // Preserve Maximized when entering full screen so Wayland restores it on exit.
    auto states = m_window->windowStates();
    states.setFlag(Qt::WindowFullScreen, !states.testFlag(Qt::WindowFullScreen));
    m_window->setWindowStates(states);
}

QString DesktopIntegration::errorString() const
{
    return m_error;
}

void DesktopIntegration::clearError()
{
    if (!m_error.isEmpty()) {
        m_error.clear();

        Q_EMIT errorChanged();
    }
}

void DesktopIntegration::setError(const QString &error)
{
    if (m_error == error) {
        return;
    }

    m_error = error;

    Q_EMIT errorChanged();
}

void DesktopIntegration::saveOutput(const QUrl &url, TerminalSession *session)
{
    exportOutput(url, session, false, {});
}

void DesktopIntegration::printSelectedText(TerminalSession *session,const QString &revision)
{
    if (!session || m_sessions->indexOf(session)<0 || session->privatePane() || revision.isEmpty()) {
        setError(i18n("Print requires a reviewed non-private terminal selection.")); return;
    }
    const QString text=session->selectionText();
    if (text.isEmpty() || text.size()>1024*1024 ||
        QString::fromLatin1(QCryptographicHash::hash(text.toUtf8(),QCryptographicHash::Sha256).toHex())!=revision) {
        setError(i18n("Selection changed or exceeds the 1 Mi-character print limit. Select a smaller range and retry.")); return;
    }
    QPointer<TerminalSession> target(session);
    QPointer<DesktopIntegration> self(this);
    QPrinter printer(QPrinter::HighResolution);
    QPrintDialog dialog(&printer,QApplication::activeWindow());
    dialog.setWindowTitle(i18n("Print Selected Terminal Text"));
    (void)dialog.winId();
    if (dialog.windowHandle() && m_window) dialog.windowHandle()->setTransientParent(m_window);
    if (dialog.exec()!=QDialog::Accepted || !self) return;
    // The native dialog runs a nested event loop. Refuse changed/closed/private
    // context rather than printing reviewed text to an unexpected destination.
    if (!target || m_sessions->indexOf(target)<0 || target->privatePane() || target->selectionText()!=text) {
        setError(i18n("The selected terminal text changed while printing was reviewed. Nothing was sent.")); return;
    }
    QTextDocument document;
    document.setDefaultFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
    document.setPlainText(text);
    document.print(&printer);
}

QString DesktopIntegration::selectionExportRevision(TerminalSession *session)
{
    if (!session || m_sessions->indexOf(session) < 0) {
        setError(i18n("This terminal is no longer available."));
        return {};
    }
    const auto selection = session->selectionText().toUtf8();
    if (selection.isEmpty() || selection.size() > 8 * 1024 * 1024) {
        setError(i18n("Select nonempty text of at most 8 MiB to export. Use Save Output for larger history."));
        return {};
    }
    return QString::fromLatin1(QCryptographicHash::hash(selection, QCryptographicHash::Sha256).toHex());
}

void DesktopIntegration::exportOutput(const QUrl &url, TerminalSession *session, bool structured, const QString &selectionRevision)
{
    if (!session || m_sessions->indexOf(session) < 0) {
        setError(i18n("This terminal is no longer available."));

        return;
    }

    if (!url.isLocalFile() || (!url.host().isEmpty() && url.host() != QLatin1String("localhost")) || !QDir::isAbsolutePath(url.toLocalFile())) {
        setError(i18n("Choose a local file to save terminal output."));

        return;
    }

    const auto format = structured ? OutputSaveJob::Format::JsonLines : OutputSaveJob::Format::Text;
    OutputSaveJob *job = nullptr;
    if (!selectionRevision.isEmpty()) {
        const auto selection = session->selectionText().toUtf8();
        if (selection.isEmpty() || selection.size() > 8 * 1024 * 1024
            || QString::fromLatin1(QCryptographicHash::hash(selection, QCryptographicHash::Sha256).toHex()) != selectionRevision) {
            setError(i18n("The selected text changed before export. Select it again and retry."));
            return;
        }
        job = new OutputSaveJob{selection, url.toLocalFile(), format, this};
    } else {
        job = new OutputSaveJob{session->terminal(), url.toLocalFile(), format, this};
    }
    clearError();

    connect(job, &KJob::result, this, [this](KJob *finished) {
        if (finished->error()) {
            setError(i18n("Could not save terminal output: %1", finished->errorString()));
        }
    });

    job->start();
}

void DesktopIntegration::openTabDirectory(TerminalSession *session)
{
    const auto path = m_sessions->localTabDirectory(session);
    if (path.isEmpty()) {
        setError(i18n("The local directory is no longer available."));
        return;
    }
    openUrl(QUrl::fromLocalFile(QDir(path).absolutePath() + QLatin1Char('/')));
}

void DesktopIntegration::openCurrentDirectory(TerminalSession *session)
{
    if (!session || m_sessions->indexOf(session) < 0) {
        setError(i18n("This terminal is no longer available."));

        return;
    }

    const QString directory{session->workingDirectory()};

    if (directory.isEmpty() || (!KSandbox::isFlatpak() && !QDir(directory).exists())) {
        setError(i18n("The terminal's current folder is no longer available."));

        return;
    }

    // Keep this a directory launch even if the path is replaced before opening.
    const QUrl url{QUrl::fromLocalFile(directory.endsWith(QLatin1Char('/')) ? directory : directory + QLatin1Char('/'))};
    openUrl(url);
}

void DesktopIntegration::launchHostCommand(const QString &program, const QStringList &arguments)
{
    const auto launch = [this, program, arguments](const QString &token) {
        QProcess process{};
        process.setProgram(program);
        process.setArguments(arguments);

        if (!token.isEmpty()) {
            auto environment = QProcessEnvironment::systemEnvironment();
            environment.insert(QStringLiteral("XDG_ACTIVATION_TOKEN"), token);
            process.setProcessEnvironment(environment);
        }

        const auto context = KSandbox::makeHostContext(process);
        auto *job = new KIO::CommandLauncherJob{context.program, context.arguments, this};
        job->setStartupId(token.toUtf8());
        job->setUiDelegate(nullptr);
        clearError();

        connect(job, &KJob::result, this, [this](KJob *finished) {
            if (finished->error()) {
                setError(i18n("Could not launch the desktop application: %1", finished->errorString()));
            }
        });

        job->start();
    };

#ifdef Q_OS_LINUX
    if (m_window && KWindowSystem::isPlatformWayland()) {
        KWaylandExtras::xdgActivationToken(m_window, {}).then(this, launch);
        return;
    }
#endif
    launch({});
}

bool DesktopIntegration::canOpenUrl(const QUrl &url)
{
    return url.isValid() && !url.scheme().isEmpty() && url.toEncoded().size() <= maximumUrlLength;
}

void DesktopIntegration::openUrl(const QUrl &url)
{
    if (!canOpenUrl(url)) {
        return;
    }

    if (KSandbox::isFlatpak() && url.isLocalFile()) {
        // Host paths may be inaccessible to the file portal inside the sandbox.
        // kde-open uses the host's handler without executing the file.
        launchHostCommand(QStringLiteral("kde-open"), {url.toString(QUrl::FullyEncoded)});

        return;
    }

    auto *job = new KIO::OpenUrlJob{url, this};
    job->setRunExecutables(false);
    job->setUiDelegate(nullptr);
    clearError();

    connect(job, &KJob::result, this, [this](KJob *finished) {
        if (finished->error()) {
            setError(i18n("Could not open the link: %1", finished->errorString()));
        }
    });

    job->start();
}

void DesktopIntegration::notifyBell(TerminalSession *session)
{
    notify(session, QStringLiteral("bell"), i18n("Terminal Bell"), session->title());
}

void DesktopIntegration::notify(TerminalSession *session, const QString &event, const QString &title, const QString &text)
{
    if (!m_window || m_sessions->indexOf(session) < 0 || (m_sessionFocused && m_window->isActive() && m_sessions->currentSession() == session)) {
        return;
    }

    // Desktop popups may be coalesced or expire. Keep each pane's bell until focus.
    if (event == QStringLiteral("bell")) {
        session->markBellPending();
    } else {
        session->setAttention(true);
    }
    const bool monitoring{event == QStringLiteral("activity") || event == QStringLiteral("silence")};

    if (auto previous = m_notifications.value(session)) {
        if (!monitoring || previous->eventId() == event) {
            return;
        }

        dismissNotification(session);
    }

    if (!monitoring && m_lastNotification.isValid() && m_lastNotification.elapsed() < notificationIntervalMs) {
        return;
    }

    auto *notification = new KNotification{event, KNotification::CloseOnTimeout, this};
    notification->setComponentName(QStringLiteral("kwi"));
    notification->setIconName(QStringLiteral("io.github.snapetech_org.kwing"));
    notification->setTitle(title);
    notification->setText(text.left(maximumNotificationLength).toHtmlEscaped());
    notification->setUrgency(KNotification::NormalUrgency);
    const QPointer<TerminalSession> owner{session};

    connect(notification->addDefaultAction(i18n("Show Terminal")), &KNotificationAction::activated, this, [this, owner, notification] {
        if (owner) {
            activateSession(owner, notification->xdgActivationToken());
        }
    });

    m_notifications.insert(session, notification);
    m_lastNotification.start();
    notification->sendEvent();
}

void DesktopIntegration::dismissNotification(TerminalSession *session)
{
    if (const auto notification = m_notifications.take(session)) {
        notification->close();
    }
}

void DesktopIntegration::dismissAlert(TerminalSession *session)
{
    if (!session || m_sessions->indexOf(session) < 0) return;
    session->setAttention(false);
    dismissNotification(session);
}

void DesktopIntegration::dismissCurrentNotification(bool acknowledgeBell)
{
    if (m_sessionFocused && m_window && m_window->isActive()) {
        if (auto *session = m_sessions->currentSession()) {
            if (acknowledgeBell || !session->bellPending()) {
                session->setAttention(false);
            }
            dismissNotification(session);
        }
    }
}

void DesktopIntegration::activateSession(TerminalSession *session, const QString &activationToken)
{
    const int index{m_sessions->indexOf(session)};

    if (!m_window || index < 0) {
        return;
    }

    m_sessions->activateSession(session);
    session->setAttention(false);
    m_window->setWindowStates(m_window->windowStates() & ~Qt::WindowMinimized);
    m_window->setVisible(true);

#if defined(Q_OS_WIN) || defined(Q_OS_MACOS)
    Q_UNUSED(activationToken);
    m_window->raise();
    m_window->requestActivate();
#else
    if (!activationToken.isEmpty()) {
        KWindowSystem::setCurrentXdgActivationToken(activationToken);
    }
    KWindowSystem::activateWindow(m_window);
#endif

    Q_EMIT sessionActivationRequested(session);
}
}
