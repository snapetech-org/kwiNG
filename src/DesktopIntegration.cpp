// SPDX-FileCopyrightText: 2026 Eike Hein <hein@kde.org>
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

#include "DesktopIntegration.h"
#include "QuickSelectFileReference.h"
#include "QuickSelectUrlTemplate.h"
#include "OutputSaveJob.h"
#include "TabModel.h"
#include "TerminalSession.h"
#include "QuickSelectMatcher_p.h"
#include <TerminalView.h>
#include "settings/TerminalSettings.h"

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
#include <QFileInfo>
#include <QGuiApplication>
#include <QIcon>
#include <QKeyEvent>
#include <QList>
#include <QLocale>
#include <QProcess>
#include <QProcessEnvironment>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QTimer>
#include <QUrl>
#include <QVariantList>
#include <QVariantMap>
#include <QWindow>
#include <algorithm>
#include <memory>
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
constexpr qsizetype maximumOutputWatchCaptureExportBytes{1024 * 1024};

QByteArray outputWatchCaptureSnapshot(const TerminalSession *session)
{
    if (!session || session->privatePane()) return {};
    const auto captures = session->outputWatchCaptures();
    if (captures.isEmpty() || captures.size() > 32) return {};

    QStringList lines{QStringLiteral("kwiNG output-watch captures")};
    for (const auto &entry : captures) {
        const auto capture = entry.toMap();
        const auto ruleName = capture.value(QStringLiteral("ruleName")).toString().simplified().left(128);
        const auto capturedAt = capture.value(QStringLiteral("capturedAt")).toString().simplified().left(64);
        const auto text = capture.value(QStringLiteral("line")).toString().simplified().left(2048);
        const auto annotation = capture.value(QStringLiteral("annotation")).toString().simplified().left(1024);
        const auto matchedText = capture.value(QStringLiteral("match")).toString().simplified().left(512);
        if (ruleName.isEmpty() || text.isEmpty()) continue;
        const auto note = annotation.isEmpty() ? QString{} : QStringLiteral(" — ") + annotation
            + (matchedText.isEmpty() ? QString{} : QStringLiteral(" [") + matchedText + QLatin1Char(']'));
        lines.append(QStringLiteral("[%1] ").arg(capturedAt) + ruleName + QStringLiteral(": ") + text + note);
    }
    if (lines.size() < 2) return {};
    const auto bytes = (lines.join(QLatin1Char('\n')) + QLatin1Char('\n')).toUtf8();
    return bytes.size() <= maximumOutputWatchCaptureExportBytes ? bytes : QByteArray{};
}

struct QuickSelectEditor {
    QString id;
    QString label;
    QString executable;
};

const QList<QuickSelectEditor> &quickSelectEditors()
{
    static const QList<QuickSelectEditor> editors{
        {QStringLiteral("vscode"), i18nc("text editor", "Visual Studio Code"), QStringLiteral("code")},
        {QStringLiteral("vscode-insiders"), i18nc("text editor", "Visual Studio Code Insiders"), QStringLiteral("code-insiders")},
        {QStringLiteral("codium"), i18nc("text editor", "VSCodium"), QStringLiteral("codium")},
        {QStringLiteral("kate"), i18nc("text editor", "Kate"), QStringLiteral("kate")},
        {QStringLiteral("idea"), i18nc("IDE", "IntelliJ IDEA"), QStringLiteral("idea")},
        {QStringLiteral("pycharm"), i18nc("IDE", "PyCharm"), QStringLiteral("pycharm")},
        {QStringLiteral("goland"), i18nc("IDE", "GoLand"), QStringLiteral("goland")},
        {QStringLiteral("webstorm"), i18nc("IDE", "WebStorm"), QStringLiteral("webstorm")},
        {QStringLiteral("clion"), i18nc("IDE", "CLion"), QStringLiteral("clion")},
        {QStringLiteral("rider"), i18nc("IDE", "Rider"), QStringLiteral("rider")},
        {QStringLiteral("datagrip"), i18nc("IDE", "DataGrip"), QStringLiteral("datagrip")},
        {QStringLiteral("phpstorm"), i18nc("IDE", "PhpStorm"), QStringLiteral("phpstorm")},
    };

    return editors;
}

