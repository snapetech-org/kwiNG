// SPDX-FileCopyrightText: 2026 Eike Hein <hein@kde.org>
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

#include "DesktopIntegration.h"
#include "OutputSaveJob.h"
#include "TabModel.h"
#include "TerminalSession.h"
#include "settings/TerminalSettings.h"

#include <KIO/CommandLauncherJob>
#include <KIO/OpenFileManagerWindowJob>
#include <KIO/OpenUrlJob>
#include <KLocalizedString>
#include <KNotification>
#include <KSandbox>
#ifdef Q_OS_LINUX
#include <KWaylandExtras>
#endif
#include <KWindowSystem>
#include <QCryptographicHash>
#include <QBuffer>
#include <QFile>
#include <QImageReader>
#include <QImageWriter>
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
#include <QUrl>
#include <QVariantList>
#include <QVariantMap>
#include <QWindow>
#include <algorithm>
#include <utility>

namespace Kwi
{
namespace {
QString reviewedLocalFilePath(const QString &value)
{
    const QUrl url{value, QUrl::StrictMode};
    if (!url.isValid() || !url.isLocalFile() || !url.host().isEmpty()) return {};
    const QFileInfo file{url.toLocalFile()};
    if (!file.isAbsolute() || file.isSymLink() || !file.isFile()) return {};
    const auto canonical = file.canonicalFilePath();
    if (canonical.isEmpty()) return {};
    const auto data = QFileInfo(QStandardPaths::writableLocation(QStandardPaths::AppDataLocation)).canonicalFilePath();
    if (!data.isEmpty() && (canonical == data || canonical.startsWith(data + QLatin1Char('/')))) return {};
    return canonical;
}
}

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

    connect(sessions, &TabModel::currentSessionChanged, this, &DesktopIntegration::dismissCurrentNotification);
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
        connect(newWindow, &QWindow::activeChanged, this, &DesktopIntegration::dismissCurrentNotification);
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

    static const QRegularExpression pythonLine{QStringLiteral(R"(^\s*(?:File\s+)?["'](.+)["'],\s*line\s+([1-9]\d{0,8})\s*$)")};
    static const QRegularExpression lineSuffix{QStringLiteral(R"(^(.+):([1-9]\d{0,8})(?::([1-9]\d{0,8}))?$)")};
    const auto pythonMatch = pythonLine.match(candidate);
    const auto lineMatch = pythonMatch.hasMatch() ? QRegularExpressionMatch{} : lineSuffix.match(candidate);
    QString path = pythonMatch.hasMatch() ? pythonMatch.captured(1) : lineMatch.hasMatch() ? lineMatch.captured(1) : candidate;
    const int line = pythonMatch.hasMatch() ? pythonMatch.captured(2).toInt() : lineMatch.hasMatch() ? lineMatch.captured(2).toInt() : 0;
    const int column = lineMatch.hasMatch() && !lineMatch.captured(3).isEmpty() ? lineMatch.captured(3).toInt() : 0;
    if (path.size() >= 2 && (path.startsWith(QLatin1Char('"')) || path.startsWith(QLatin1Char('\''))) && path.back() == path.front()) {
        path = path.mid(1, path.size() - 2);
    }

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
            {QStringLiteral("line"), line},
            {QStringLiteral("column"), column},
            {QStringLiteral("editors"), editors}};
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

bool DesktopIntegration::canOpenLocalFile(const QString &url) const
{
    return !reviewedLocalFilePath(url).isEmpty();
}