QVariantList availableQuickSelectEditors()
{
    QVariantList available;
    for (const auto &editor : quickSelectEditors()) {
        if (!QStandardPaths::findExecutable(editor.executable).isEmpty()) {
            available.append(QVariantMap{{QStringLiteral("id"), editor.id}, {QStringLiteral("label"), editor.label}});
        }
    }
    return available;
}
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
    connect(session, &TerminalSession::privatePaneChanged, this, [this, session] {
        if (!session->privatePane()) return;
        if (m_attentionHistory.removeIf([session](const auto &entry) { return entry.sessionId == session->id().toString(QUuid::WithoutBraces); }) > 0)
            Q_EMIT attentionHistoryChanged();
    });

    connect(session, &TerminalSession::bell, this, [this, session] {
        notifyBell(session);
    });

    connect(session, &TerminalSession::attentionNotificationRequested, this, [this, session](const QString &kind, const QString &title, const QString &body) {
        const QString text{title.isEmpty() ? body : title + QLatin1Char('\n') + body};
        notify(session, kind, title.isEmpty() ? i18n("Terminal Notification") : title, text);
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

QVariantList DesktopIntegration::attentionHistory() const
{
    QVariantList result;
    const auto sessions = m_sessions->sessionSnapshot();
    for (const auto &event : m_attentionHistory) {
        TerminalSession *owner = nullptr;
        for (const auto &session : sessions) {
            if (session && session->id().toString(QUuid::WithoutBraces) == event.sessionId) {
                owner = session;
                break;
            }
        }
        const auto kind = event.kind == QLatin1String("bell") ? i18n("Terminal bell")
            : event.kind == QLatin1String("activity") ? i18n("Output activity")
            : event.kind == QLatin1String("silence") ? i18n("Output went quiet")
            : event.kind == QLatin1String("command-failure") ? i18n("Shell command failed")
            : event.kind == QLatin1String("command-complete") ? i18n("Shell command finished")
            : event.kind == QLatin1String("process-exit") ? i18n("Process finished")
            : event.kind == QLatin1String("output-watch") ? i18n("Output watch matched")
            : i18n("Terminal notification");
        result.append(QVariantMap{{QStringLiteral("id"), event.id},
            {QStringLiteral("kind"), kind},
            {QStringLiteral("time"), QLocale().toString(event.created.toLocalTime(), QLocale::ShortFormat)},
            {QStringLiteral("target"), owner ? owner->title() : i18n("Pane no longer open")},
            {QStringLiteral("open"), owner != nullptr}});
    }
    return result;
}

bool DesktopIntegration::openAttentionEvent(const QString &id)
{
    const auto event = std::ranges::find_if(m_attentionHistory, [&](const auto &entry) { return entry.id == id; });
    if (event == m_attentionHistory.end()) return false;
    const auto sessions = m_sessions->sessionSnapshot();
    for (const auto &session : sessions) {
        if (session && session->id().toString(QUuid::WithoutBraces) == event->sessionId && !session->privatePane()) {
            activateSession(session, {});
            return true;
        }
    }
    return false;
}

bool DesktopIntegration::removeAttentionEvent(const QString &id)
{
    const auto removed = m_attentionHistory.removeIf([&](const auto &event) { return event.id == id; });
    if (removed > 0) Q_EMIT attentionHistoryChanged();
    return removed > 0;
}

void DesktopIntegration::clearAttentionHistory()
{
    if (m_attentionHistory.isEmpty()) return;
    m_attentionHistory.clear();
    Q_EMIT attentionHistoryChanged();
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

QVariantMap DesktopIntegration::reviewOutputWatchCaptures(TerminalSession *session)
{
    const auto reject = [this](const QString &error) {
        setError(error);
        return QVariantMap{{QStringLiteral("valid"), false}, {QStringLiteral("error"), error}};
    };
    if (!session || m_sessions->indexOf(session) < 0) {
        return reject(i18n("This terminal is no longer available."));
    }
    if (session->privatePane()) {
        return reject(i18n("Captured output export is unavailable in a private pane."));
    }
    const auto snapshot = outputWatchCaptureSnapshot(session);
    if (snapshot.isEmpty()) {
        return reject(i18n("There are no captured output-watch lines to export."));
    }
    clearError();
    return {{QStringLiteral("valid"), true},
            {QStringLiteral("preview"), QString::fromUtf8(snapshot)},
            {QStringLiteral("revision"), QString::fromLatin1(QCryptographicHash::hash(snapshot, QCryptographicHash::Sha256).toHex())}};
}

void DesktopIntegration::exportOutputWatchCaptures(const QUrl &url, TerminalSession *session, const QString &revision)
{
    if (!session || m_sessions->indexOf(session) < 0) {
        setError(i18n("This terminal is no longer available."));
        return;
    }
    if (session->privatePane()) {
        setError(i18n("Captured output export is unavailable in a private pane."));
        return;
    }
    if (!url.isLocalFile() || (!url.host().isEmpty() && url.host() != QLatin1String("localhost")) || !QDir::isAbsolutePath(url.toLocalFile())) {
        setError(i18n("Choose a local file to save captured output."));
        return;
    }
    const auto snapshot = outputWatchCaptureSnapshot(session);
    const auto currentRevision = QString::fromLatin1(QCryptographicHash::hash(snapshot, QCryptographicHash::Sha256).toHex());
    if (snapshot.isEmpty() || revision.isEmpty() || currentRevision != revision) {
        setError(i18n("Captured output changed after review. Review it again and retry."));
        return;
    }
    auto *job = new OutputSaveJob{snapshot, url.toLocalFile(), OutputSaveJob::Format::Text, this};
    clearError();
    connect(job, &KJob::result, this, [this](KJob *finished) {
        if (finished->error()) {
            setError(i18n("Could not save captured output: %1", finished->errorString()));
        }
    });
    job->start();
}

QVariantMap DesktopIntegration::previewRedactedOutput(TerminalSession *session, const QString &selectionRevision, const QStringList &terms)
{
    const auto reject = [this](const QString &error) {
        setError(error);
        return QVariantMap{{QStringLiteral("valid"), false}, {QStringLiteral("error"), error}};
    };

    if (!session || m_sessions->indexOf(session) < 0) {
        return reject(i18n("This terminal is no longer available."));
    }
    if (session->privatePane()) {
        return reject(i18n("Redacted export is unavailable in a private pane."));
    }
    if (terms.isEmpty() || !OutputSaveJob::validRedactionTerms(terms)) {
        return reject(i18n("Enter up to 16 unique literal terms, each at most 256 characters."));
    }

    QByteArray redacted;
    int replacements{0};
    bool truncated{false};
    if (!selectionRevision.isEmpty()) {
        const auto source = session->selectionText().toUtf8();
        if (source.isEmpty() || source.size() > 8 * 1024 * 1024
            || QString::fromLatin1(QCryptographicHash::hash(source, QCryptographicHash::Sha256).toHex()) != selectionRevision) {
            return reject(i18n("The selected text changed or exceeds the 8 MiB export limit. Review the selection again."));
        }
        constexpr qsizetype maximumPreviewBytes{8 * 1024};
        truncated = source.size() > maximumPreviewBytes;
        if (!OutputSaveJob::redactPreview(source.left(maximumPreviewBytes), terms, &redacted, &replacements)) {
            return reject(i18n("Redaction terms are invalid."));
        }
    } else {
        auto *terminal = session->terminal();
        if (!OutputSaveJob::previewHistory(terminal, terms, &redacted, &replacements, &truncated)) {
            return reject(i18n("Terminal history changed or could not be read. Preview it again."));
        }
    }

    clearError();
    return {{QStringLiteral("valid"), true},
            {QStringLiteral("preview"), QString::fromUtf8(redacted)},
            {QStringLiteral("replacements"), replacements},
            {QStringLiteral("truncated"), truncated}};
}

void DesktopIntegration::exportRedactedOutput(const QUrl &url, TerminalSession *session, bool structured, const QString &selectionRevision, const QStringList &terms)
{
    if (!session || m_sessions->indexOf(session) < 0) {
        setError(i18n("This terminal is no longer available."));
        return;
    }
    if (session->privatePane()) {
        setError(i18n("Redacted export is unavailable in a private pane."));
        return;
    }
    if (terms.isEmpty() || !OutputSaveJob::validRedactionTerms(terms)) {
        setError(i18n("Enter up to 16 unique literal terms, each at most 256 characters."));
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
        job = new OutputSaveJob{selection, url.toLocalFile(), format, terms, this};
    } else {
        job = new OutputSaveJob{session->terminal(), url.toLocalFile(), format, terms, this};
    }
    clearError();

    connect(job, &KJob::result, this, [this](KJob *finished) {
        if (finished->error()) {
            setError(i18n("Could not save redacted terminal output: %1", finished->errorString()));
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

QVariantMap DesktopIntegration::reviewQuickSelectFile(TerminalSession *session, const QString &text) const
{
    const auto reject = [](const QString &message) {
        return QVariantMap{{QStringLiteral("valid"), false}, {QStringLiteral("error"), message}};
    };

    if (!session || m_sessions->indexOf(session) < 0 || m_sessions->currentSession() != session) {
        return reject(i18n("The terminal changed. Open Quick Select again."));
    }
    if (session->privatePane()) {
        return reject(i18n("Opening a file from a private terminal is disabled."));
    }
    if (session->hasSshInfo() || !session->launchContainerId().isEmpty()) {
        return reject(i18n("This path belongs to an SSH or container terminal. kwiNG will not open a local file with the same name."));
    }

    const QString candidate = text.trimmed();
    if (candidate.isEmpty() || candidate.size() > 4096 || candidate.contains(QChar::Null)) {
        return reject(i18n("The selected path is empty or too long."));
    }

    const auto reference{parseQuickSelectFileReference(candidate)};
    QString path{reference.path};

    if (path.startsWith(QStringLiteral("~/")) || path.startsWith(QStringLiteral("~\\"))) {
        path = QDir::homePath() + path.mid(1);
    } else if (!QDir::isAbsolutePath(path)) {
        const QString workingDirectory = session->workingDirectory();
        if (workingDirectory.isEmpty() || !QDir::isAbsolutePath(workingDirectory) || !QFileInfo(workingDirectory).isDir()) {
            return reject(i18n("The terminal's local working directory is no longer available."));
        }
        path = QDir(workingDirectory).filePath(path);
    }

    const QFileInfo file{path};
    const QString canonicalPath = file.canonicalFilePath();
    if (canonicalPath.isEmpty() || !file.isFile() || !file.isReadable()) {
        return reject(i18n("The selected local file is missing, unreadable, or not a regular file."));
    }

    const QVariantList editors = availableQuickSelectEditors();
    if (editors.isEmpty()) {
        return reject(i18n("No supported line-aware editor was found. Install VS Code, VSCodium, Kate, or a JetBrains IDE and make its command available on PATH."));
    }

    return {{QStringLiteral("valid"), true},
            {QStringLiteral("path"), canonicalPath},
            {QStringLiteral("line"), reference.line},
            {QStringLiteral("column"), reference.column},
            {QStringLiteral("editors"), editors}};
}

QUrl DesktopIntegration::quickSelectUrlFromTemplate(const QString &urlTemplate, const QString &target, const QVariantMap &captures) const
{
    return resolveQuickSelectUrlTemplate(urlTemplate, target, captures);
}

QVariantMap DesktopIntegration::quickSelectCommandFromTemplate(const QString &program,
                                                               const QVariantList &arguments,
                                                               const QString &target,
                                                               const QVariantMap &captures) const
{
    QStringList stringArguments;
    stringArguments.reserve(arguments.size());
    for (const QVariant &argument : arguments) {
        stringArguments.append(argument.toString());
    }
    const auto invocation = resolveQuickSelectCommand(program, stringArguments, target, captures);
    return invocation.valid ? QVariantMap{{QStringLiteral("program"), invocation.program}, {QStringLiteral("arguments"), invocation.arguments}} : QVariantMap{};
}

QString DesktopIntegration::quickSelectHandlerPayloadPreview(const QVariantList &entries) const
{
    const QByteArray payload{quickSelectHandlerPayload(entries)};
    return payload.isEmpty() ? QString{} : QString::fromUtf8(payload);
}

void DesktopIntegration::startQuickSelectMatcher(TerminalView *terminal,
                                                 TerminalSession *session,
                                                 const QString &commandLine,
                                                 int requestId)
{
    const auto previousProcesses{m_quickSelectMatcherProcesses.values()};
    m_quickSelectMatcherProcesses.clear();
    for (const QPointer<QProcess> &previous : previousProcesses) {
        if (previous && previous->state() != QProcess::NotRunning) {
            previous->kill();
        }
    }
    const auto reject = [this, requestId](const QString &reason) {
        Q_EMIT quickSelectMatcherFinished(requestId, {}, reason);
    };
    if (windowBlocked() || !terminal || !session || terminal->session() != session || requestId < 0) {
        reject(i18n("The custom Quick Select matcher is unavailable for this pane."));
        return;
    }
    if (session->privatePane() || session->privilegeBoundary()) {
        reject(i18n("Custom Quick Select matchers cannot read private or privileged panes."));
        return;
    }

    const QuickSelectMatcherCommand command{parseQuickSelectMatcherCommand(commandLine)};
    if (!command.valid) {
        reject(i18n("Enter a valid matcher program and arguments in Quick Select settings."));
        return;
    }
    QString frameRevision;
    const QString screenText{terminal->quickSelectMatcherText(&frameRevision)};
    const QByteArray payload{quickSelectMatcherRequest(screenText)};
    if (payload.isEmpty()) {
        reject(i18n("The visible terminal text is empty, contains unsupported NUL data, or exceeds the 512 KiB matcher limit."));
        return;
    }

    auto *process = new QProcess{this};
    m_quickSelectMatcherProcesses.insert(requestId, process);
    process->setProgram(command.program);
    process->setArguments(command.arguments);
    process->setStandardErrorFile(QProcess::nullDevice());
    auto output = std::make_shared<QByteArray>();
    auto failure = std::make_shared<QString>();
    auto completed = std::make_shared<bool>(false);
    const QPointer<TerminalView> terminalGuard{terminal};
    const auto complete = [this, process, terminalGuard, requestId, frameRevision, output, failure, completed](const QString &requestedError = {}) {
        if (*completed) {
            return;
        }
        *completed = true;
        QVariantList hints;
        QString error{requestedError.isEmpty() ? *failure : requestedError};
        if (error.isEmpty()) {
            if (!terminalGuard) {
                error = i18n("The terminal pane closed before the matcher finished.");
            } else if (!terminalGuard->quickSelectMatcherHints(*output, frameRevision, &hints, &error)) {
                hints.clear();
            }
        }
        Q_EMIT quickSelectMatcherFinished(requestId, hints, error);
        if (m_quickSelectMatcherProcesses.value(requestId).data() == process) {
            m_quickSelectMatcherProcesses.remove(requestId);
        }
        process->deleteLater();
    };

    connect(process, &QProcess::started, process, [process, payload, failure] {
        if (process->write(payload) != payload.size()) {
            *failure = i18n("Could not send the visible text to the Quick Select matcher.");
            process->kill();
            return;
        }
        process->closeWriteChannel();
    });
    connect(session, &TerminalSession::privatePaneChanged, process, [process, session] {
        if (session->privatePane()) {
            process->kill();
        }
    });
    connect(session, &TerminalSession::privilegeChanged, process, [process, session] {
        if (session->privilegeBoundary()) {
            process->kill();
        }
    });
    connect(process, &QProcess::readyReadStandardOutput, process, [process, output, failure] {
        output->append(process->readAllStandardOutput());
        if (output->size() > QuickSelectMatcherMaximumPayloadBytes) {
            *failure = i18n("Quick Select matcher output exceeds 512 KiB.");
            process->kill();
        }
    });
    connect(process,
            qOverload<int, QProcess::ExitStatus>(&QProcess::finished),
            process,
            [process, output, failure, complete](int exitCode, QProcess::ExitStatus status) {
                output->append(process->readAllStandardOutput());
                if (output->size() > QuickSelectMatcherMaximumPayloadBytes && failure->isEmpty()) {
                    *failure = i18n("Quick Select matcher output exceeds 512 KiB.");
                }
                if (failure->isEmpty() && (status != QProcess::NormalExit || exitCode != 0)) {
                    *failure = i18n("The Quick Select matcher exited with an error.");
                }
                complete();
            });
    connect(process, &QProcess::errorOccurred, process, [process, complete](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart) {
            complete(i18n("Could not start the configured Quick Select matcher."));
        }
    });

    auto *timeout = new QTimer{process};
    timeout->setSingleShot(true);
    connect(timeout, &QTimer::timeout, process, [process, failure, complete] {
        *failure = i18n("The Quick Select matcher exceeded its 2 second time limit.");
        if (process->state() == QProcess::NotRunning) {
            complete();
        } else {
            process->kill();
        }
    });
    connect(process, qOverload<int, QProcess::ExitStatus>(&QProcess::finished), timeout, &QTimer::stop);

    timeout->start(2000);
    KSandbox::startHostProcess(*process, QIODevice::ReadWrite);
}

bool DesktopIntegration::runQuickSelectCommand(const QString &program, const QVariantList &arguments)
{
    if (windowBlocked() || program.isEmpty() || program.contains(QChar::Null) || arguments.size() > 64) {
        return false;
    }
    QStringList stringArguments;
    stringArguments.reserve(arguments.size());
    qsizetype totalLength{program.size()};
    for (const QVariant &argument : arguments) {
        const QString value = argument.toString();
        if (value.contains(QChar::Null)) {
            return false;
        }
        totalLength += value.size();
        if (totalLength > 32768) {
            return false;
        }
        stringArguments.append(value);
    }
    launchHostCommand(program, stringArguments);
    return true;
}

bool DesktopIntegration::runQuickSelectHandler(const QString &program, const QVariantList &arguments, const QVariantList &entries)
{
    if (windowBlocked() || program.isEmpty() || program.contains(QChar::Null) || arguments.size() > 64) {
        return false;
    }
    QStringList stringArguments;
    stringArguments.reserve(arguments.size());
    qsizetype totalLength{program.size()};
    for (const QVariant &argument : arguments) {
        const QString value = argument.toString();
        if (value.contains(QChar::Null)) {
            return false;
        }
        totalLength += value.size();
        if (totalLength > 32768) {
            return false;
        }
        stringArguments.append(value);
    }
    const QByteArray payload{quickSelectHandlerPayload(entries)};
    if (payload.isEmpty()) {
        return false;
    }

    auto *process = new QProcess{this};
    process->setProgram(program);
    process->setArguments(stringArguments);
    process->setStandardOutputFile(QProcess::nullDevice());
    process->setStandardErrorFile(QProcess::nullDevice());
    connect(process, &QProcess::started, process, [process, payload] {
        if (process->write(payload) != payload.size()) {
            process->kill();
            return;
        }
        process->closeWriteChannel();
    });
    connect(process, qOverload<int, QProcess::ExitStatus>(&QProcess::finished), process, [process] {
        process->deleteLater();
    });
    connect(process, &QProcess::errorOccurred, process, [process](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart) {
            process->deleteLater();
        }
    });
    KSandbox::startHostProcess(*process, QIODevice::ReadWrite);
    return true;
}

bool DesktopIntegration::storeQuickSelectBuffer(const QString &name, const QString &text)
{
    static const QRegularExpression validName{QStringLiteral("^[A-Za-z0-9_-]{1,64}$")};
    constexpr qsizetype maximumBuffers{16};
    constexpr qsizetype maximumBufferCharacters{32768};
    constexpr qsizetype maximumTotalBytes{256 * 1024};
    if (!validName.match(name).hasMatch() || text.isEmpty() || text.size() > maximumBufferCharacters
        || text.contains(QChar::Null)) {
        return false;
    }

    qsizetype totalBytes{text.toUtf8().size()};
    for (auto it = m_quickSelectBuffers.cbegin(); it != m_quickSelectBuffers.cend(); ++it) {
        if (it.key() != name) totalBytes += it.value().toUtf8().size();
    }
    if ((!m_quickSelectBuffers.contains(name) && m_quickSelectBuffers.size() >= maximumBuffers)
        || totalBytes > maximumTotalBytes) {
        return false;
    }

    if (m_quickSelectBuffers.value(name) != text) {
        m_quickSelectBuffers.insert(name, text);
        Q_EMIT quickSelectBuffersChanged();
    }
    return true;
}

QStringList DesktopIntegration::quickSelectBufferNames() const
{
    QStringList names = m_quickSelectBuffers.keys();
    std::sort(names.begin(), names.end(), [](const QString &left, const QString &right) {
        const int comparison = QString::compare(left, right, Qt::CaseInsensitive);
        return comparison == 0 ? left < right : comparison < 0;
    });
    return names;
}

QString DesktopIntegration::quickSelectBuffer(const QString &name) const
{
    return m_quickSelectBuffers.value(name);
}

void DesktopIntegration::clearQuickSelectBuffers()
{
    if (m_quickSelectBuffers.isEmpty()) return;
    m_quickSelectBuffers.clear();
    Q_EMIT quickSelectBuffersChanged();
}

bool DesktopIntegration::openQuickSelectFile(TerminalSession *session, const QString &text, const QString &expectedPath, const QString &editorId)
{
    const QVariantMap review = reviewQuickSelectFile(session, text);
    if (!review.value(QStringLiteral("valid")).toBool()) {
        setError(review.value(QStringLiteral("error")).toString());
        return false;
    }
    if (expectedPath.isEmpty() || review.value(QStringLiteral("path")).toString() != expectedPath) {
        setError(i18n("The resolved file changed after review. Review the target again before opening it."));
        return false;
    }

    const auto editor = std::find_if(quickSelectEditors().cbegin(), quickSelectEditors().cend(), [&editorId](const QuickSelectEditor &candidate) {
        return candidate.id == editorId;
    });
    if (editor == quickSelectEditors().cend()) {
        setError(i18n("Choose a supported editor from the review."));
        return false;
    }

    const QString executable = QStandardPaths::findExecutable(editor->executable);
    if (executable.isEmpty()) {
        setError(i18n("The selected editor is no longer available on PATH."));
        return false;
    }

    const QString path = review.value(QStringLiteral("path")).toString();
    const int line = review.value(QStringLiteral("line")).toInt();
    const int column = review.value(QStringLiteral("column")).toInt();
    QStringList arguments;
    if (editor->id.startsWith(QLatin1String("vscode")) || editor->id == QLatin1String("codium")) {
        if (line > 0) {
            QString location = path + QLatin1Char(':') + QString::number(line);
            if (column > 0) {
                location += QLatin1Char(':');
                location += QString::number(column);
            }
            arguments << QStringLiteral("--goto") << location;
        } else {
            arguments << path;
        }
    } else {
        if (line > 0) {
            arguments << QStringLiteral("--line") << QString::number(line);
            if (column > 0) {
                arguments << QStringLiteral("--column") << QString::number(column);
            }
        }
        arguments << path;
    }

    launchHostCommand(executable, arguments);
    return true;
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

bool DesktopIntegration::hasAgentDashboard() const
{
    return QFileInfo::exists(QStringLiteral("/run/snape-browser.sock"));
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
    if (!m_window || m_sessions->indexOf(session) < 0) return;
    const bool focused = m_sessionFocused && m_window->isActive() && m_sessions->currentSession() == session;
    if (focused && !session->notifyWhileFocused()) return;

    recordAttention(session, event);
    if (event == QStringLiteral("bell")) {
        session->markBellPending();
    } else {
        session->setAttention(true);
    }
    if (!session->desktopNotificationEnabled(event)) return;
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

void DesktopIntegration::recordAttention(TerminalSession *session, const QString &event)
{
    if (!session || session->privatePane()) return;
    const auto now = QDateTime::currentDateTimeUtc();
    const auto sessionId = session->id().toString(QUuid::WithoutBraces);
    const auto duplicate = std::ranges::find_if(m_attentionHistory, [&](const auto &entry) {
        return entry.sessionId == sessionId && entry.kind == event && entry.created.secsTo(now) < 3;
    });
    if (duplicate != m_attentionHistory.end()) return;
    m_attentionHistory.prepend({QUuid::createUuid().toString(QUuid::WithoutBraces), event, sessionId, now});
    constexpr qsizetype maxAttentionEvents = 100;
    if (m_attentionHistory.size() > maxAttentionEvents) m_attentionHistory.resize(maxAttentionEvents);
    Q_EMIT attentionHistoryChanged();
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