QVariantMap DesktopIntegration::previewInlineMarkdownImage(TerminalSession *session, const QString &documentPath,
                                                           const QString &imageReference) const
{
    const auto reject = [](const QString &reason) {
        return QVariantMap{{QStringLiteral("ok"), false}, {QStringLiteral("error"), reason}};
    };
    if (!session || session->privatePane() || session->hasSshInfo() || !session->launchContainerId().isEmpty()) {
        return reject(i18n("Local image previews are unavailable for private, SSH, or container panes."));
    }
    if (documentPath.isEmpty() || documentPath.size() > 4096 || documentPath.contains(QChar::Null)
        || imageReference.isEmpty() || imageReference.size() > 4096 || imageReference.contains(QChar::Null)) {
        return reject(i18n("The image reference is empty or too long."));
    }

    QString workingDirectory = session->workingDirectory();
    if (workingDirectory.isEmpty()) workingDirectory = session->initialDirectory();
    const QFileInfo workingDirectoryInfo{workingDirectory};
    const QString canonicalWorkingDirectory = workingDirectoryInfo.canonicalFilePath();
    if (!workingDirectoryInfo.isAbsolute() || !workingDirectoryInfo.isDir() || canonicalWorkingDirectory.isEmpty()) {
        return reject(i18n("The local terminal directory is no longer available."));
    }

    QString sourcePath = documentPath;
    if (sourcePath.startsWith(QStringLiteral("~/")) || sourcePath.startsWith(QStringLiteral("~\\"))) {
        sourcePath = QDir::homePath() + sourcePath.mid(1);
    } else if (!QDir::isAbsolutePath(sourcePath)) {
        sourcePath = QDir(canonicalWorkingDirectory).filePath(sourcePath);
    }
    const QFileInfo sourceInfo{sourcePath};
    if (!sourceInfo.isAbsolute() || sourceInfo.isSymLink() || !sourceInfo.isFile() || !sourceInfo.isReadable()) {
        return reject(i18n("The inline Markdown source file is no longer available."));
    }
    const QString canonicalSourcePath = sourceInfo.canonicalFilePath();
    if (canonicalSourcePath.isEmpty()) {
        return reject(i18n("The inline Markdown source path cannot be resolved."));
    }

    QString imagePath;
    if (QDir::isAbsolutePath(imageReference)) {
        imagePath = imageReference;
    } else {
        const QUrl reference{imageReference, QUrl::TolerantMode};
        if (!reference.isValid() || reference.hasQuery() || reference.hasFragment()) {
            return reject(i18n("Only a local image path can be previewed."));
        }
        if (reference.isLocalFile()) {
            if (!reference.host().isEmpty()) return reject(i18n("Remote file URLs are not previewed."));
            imagePath = reference.toLocalFile();
        } else if (reference.scheme().isEmpty()) {
            const QString relativePath = QUrl::fromPercentEncoding(reference.path(QUrl::FullyEncoded).toUtf8());
            if (relativePath.isEmpty()) return reject(i18n("The image path is empty."));
            imagePath = QDir(QFileInfo(canonicalSourcePath).absolutePath()).filePath(relativePath);
        } else {
            return reject(i18n("Only a local image path can be previewed."));
        }
    }
    if (imagePath.startsWith(QStringLiteral("~/")) || imagePath.startsWith(QStringLiteral("~\\"))) {
        imagePath = QDir::homePath() + imagePath.mid(1);
    }

    constexpr qint64 MaxInlineImageBytes = 16 * 1024 * 1024;
    constexpr int MaxInlineImageDimension = 2048;
    constexpr qint64 MaxInlineImagePixels = 2 * 1024 * 1024;
    const QFileInfo imageInfo{imagePath};
    if (!imageInfo.isAbsolute() || imageInfo.isSymLink() || !imageInfo.isFile() || !imageInfo.isReadable()
        || imageInfo.size() <= 0 || imageInfo.size() > MaxInlineImageBytes) {
        return reject(i18n("The local image is missing, unreadable, linked, or larger than 16 MiB."));
    }
    const QString canonicalImagePath = imageInfo.canonicalFilePath();
    if (canonicalImagePath.isEmpty()) return reject(i18n("The local image path cannot be resolved."));
    QFile file{canonicalImagePath};
    if (!file.open(QIODevice::ReadOnly)) return reject(i18n("The local image could not be opened."));
    QByteArray bytes = file.read(MaxInlineImageBytes + 1);
    if (file.error() != QFileDevice::NoError || bytes.isEmpty() || bytes.size() > MaxInlineImageBytes || !file.atEnd()) {
        return reject(i18n("The local image changed or exceeded the preview limit."));
    }

    QBuffer input{&bytes};
    if (!input.open(QIODevice::ReadOnly)) return reject(i18n("The local image could not be decoded."));
    QImageReader reader{&input};
    reader.setDecideFormatFromContent(true);
    const QSize sourceSize = reader.size();
    if (!sourceSize.isValid() || sourceSize.width() <= 0 || sourceSize.height() <= 0
        || sourceSize.width() > MaxInlineImageDimension || sourceSize.height() > MaxInlineImageDimension
        || qint64(sourceSize.width()) * sourceSize.height() > MaxInlineImagePixels) {
        return reject(i18n("The local image dimensions exceed the preview limit."));
    }
    const QImage image = reader.read();
    if (image.isNull() || image.width() > MaxInlineImageDimension || image.height() > MaxInlineImageDimension
        || qint64(image.width()) * image.height() > MaxInlineImagePixels) {
        return reject(i18n("The local image could not be decoded within the preview limit."));
    }
    QByteArray encoded;
    QBuffer output{&encoded};
    if (!output.open(QIODevice::WriteOnly) || !QImageWriter(&output, QByteArrayLiteral("png")).write(image)) {
        return reject(i18n("The local image could not be prepared for the preview."));
    }
    const QString dataUrl = QStringLiteral("data:image/png;base64,%1").arg(QString::fromLatin1(encoded.toBase64()));
    return {{QStringLiteral("ok"), true}, {QStringLiteral("dataUrl"), dataUrl},
            {QStringLiteral("width"), image.width()}, {QStringLiteral("height"), image.height()}};
}

bool DesktopIntegration::openLocalFile(const QString &url)
{
    const auto path = reviewedLocalFilePath(url);
    if (path.isEmpty()) return false;
    openUrl(QUrl::fromLocalFile(path));
    return true;
}

bool DesktopIntegration::locateLocalFile(const QString &url)
{
    const auto path = reviewedLocalFilePath(url);
    if (path.isEmpty()) return false;
    auto *job = new KIO::OpenFileManagerWindowJob{this};
    job->setHighlightUrls({QUrl::fromLocalFile(path)});
    job->setUiDelegate(nullptr);
    connect(job, &KJob::result, this, [this](KJob *finished) {
        if (finished->error()) setError(i18n("Could not locate the file: %1", finished->errorString()));
    });
    job->start();
    return true;
}

void DesktopIntegration::notifyBell(TerminalSession *session)
{
    notify(session, QStringLiteral("bell"), i18n("Terminal Bell"), session->title());
}

void DesktopIntegration::notify(TerminalSession *session, const QString &event, const QString &title, const QString &text)
{
    if (!m_window || m_sessions->indexOf(session) < 0) return;
    const bool focused = m_sessionFocused && m_window->isActive() && m_sessions->currentSession() == session;
    if (focused && !session->settings()->notifyWhileFocused()) return;

    recordAttention(session, event);
    session->setAttention(true);
    if (!session->settings()->desktopNotificationEnabled(event)) return;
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

void DesktopIntegration::dismissCurrentNotification()
{
    if (m_sessionFocused && m_window && m_window->isActive()) {
        if (auto *session = m_sessions->currentSession()) {
            session->setAttention(false);
        }

        dismissNotification(m_sessions->currentSession());
    }
}

void DesktopIntegration::activateSession(TerminalSession *session, const QString &activationToken)
{
    const int index{m_sessions->indexOf(session)};

    if (!m_window || index < 0) {
        return;
    }

    m_sessions->activateSession(session);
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
