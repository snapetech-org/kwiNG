// SPDX-FileCopyrightText: 2026 SnapeTech contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
#include "RemoteFiles.h"
#include "ResumableSftp.h"
#include "WorkflowStore.h"
#include <KIO/FileCopyJob>
#include <KIO/Global>
#include <KIO/ListJob>
#include <KIO/StatJob>
#include <KIO/TransferJob>
#include <KIO/StoredTransferJob>
#include <KIO/MkdirJob>
#include <KIO/SimpleJob>
#include <QDirIterator>
#include <KIO/UDSEntry>
#include <KJob>
#include <KLocalizedString>
#include <KProtocolInfo>
#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QFile>
#include <QJsonDocument>
#include <QJsonArray>
#include <QLockFile>
#include <QCryptographicHash>
#include <QSaveFile>
#include <QStandardPaths>
#include <QJsonObject>
#include <QTemporaryFile>
#include <QStringDecoder>
#include <QSet>
#include <QRegularExpression>
#include <QUuid>
#include <algorithm>


namespace Kwi
{
namespace
{
constexpr qsizetype MaxQueue = 128;
constexpr qsizetype MaxPreview = 128 * 1024;
constexpr qsizetype MaxJournal = 4 * 1024 * 1024;
bool safeName(const QString &name)
{
    return !name.isEmpty() && name != QLatin1String(".") && name != QLatin1String("..") && name.size() <= 255
        && !name.contains(QLatin1Char('/')) && !name.contains(QLatin1Char('\\')) && !name.contains(QLatin1Char(':')) && WorkflowStore::validText(name) && !name.contains(QLatin1Char('\n')) && !name.contains(QLatin1Char('\t'));
}
bool safeLocalName(const QString &name)
{
    if(!safeName(name))return false;
#ifdef Q_OS_WIN
    if(name.endsWith(QLatin1Char('.'))||name.endsWith(QLatin1Char(' '))
        ||name.contains(QRegularExpression(QStringLiteral("[<>\"|?*]"))))return false;
    const auto base=name.section(QLatin1Char('.'),0,0);
    if(QRegularExpression(QStringLiteral("^(CON|PRN|AUX|NUL|COM[1-9¹²³]|LPT[1-9¹²³])$"),QRegularExpression::CaseInsensitiveOption).match(base).hasMatch())return false;
#endif
    return true;
}
bool editableText(const QString &text)
{
    for(const auto ch:text){
        const auto c=ch.unicode();
        if((c<32&&c!='\n'&&c!='\r'&&c!='\t')||(c>=127&&c<=159))return false;
    }
    return true;
}
bool editableDocument(const QString &text, const QByteArray &bytes)
{
    const auto normalized = QByteArray(bytes).replace("\r\n", "");
    return editableText(text) && !normalized.contains('\r') && !(bytes.contains("\r\n") && normalized.contains('\n'));
}
bool safePath(const QString &path)
{
    return path.startsWith(QLatin1Char('/')) && path.size() <= 4096 && WorkflowStore::validText(path)
        && !path.contains(QLatin1Char('\n')) && !path.contains(QLatin1Char('\t'));
}
bool regular(const KIO::UDSEntry &entry)
{
    return !entry.isLink() && (entry.numberValue(KIO::UDSEntry::UDS_FILE_TYPE) & 0170000) == 0100000;
}
bool sameVersion(const KIO::UDSEntry &entry, qint64 size, qint64 modified)
{
    return regular(entry) && entry.numberValue(KIO::UDSEntry::UDS_SIZE, -1) == size
        && entry.numberValue(KIO::UDSEntry::UDS_MODIFICATION_TIME, -1) == modified;
}
QString display(const QUrl &url)
{
    return url.isLocalFile() ? url.toLocalFile() : url.toDisplayString(QUrl::RemovePassword);
}
}
RemoteFiles::RemoteFiles(QObject *parent) : QObject(parent)
{
    m_retryTimer.setSingleShot(true);
    connect(&m_retryTimer, &QTimer::timeout, this, [this] {
        if (m_retryEnabled && !m_directory.isEmpty() && !editing() && !planning() && !m_running) browse(m_directory, true);
    });
}
void RemoteFiles::setAutoReconnect(bool enabled)
{
    m_retryEnabled = enabled;
    if (!enabled) m_retryTimer.stop();
    Q_EMIT changed();
}
RemoteFiles::~RemoteFiles()
{
    if(m_stream)m_stream->cancel();
    kill(m_listing);
    kill(m_preview);
    kill(m_transfer);
    kill(m_edit);
    kill(m_plan);
}
bool RemoteFiles::available() const { return KProtocolInfo::isKnownProtocol(QStringLiteral("sftp")); }
bool RemoteFiles::listing() const { return !m_listing.isNull(); }
bool RemoteFiles::previewing() const { return !m_preview.isNull(); }
QString RemoteFiles::endpoint() const
{
    return m_directory.isEmpty() ? QString{} : m_directory.toDisplayString(QUrl::RemovePath | QUrl::RemovePassword);
}
QUrl RemoteFiles::directoryUrl(const QString &destination, int port, const QString &directory)
{
    if (!WorkflowStore::validDestination(destination) || !destination.contains(QLatin1Char('@')) || port < 1 || port > 65535 || !safePath(directory)) return {};
    const auto at = destination.indexOf(QLatin1Char('@'));
    QUrl url;
    url.setScheme(QStringLiteral("sftp"));
    url.setUserName(destination.left(at));
    url.setHost(destination.mid(at + 1));
    url.setPort(port);
    url.setPath(directory, QUrl::DecodedMode);
    return url.isValid() && !url.host().isEmpty() && url.password().isEmpty() ? url : QUrl{};
}
QUrl RemoteFiles::childUrl(const QUrl &parent, const QString &name)
{
    if (parent.scheme() != QLatin1String("sftp") || !parent.isValid() || parent.host().isEmpty()
        || !parent.password().isEmpty() || !safePath(parent.path()) || !safeName(name)) return {};
    auto result = parent;
    const auto directory = parent.path();
    result.setPath(directory + (directory.endsWith(QLatin1Char('/')) ? QString{} : QStringLiteral("/")) + name, QUrl::DecodedMode);
    return result.isValid() && safePath(result.path()) ? result : QUrl{};
}
bool RemoteFiles::reject(const QString &message)
{
    m_message = message;
    Q_EMIT changed();
    return false;
}
void RemoteFiles::kill(QPointer<KJob> &job)
{
    auto *target = job.data();
    job.clear();
    if (target) {
        target->disconnect(this);
        target->kill(KJob::Quietly);
    }
}
bool RemoteFiles::connectDirectory(const QString &destination, int port, const QString &directory)
{
    if (m_running || !m_queue.isEmpty()) return reject(i18n("Finish or remove the transfer queue before changing hosts."));
    if (!available()) return reject(i18n("The KDE SFTP worker is unavailable. Install the SFTP provider or use the interactive SFTP console."));
    const auto url = directoryUrl(destination, port, directory);
    if (url.isEmpty()) return reject(i18n("Enter an explicit user@host, valid port and absolute remote directory."));
    if (!m_directory.isEmpty() && m_directory.toString(QUrl::RemovePath) != url.toString(QUrl::RemovePath)) disconnectRemote();
    return browse(url);
}
bool RemoteFiles::listPage(const QString &filter, bool hidden, const QString &cursor, bool previous)
{
    return restorePage(m_directory.path(), filter, hidden, cursor, previous);
}
bool RemoteFiles::restorePage(const QString &path, const QString &filter, bool hidden, const QString &cursor, bool previous)
{
    if (m_directory.isEmpty() || !safePath(path) || editing() || planning()) return false;
    auto url = m_directory;
    url.setPath(path, QUrl::DecodedMode);
    m_page = DirectoryPage(filter, hidden, cursor, previous);
    return browse(url, false, true);
}
bool RemoteFiles::navigate(const QString &directory)
{
    if (m_directory.isEmpty() || !safePath(directory)) return reject(i18n("Enter an absolute remote directory."));
    auto url = m_directory;
    url.setPath(directory, QUrl::DecodedMode);
    return browse(url);
}
bool RemoteFiles::openFolder(const QString &name)
{
    const auto entry = findEntry(name);
    const auto url = childUrl(m_directory, name);
    return entry.value(QStringLiteral("directory")).toBool() && !entry.value(QStringLiteral("link")).toBool() && !url.isEmpty() && browse(url);
}
bool RemoteFiles::goParent()
{
    if (m_directory.isEmpty() || m_directory.path() == QLatin1String("/")) return false;
    const auto path = m_directory.path().chopped(m_directory.path().endsWith(QLatin1Char('/')) ? 1 : 0);
    return navigate(path.left(qMax<qsizetype>(1, path.lastIndexOf(QLatin1Char('/')))));
}
void RemoteFiles::cancelListing()
{
    m_retryTimer.stop();
    kill(m_listing);
    m_entries.clear();
    m_listReady = false;
    m_page.clear();
    m_message = i18n("Directory request cancelled.");
    Q_EMIT changed();
}
bool RemoteFiles::browse(const QUrl &url, bool retry, bool preservePage)
{
    if (editing() || planning()) return reject(i18n("Wait for the remote save or folder review to finish."));
    m_retryTimer.stop();
    if (!retry) m_attempts = 0;
    kill(m_listing);
    cancelPreview();
    if (!preservePage && url != m_directory) m_page = DirectoryPage();
    m_page.clear();
    m_directory = url;
    m_entries.clear();
    m_listReady = false;
    m_message = i18n("Requesting remote directory…");
    auto *job = KIO::listDir(url, KIO::HideProgressInfo);
    job->setRedirectionHandlingEnabled(false);
    m_listing = job;
    connect(job, &KIO::ListJob::redirection, this, [this](KIO::Job *, const QUrl &) {
        cancelListing();
        reject(i18n("The provider redirected the request. Enter the explicit resolved host and directory."));
    });
    connect(job, &KIO::ListJob::entries, this, [this](KIO::Job *, const KIO::UDSEntryList &entries) {
        for (const auto &entry : entries) {
            const auto name = entry.stringValue(KIO::UDSEntry::UDS_NAME);
            if (!safeName(name)) continue;
            m_page.add(name, entry.isDir(), QVariantMap{{QStringLiteral("name"), name}, {QStringLiteral("directory"), entry.isDir()},
                {QStringLiteral("link"), entry.isLink()}, {QStringLiteral("file"), regular(entry)},
                {QStringLiteral("size"), entry.numberValue(KIO::UDSEntry::UDS_SIZE, -1)},
                {QStringLiteral("modified"), entry.numberValue(KIO::UDSEntry::UDS_MODIFICATION_TIME, -1)}});
        }
    });
    connect(job, &KJob::result, this, [this](KJob *completed) {
        m_listing.clear();
        if (completed->error()) {
            m_entries.clear();
            m_message = completed->errorString();
            // Only retry read-only directory requests after transport failures.
            if (m_retryEnabled && !m_running && m_attempts < 3
                && (completed->error() == KIO::ERR_CONNECTION_BROKEN || completed->error() == KIO::ERR_CANNOT_CONNECT
                    || completed->error() == KIO::ERR_SERVER_TIMEOUT)) {
                const int seconds = 1 << m_attempts++;
                m_message = i18n("Connection lost. Retrying the directory in %1 seconds (attempt %2 of 3).", seconds, m_attempts);
                m_retryTimer.start(seconds * 1000);
            }
        } else {
            m_attempts = 0;
            m_listReady = true;
            if (!m_journalLock) openJournal();
            m_entries = m_page.entries();
            m_message = i18n("%1 entries on this page, %2 matching in this folder.", m_entries.size(), m_page.info().value(QStringLiteral("total")).toLongLong());
        }
        Q_EMIT changed();
    });
    Q_EMIT changed();
    return true;
}
const QVariantMap RemoteFiles::findEntry(const QString &name) const
{
    if (!m_listReady) return {};
    for (const auto &value : m_entries) {
        const auto entry = value.toMap();
        if (entry.value(QStringLiteral("name")).toString() == name) return entry;
    }
    return {};
}
void RemoteFiles::cancelPreview()
{
    if (editing()) return;
    kill(m_preview);
    cancelComparison();
    m_originalBytes.clear(); m_editReady = false; m_editUrl.clear();
    m_previewBytes.clear(); m_previewText.clear(); m_previewName.clear();
    Q_EMIT changed();
}
bool RemoteFiles::preview(const QString &name)
{
    if (editing() || planning()) return false;
    const auto entry = findEntry(name);
    if (!entry.value(QStringLiteral("file")).toBool() || entry.value(QStringLiteral("size")).toLongLong() < 0
        || entry.value(QStringLiteral("size")).toLongLong() > MaxPreview) return reject(i18n("Only regular files up to 128 KiB can be previewed."));
    const auto url = childUrl(m_directory, name);
    if (url.isEmpty()) return false;
    cancelPreview();
    m_previewName = name;
    auto *job = KIO::get(url, KIO::NoReload, KIO::HideProgressInfo);
    job->setRedirectionHandlingEnabled(false);
    m_preview = job;
    connect(job, &KIO::TransferJob::redirection, this, [this](KIO::Job *, const QUrl &) {
        cancelPreview();
        reject(i18n("Unexpected preview redirection."));
    });
    connect(job, &KIO::TransferJob::data, this, [this](KIO::Job *, const QByteArray &bytes) {
        if (bytes.size() > MaxPreview - m_previewBytes.size()) {
            cancelPreview();
            reject(i18n("Remote content exceeded the preview limit."));
        } else m_previewBytes += bytes;
    });
    connect(job, &KJob::result, this, [this](KJob *completed) {
        m_preview.clear();
        if (completed->error()) {
            m_previewName.clear();
            m_message = completed->errorString();
        } else {
            QStringDecoder decode(QStringDecoder::Utf8, QStringConverter::Flag::Stateless);
            const QString text = decode(m_previewBytes);
            if (decode.hasError() || m_previewBytes.contains('\0')) {
                m_previewName.clear();
                m_message = i18n("This file is not supported UTF-8 text.");
            } else {
                // Use Qt's editor line endings for dirty checks. Keep the exact
                // source bytes for stale-write checks and encoding on save.
                m_previewText = QString(text).replace(QStringLiteral("\r\n"), QStringLiteral("\n"));
                m_originalBytes = m_previewBytes;
                m_editUrl = childUrl(m_directory, m_previewName);
                m_editReady = editableDocument(text, m_originalBytes);
            }
        }
        m_previewBytes.clear();
        Q_EMIT changed();
    });
    Q_EMIT changed();
    return true;
}
void RemoteFiles::editFailed(const QString &message)
{
    m_edit.clear(); m_compareBytes.clear();
    if (m_comparing) {
        m_comparing = false;
        reject(message);
        Q_EMIT comparisonFinished(false, {}, false, message);
        return;
    }
    reject(message);
    Q_EMIT editFinished(false, message);
}
bool RemoteFiles::compareText()
{
    if (!editable() || m_running || listing() || planning() || m_editUrl.isEmpty()) {
        return reject(i18n("Wait for the other operation to finish before comparing."));
    }
    cancelComparison();
    m_comparing = true;
    return checkText(m_editUrl, {}, TextOperation::Compare);
}
void RemoteFiles::cancelComparison()
{
    // Never interrupt an upload or clear the bytes of an in-flight save.
    if (!m_comparing && !m_reviewText) return;
    m_reviewText.reset();
    m_compareBytes.clear();
    if (m_comparing) {
        kill(m_edit);
        m_comparing = false;
        m_message = i18n("Comparison cancelled. Your draft is unchanged.");
        Q_EMIT changed();
    }
}
bool RemoteFiles::loadComparison()
{
    if (!editable() || !m_reviewText || m_editUrl != childUrl(m_directory, m_previewName)) return false;
    m_originalBytes = m_compareBytes;
    m_previewText = *m_reviewText;
    cancelComparison();
    m_message = i18n("Loaded the reviewed snapshot. Saving will check the server again.");
    Q_EMIT changed();
    return true;
}
bool RemoteFiles::saveText(const QString &name, const QString &text, bool replace, bool confirmed)
{
    if (!confirmed || !editable() || m_running || listing() || planning())
        return reject(i18n("Wait for other operations to finish and review the destination before saving."));
    const auto target = childUrl(m_directory, name);
    QByteArray bytes = text.toUtf8();
    if (target.isEmpty() || bytes.size() > MaxPreview || !text.isValidUtf16() || !editableDocument(text, bytes) || bytes.contains('\0')
        || (replace ? target != m_editUrl : !findEntry(name).isEmpty() || target == m_editUrl))
        return reject(i18n("Choose a new sibling name or explicitly review replacement of the opened file (128 KiB maximum)."));
    // Preserve a UTF-8 BOM and consistent CRLF line endings from the reviewed file.
    if (m_originalBytes.startsWith("\xef\xbb\xbf") && !bytes.startsWith("\xef\xbb\xbf")) bytes.prepend("\xef\xbb\xbf");
    if (m_originalBytes.contains("\r\n") && !QByteArray(m_originalBytes).replace("\r\n", "").contains('\n'))
        bytes.replace("\r\n", "\n").replace("\n", "\r\n");
    if (bytes.size() > MaxPreview) return reject(i18n("The encoded text exceeds 128 KiB. Shorten the draft or copy it before closing."));
    cancelComparison();
    return checkText(target, bytes, replace ? TextOperation::Replace : TextOperation::Create);
}
bool RemoteFiles::checkText(const QUrl &target, const QByteArray &bytes, TextOperation operation)
{
    auto *stat = KIO::stat(target, KIO::StatJob::DestinationSide, KIO::StatDefaultDetails, KIO::HideProgressInfo);
    stat->setRedirectionHandlingEnabled(false); m_edit = stat;
    connect(stat, &KIO::StatJob::redirection, this, [this](KIO::Job *, const QUrl &) {
        kill(m_edit); editFailed(i18n("Unexpected remote file redirection."));
    });
    connect(stat, &KJob::result, this, [this, stat, target, bytes, operation](KJob *done) {
        if (operation == TextOperation::Create) {
            if (done->error() == KIO::ERR_DOES_NOT_EXIST) putText(target, bytes, false, 0600);
            else editFailed(i18n("New destination already exists or cannot be verified."));
            return;
        }
        const auto entry = stat->statResult();
        const auto size = entry.numberValue(KIO::UDSEntry::UDS_SIZE, -1);
        if (done->error() || !regular(entry) || size < 0 || size > MaxPreview) {
            editFailed(i18n("Cannot verify a regular server file up to 128 KiB. Your draft is unchanged.")); return;
        }
        if (operation == TextOperation::Replace && size != m_originalBytes.size()) {
            editFailed(i18n("The remote file changed. Compare versions or save a new copy.")); return;
        }
        const auto mode = static_cast<int>(entry.numberValue(KIO::UDSEntry::UDS_ACCESS, 0600)) & 0777;
        auto *get = KIO::get(target, KIO::Reload, KIO::HideProgressInfo);
        get->setRedirectionHandlingEnabled(false); m_edit = get; m_compareBytes.clear();
        connect(get, &KIO::TransferJob::redirection, this, [this](KIO::Job *, const QUrl &) {
            kill(m_edit); editFailed(i18n("Unexpected comparison redirection."));
        });
        connect(get, &KIO::TransferJob::data, this, [this](KIO::Job *, const QByteArray &data) {
            if (data.size() > MaxPreview - m_compareBytes.size()) {
                kill(m_edit); editFailed(i18n("The opened file changed or exceeds the edit limit."));
            } else m_compareBytes += data;
        });
        connect(get, &KJob::result, this, [this, target, bytes, mode, size, operation](KJob *result) {
            if (result->error() || m_compareBytes.size() != size) {
                editFailed(i18n("Could not read a consistent server file. Try comparing again.")); return;
            }
            if (operation == TextOperation::Compare) {
                QStringDecoder decode(QStringDecoder::Utf8, QStringConverter::Flag::Stateless);
                QString text = decode(m_compareBytes);
                if (decode.hasError() || !editableDocument(text, m_compareBytes)) {
                    editFailed(i18n("The server file is no longer editable UTF-8 text. Your draft is unchanged.")); return;
                }
                const bool different = m_compareBytes != m_originalBytes;
                m_reviewText = text.replace(QStringLiteral("\r\n"), QStringLiteral("\n"));
                m_comparing = false;
                m_edit.clear();
                m_message = different ? i18n("The server file changed since you opened it.") : i18n("The server file matches the opened version.");
                Q_EMIT changed();
                Q_EMIT comparisonFinished(true, text, different, m_message);
                return;
            }
            if (m_compareBytes != m_originalBytes) {
                editFailed(i18n("Remote contents changed since opening. Compare versions or save a new copy.")); return;
            }
            m_compareBytes.clear();
            putText(target, bytes, true, mode);
        });
    });
    m_message = m_comparing ? i18n("Reading the latest server file…") : i18n("Checking the reviewed remote destination…");
    Q_EMIT changed();
    return true;
}
void RemoteFiles::putText(const QUrl &target, QByteArray bytes, bool replace, int permissions)
{
    // Stage next to the destination and use only a server rename. Never delete the original or fall back to direct overwrite.
    const auto stage = childUrl(m_directory, QStringLiteral(".kwing-edit-") + QUuid::createUuid().toString(QUuid::WithoutBraces));
    auto *put = KIO::storedPut(bytes, stage, permissions, KIO::HideProgressInfo);
    put->setRedirectionHandlingEnabled(false); m_edit = put;
    connect(put, &KIO::TransferJob::redirection, this, [this](KIO::Job *, const QUrl &) {
        kill(m_edit); editFailed(i18n("Unexpected edit upload redirection."));
    });
    connect(put, &KJob::result, this, [this, target, stage, replace](KJob *done) {
        if (done->error()) { editFailed(i18n("Staging failed. Check for a partial file at %1.", display(stage))); return; }
        if(!replace){renameStage(stage,target,false);return;}
        // Compare again after staging, narrowing (but not eliminating) the
        // window between a reviewed revision and the server-side rename.
        auto *stat=KIO::stat(target,KIO::StatJob::DestinationSide,KIO::StatDefaultDetails,KIO::HideProgressInfo);
        stat->setRedirectionHandlingEnabled(false);m_edit=stat;
        const auto conflict=[this,stage]{editFailed(i18n("Original changed after staging. Review the staged copy at %1; replacement was refused.",display(stage)));};
        connect(stat,&KIO::StatJob::redirection,this,[this,conflict](KIO::Job *,const QUrl &){kill(m_edit);conflict();});
        connect(stat,&KJob::result,this,[this,stat,target,stage,conflict](KJob *result){
            if(result->error()||!regular(stat->statResult())||stat->statResult().numberValue(KIO::UDSEntry::UDS_SIZE,-1)!=m_originalBytes.size()){conflict();return;}
            auto *get=KIO::get(target,KIO::Reload,KIO::HideProgressInfo);
            get->setRedirectionHandlingEnabled(false);m_edit=get;m_compareBytes.clear();
            connect(get,&KIO::TransferJob::redirection,this,[this,conflict](KIO::Job *,const QUrl &){kill(m_edit);conflict();});
            connect(get,&KIO::TransferJob::data,this,[this,conflict](KIO::Job *,const QByteArray &data){
                if(data.size()>MaxPreview-m_compareBytes.size()){kill(m_edit);conflict();}
                else m_compareBytes+=data;
            });
            connect(get,&KJob::result,this,[this,stage,target,conflict](KJob *done){
                if(done->error()||m_compareBytes!=m_originalBytes){conflict();return;}
                m_compareBytes.clear();renameStage(stage,target,true);
            });
        });
    });
    m_message = i18n("Uploading the reviewed edit to a new sibling, then requesting server rename."); Q_EMIT changed();
}
void RemoteFiles::renameStage(const QUrl &stage,const QUrl &target,bool replace)
{
    auto *rename=KIO::rename(stage,target,KIO::JobFlags(KIO::HideProgressInfo)|(replace?KIO::JobFlags(KIO::Overwrite):KIO::JobFlags{}));
    rename->setRedirectionHandlingEnabled(false);m_edit=rename;
    connect(rename,&KJob::result,this,[this,stage](KJob *completed){
        if(completed->error()){editFailed(i18n("Server rename failed. The reviewed edit is staged at %1; inspect it before retrying.",display(stage)));return;}
        m_edit.clear();m_editReady=false;m_originalBytes.clear();m_previewText.clear();m_previewName.clear();
        const auto directory=m_directory;browse(directory);
        m_message=i18n("Remote edit saved; refreshing the directory.");Q_EMIT changed();
        Q_EMIT editFinished(true, m_message);
    });
}
bool RemoteFiles::enqueueTree(QList<Transfer> plan)
{
    if (!queueAvailable()) return reject(i18n("Saved transfer queue unavailable; see recovery status."));
    if (plan.isEmpty() || m_queue.size() + plan.size() > MaxQueue || m_running || editing()) return reject(i18n("Folder exceeds the 128-item queue limit."));
    QSet<QUrl> destinations;
    for (const auto &item : plan) {
        if(destinations.contains(item.destination))return reject(i18n("Folder plan has duplicate destinations."));
        destinations.insert(item.destination);
        if (std::ranges::any_of(m_queue, [&](const auto &existing) { return existing.destination == item.destination; }))
            return reject(i18n("A folder destination is already in the queue."));
    }
    std::stable_sort(plan.begin(), plan.end(), [](const auto &a, const auto &b) {
        const auto depthA = a.destination.path().count(QLatin1Char('/')), depthB = b.destination.path().count(QLatin1Char('/'));
        return depthA != depthB ? depthA < depthB : a.directory && !b.directory;
    });
    const auto previous=m_queue;
    for (auto &item : plan) {
        item.id = QUuid::createUuid().toString(QUuid::WithoutBraces); item.state = QStringLiteral("queued");
        m_queue.append(std::move(item));
    }
    if(!saveJournal()){m_queue=previous;return reject(i18n("Could not save folder plan; nothing queued."));}
    m_message = i18n("Folder plan added. Review every new directory and file before starting."); Q_EMIT changed(); return true;
}
bool RemoteFiles::queueUploadTree(const QUrl &folder)
{
    const QFileInfo root(folder.toLocalFile());
    if (!m_listReady || m_running || editing() || planning() || !folder.isLocalFile() || !folder.host().isEmpty()
        || !root.isDir() || root.isSymLink() || root.canonicalFilePath().isEmpty() || !findEntry(root.fileName()).isEmpty()) return false;
    const auto remote = childUrl(m_directory, root.fileName());
    if (remote.isEmpty()) return false;
    const QDir base(root.canonicalFilePath());
    QList<Transfer> plan{{{}, {}, {}, QUrl::fromLocalFile(base.absolutePath()), remote, true, 0, -1, 0, true}};
    QDirIterator it(base.absolutePath(), QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden | QDir::System, QDirIterator::Subdirectories);
    while (it.hasNext()) {
        it.next(); const auto info = it.fileInfo(); auto destination = remote;
        if (info.isSymLink() || (!info.isDir() && !info.isFile()) || !info.isReadable())
            return reject(i18n("Folder contains a link, special file or unreadable item. No items queued."));
        for (const auto &part : base.relativeFilePath(info.absoluteFilePath()).split(QLatin1Char('/'))) {
            destination = childUrl(destination, part); if (destination.isEmpty()) return false;
        }
        plan.append({{}, {}, {}, QUrl::fromLocalFile(info.canonicalFilePath()), destination, true, info.size(), info.lastModified().toMSecsSinceEpoch(), 0, info.isDir()});
        if (m_queue.size() + plan.size() > MaxQueue) return reject(i18n("Folder exceeds the 128-item queue limit."));
    }
    return enqueueTree(std::move(plan));
}
void RemoteFiles::cancelPlan()
{
    kill(m_plan); m_treePlan.clear(); Q_EMIT changed();
}
bool RemoteFiles::queueDownloadTree(const QString &name, const QUrl &folder)
{
    const auto entry = findEntry(name); const auto remote = childUrl(m_directory, name);
    const QFileInfo parent(folder.toLocalFile());
    if (!safeLocalName(name) || m_running || editing() || planning() || !entry.value(QStringLiteral("directory")).toBool() || entry.value(QStringLiteral("link")).toBool()
        || remote.isEmpty() || !folder.isLocalFile() || !folder.host().isEmpty() || !parent.isDir() || !parent.isWritable()) return false;
    const auto local = QDir(parent.canonicalFilePath()).filePath(name);
    if (parent.canonicalFilePath().isEmpty() || QFileInfo::exists(local) || QFileInfo(local).isSymLink()) return false;
    m_treePlan = {{{}, {}, {}, remote, QUrl::fromLocalFile(local), false, 0, -1, 0, true}};
    auto *job = KIO::listRecursive(remote, KIO::HideProgressInfo);
    job->setRedirectionHandlingEnabled(false); m_plan = job;
    connect(job, &KIO::ListJob::redirection, this, [this](KIO::Job *, const QUrl &) {
        cancelPlan(); reject(i18n("Unexpected folder planning redirection."));
    });
    connect(job, &KIO::ListJob::entries, this, [this, remote, local](KIO::Job *, const KIO::UDSEntryList &entries) {
        for (const auto &entry : entries) {
            const auto relative = entry.stringValue(KIO::UDSEntry::UDS_NAME);
            if (relative == QLatin1String(".") || relative == QLatin1String("..")) continue;
            auto source = remote;
            for (const auto &part : relative.split(QLatin1Char('/'))) { if(!safeLocalName(part)){source=QUrl{};break;} source=childUrl(source,part); }
            const auto size = entry.numberValue(KIO::UDSEntry::UDS_SIZE, -1), modified = entry.numberValue(KIO::UDSEntry::UDS_MODIFICATION_TIME, -1);
            if (source.isEmpty() || entry.isLink() || (!entry.isDir() && (!regular(entry) || size < 0 || modified < 0))
                || m_queue.size() + m_treePlan.size() >= MaxQueue) {
                cancelPlan(); reject(i18n("Folder contains unsafe entries, incomplete metadata or exceeds the queue limit. No items queued.")); return;
            }
            m_treePlan.append({{}, {}, {}, source, QUrl::fromLocalFile(QDir(local).filePath(relative)), false, size, modified, 0, entry.isDir()});
        }
    });
    connect(job, &KJob::result, this, [this](KJob *done) {
        m_plan.clear(); auto plan = std::move(m_treePlan); m_treePlan.clear();
        if (done->error()) reject(done->errorString());
        else enqueueTree(std::move(plan));
    });
    m_message = i18n("Reading the remote folder manifest without downloading files…"); Q_EMIT changed(); return true;
}
bool RemoteFiles::enqueue(Transfer item)
{
    if (!queueAvailable()) return reject(i18n("Saved transfer queue unavailable; see recovery status."));
    if (m_running || editing() || planning() || m_queue.size() >= MaxQueue) return reject(i18n("Stop an active queue or remove completed transfers."));
    if (std::ranges::any_of(m_queue, [&](const auto &existing) { return existing.state != QLatin1String("complete") && existing.destination == item.destination; }))
        return reject(i18n("That destination is already queued."));
    item.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    item.state = QStringLiteral("queued");
    m_queue.append(std::move(item));
    if(!saveJournal()){m_queue.removeLast();return reject(i18n("Could not save transfer; nothing queued."));}
    m_message = i18n("Transfer queued. Review both paths, then start the queue.");
    Q_EMIT changed();
    return true;
}
bool RemoteFiles::queueDownload(const QString &name, const QUrl &folder)
{
    const auto entry = findEntry(name);
    const auto remote = childUrl(m_directory, name);
    const QFileInfo parent(folder.toLocalFile());
    if (!safeLocalName(name) || !entry.value(QStringLiteral("file")).toBool() || remote.isEmpty() || !folder.isLocalFile() || !folder.host().isEmpty()
        || !parent.isDir() || !parent.isWritable() || parent.canonicalFilePath().isEmpty()) return reject(i18n("Choose a regular remote file and a writable local directory."));
    const auto local = QDir(parent.canonicalFilePath()).filePath(name);
    if (QFileInfo::exists(local) || QFileInfo(local).isSymLink()) return reject(i18n("The local destination already exists. Choose another directory."));
    const auto size = entry.value(QStringLiteral("size")).toLongLong(), modified = entry.value(QStringLiteral("modified")).toLongLong();
    if (size < 0 || modified < 0) return reject(i18n("Remote file metadata is incomplete. Refresh before transferring."));
    return enqueue({{}, {}, {}, remote, QUrl::fromLocalFile(local), false, size, modified});
}
bool RemoteFiles::queueUpload(const QUrl &file)
{
    const QFileInfo info(file.toLocalFile());
    if (!m_listReady || !file.isLocalFile() || !file.host().isEmpty() || info.isSymLink() || !info.isFile() || !info.isReadable())
        return reject(i18n("Connect to a remote directory and choose a regular local file."));
    const auto remote = childUrl(m_directory, info.fileName());
    if (remote.isEmpty() || !findEntry(info.fileName()).isEmpty()) return reject(i18n("The remote destination already exists or its name is unsupported."));
    return enqueue({{}, {}, {}, QUrl::fromLocalFile(info.canonicalFilePath()), remote, true, info.size(), info.lastModified().toMSecsSinceEpoch()});
}
QVariantList RemoteFiles::queue() const
{
    QVariantList out;
    for (const auto &item : m_queue) {
        out.append(QVariantMap{{QStringLiteral("id"), item.id}, {QStringLiteral("state"), item.state}, {QStringLiteral("error"), item.error},
            {QStringLiteral("source"), display(item.source)}, {QStringLiteral("destination"), display(item.destination)},
            {QStringLiteral("size"), item.size}, {QStringLiteral("progress"), item.progress}, {QStringLiteral("upload"), item.upload}, {QStringLiteral("directory"), item.directory},
            {QStringLiteral("stage"), item.stage.isEmpty()?QString{}:display(item.stage)}, {QStringLiteral("resumed"),item.resumed},
            {QStringLiteral("retryable"),(item.state==QLatin1String("failed")||item.state==QLatin1String("cancelled"))},
            {QStringLiteral("checkpointable"),!item.directory&&item.stageOwned&&!item.stage.isEmpty()&&(item.state==QLatin1String("failed")||item.state==QLatin1String("cancelled"))}});
    }
    return out;
}
bool RemoteFiles::startQueue()
{
    if (!queueAvailable() || m_running || editing() || planning() || !std::ranges::any_of(m_queue, [](const auto &item) { return item.state == QLatin1String("queued"); })) return false;
    m_running = true;
    next();
    return true;
}
void RemoteFiles::next()
{
    if (!m_running) return;
    if(!m_journalHealthy){cancelQueue();return;}
    const auto it = std::ranges::find_if(m_queue, [](const auto &item) { return item.state == QLatin1String("queued"); });
    if (it == m_queue.end()) {
        m_running = false; m_active.clear(); m_message = i18n("Transfer queue finished."); Q_EMIT changed(); return;
    }
    it->state = QStringLiteral("checking");
    if(!it->directory&&it->stage.isEmpty())it->stage=stageUrl(*it);
    m_active = it->id;
    if(!saveJournal()){finishTransfer(false,i18n("Private queue journal is not writable; no transfer started."));return;}
    const auto item = *it;
    const auto beginCopy = [this, item] {
        auto current = std::ranges::find_if(m_queue, [&](const auto &row) { return row.id == item.id; });
        if (!m_running || current == m_queue.end() || m_active != item.id) return;
        current->state = QStringLiteral("transferring");
        if (item.directory) {
            if (item.upload) {
                auto *job = KIO::mkdir(item.destination, 0700);
                job->setRedirectionHandlingEnabled(false);
                m_transfer = job;
                connect(job, &KJob::result, this, [this](KJob *completed) {
                    m_transfer.clear(); finishTransfer(!completed->error(), completed->error() ? completed->errorString() : QString{});
                });
            } else {
                const QFileInfo destination(item.destination.toLocalFile());
                const bool created = !destination.exists() && !destination.isSymLink()
                    && QFileInfo(destination.absolutePath()).canonicalFilePath() == destination.absolutePath()
                    && QDir(destination.absolutePath()).mkdir(destination.fileName());
                finishTransfer(created, created ? QString{} : i18n("Cannot create a new local directory."));
            }
            return;
        }
        auto *stream=new ResumableSftp(this);
        m_stream=stream;
        connect(stream,&ResumableSftp::stageOwned,this,[this,id=item.id]{
            for(auto &row:m_queue)if(row.id==id)row.stageOwned=true;
            // Persist ownership before allowing the streamer to write any bytes.
            if(!saveJournal()){cancelQueue();return;}
            Q_EMIT changed();
        });
        connect(stream,&ResumableSftp::progress,this,[this,id=item.id](qint64 bytes,qint64 resumed){
            for(auto &row:m_queue)if(row.id==id){row.progress=row.size>0?static_cast<int>(qMin(100.0,100.0*double(bytes)/double(row.size))):100;row.resumed=resumed;}
            Q_EMIT changed();
        });
        connect(stream,&ResumableSftp::finished,this,[this,stream](bool success,const QString &message){
            if(m_stream!=stream)return;
            m_stream=nullptr;stream->deleteLater();finishTransfer(success,message);
        });
        stream->start(item.source,item.destination,item.stage,item.size,item.modified,item.upload,item.stageOwned);
        Q_EMIT changed();
    };
    if (item.upload) {
        const QFileInfo source(item.source.toLocalFile());
        if ((item.directory ? !source.isDir() : !source.isFile()) || source.isSymLink()
            || source.canonicalFilePath() != source.absoluteFilePath()
            || (!item.directory && (source.size() != item.size || source.lastModified().toMSecsSinceEpoch() != item.modified))) {
            finishTransfer(false, i18n("The local source changed. Remove this item and review it again."));
            return;
        }
        // A stat of the destination must fail specifically because it does not exist.
        auto *job = KIO::stat(item.destination, KIO::StatJob::DestinationSide, KIO::StatDefaultDetails, KIO::HideProgressInfo);
        job->setRedirectionHandlingEnabled(false);
        m_transfer = job;
        connect(job, &KIO::StatJob::redirection, this, [this](KIO::Job *, const QUrl &) {
            kill(m_transfer); finishTransfer(false, i18n("Unexpected destination redirection."));
        });
        connect(job, &KJob::result, this, [this, beginCopy](KJob *completed) {
            m_transfer.clear();
            if (completed->error() == KIO::ERR_DOES_NOT_EXIST) beginCopy();
            else finishTransfer(false, completed->error() ? completed->errorString() : i18n("The remote destination now exists."));
        });
    } else {
        const QFileInfo destination(item.destination.toLocalFile());
        if (destination.exists() || destination.isSymLink() || QFileInfo(destination.absolutePath()).canonicalFilePath() != destination.absolutePath()) {
            finishTransfer(false, i18n("The local destination exists or its directory changed."));
            return;
        }
        auto *job = KIO::stat(item.source, KIO::HideProgressInfo);
        job->setRedirectionHandlingEnabled(false);
        m_transfer = job;
        connect(job, &KIO::StatJob::redirection, this, [this](KIO::Job *, const QUrl &) {
            kill(m_transfer); finishTransfer(false, i18n("Unexpected source redirection."));
        });
        connect(job, &KJob::result, this, [this, job, item, beginCopy](KJob *completed) {
            m_transfer.clear();
            if (!completed->error() && (item.directory ? job->statResult().isDir() && !job->statResult().isLink()
                : sameVersion(job->statResult(), item.size, item.modified))) beginCopy();
            else finishTransfer(false, completed->error() ? completed->errorString() : i18n("The remote source changed. Refresh and review it again."));
        });
    }
    Q_EMIT changed();
}
void RemoteFiles::finishTransfer(bool success, const QString &message)
{
    for (auto &row : m_queue) if (row.id == m_active) {
        row.state = success ? QStringLiteral("complete") : QStringLiteral("failed");
        row.error = message;
        if (success) {row.progress = 100;row.stage.clear();row.stageOwned=false;}
    }
    m_active.clear();
    const bool persisted=saveJournal();
    if (!success || !persisted) {
        m_running = false;
        m_message = persisted ? i18n("Queue paused. Retry the same file to verify and resume its private staging bytes; no final file was overwritten.")
                              : i18n("Queue paused: recovery journal could not be updated. Inspect completed destinations before retrying.");
    }
    Q_EMIT changed();
    if (success && m_running) QMetaObject::invokeMethod(this, [this] { if (m_running && m_active.isEmpty()) next(); }, Qt::QueuedConnection);
}
void RemoteFiles::cancelQueue()
{
    if (!m_running) return;
    m_running = false;
    if(m_stream){auto *stream=m_stream;m_stream=nullptr;stream->disconnect(this);stream->cancel();stream->deleteLater();}
    kill(m_transfer);
    for (auto &row : m_queue) if (row.id == m_active) row.state = QStringLiteral("cancelled");
    m_active.clear();
    saveJournal();
    m_message = i18n("Queue paused. Retry the interrupted file to verify and resume its staging bytes.");
    Q_EMIT changed();
}
bool RemoteFiles::saveResumeCheckpoint(const QString &id,const QUrl &url)
{
    if(m_running||editing()||planning()||!url.isLocalFile()||!url.host().isEmpty())return false;
    const QFileInfo target(url.toLocalFile());
    if(!target.isAbsolute()||target.exists()||target.isSymLink()
        ||QFileInfo(target.absolutePath()).canonicalFilePath()!=target.absolutePath())return reject(i18n("Choose a new local checkpoint file."));
    for(const auto &item:m_queue){
        if(item.id!=id||item.directory||!item.stageOwned||item.stage.isEmpty()
            ||(item.state!=QLatin1String("cancelled")&&item.state!=QLatin1String("failed")))continue;
        auto value=encodeTransfer(item);
        value.remove(QStringLiteral("directory"));value.remove(QStringLiteral("owned"));value.remove(QStringLiteral("state"));
        value.insert(QStringLiteral("format"),QStringLiteral("kwing-sftp-resume"));
        value.insert(QStringLiteral("version"),1);
        const auto data=QJsonDocument(value).toJson();
        QTemporaryFile file(QDir(target.absolutePath()).filePath(QStringLiteral(".kwing-checkpoint-XXXXXX")));
        if(!file.open()||!file.setPermissions(QFileDevice::ReadOwner|QFileDevice::WriteOwner)
            ||file.write(data)!=data.size()||!file.flush())return reject(i18n("Cannot save a private checkpoint."));
        file.close();if(!file.rename(target.absoluteFilePath()))return reject(i18n("Checkpoint destination already exists or is not writable."));
        file.setAutoRemove(false);
        m_message=i18n("Private checkpoint saved. Keep the source and partial file unchanged. Reconnect to the same endpoint to restore it.");
        Q_EMIT changed();return true;
    }
    return false;
}
bool RemoteFiles::restoreResumeCheckpoint(const QUrl &url)
{
    if(m_running||editing()||planning()||!m_listReady||m_queue.size()>=MaxQueue
        ||!url.isLocalFile()||!url.host().isEmpty())return false;
    const QFileInfo info(url.toLocalFile());
    QFile file(info.absoluteFilePath());
    if(!info.isFile()||info.isSymLink()||info.size()>32768||!file.open(QIODevice::ReadOnly))return reject(i18n("Choose a regular checkpoint file."));
    const auto data=file.read(32769);
    const auto value=QJsonDocument::fromJson(data).object();
    const auto fail=[this]{return reject(i18n("Invalid checkpoint, changed endpoint or conflicting transfer. No source or destination was opened."));};
    if(!queueAvailable()||data.size()>32768||value.size()!=8||value.value(QStringLiteral("format")).toString()!=QLatin1String("kwing-sftp-resume")
       ||value.value(QStringLiteral("version")).toInt()!=1)return fail();
    Transfer item;
    if(!decodeTransfer(value,item,true)||std::ranges::any_of(m_queue,[&](const auto &row){return row.id==item.id||row.destination==item.destination;}))return fail();
    m_queue.append(std::move(item));
    if(!saveJournal()){m_queue.removeLast();return fail();}
    m_message=i18n("Checkpoint restored into the queue. Review both paths before starting. All partial bytes must match the source; no destination will be overwritten.");
    Q_EMIT changed();return true;
}
QJsonObject RemoteFiles::encodeTransfer(const Transfer &item)
{
    return {{QStringLiteral("id"),item.id},{QStringLiteral("upload"),item.upload},
        {QStringLiteral("source"),item.source.toString(QUrl::FullyEncoded|QUrl::RemovePassword)},
        {QStringLiteral("destination"),item.destination.toString(QUrl::FullyEncoded|QUrl::RemovePassword)},
        {QStringLiteral("size"),QString::number(item.size)},{QStringLiteral("modified"),QString::number(item.modified)},
        {QStringLiteral("directory"),item.directory},{QStringLiteral("owned"),item.stageOwned},{QStringLiteral("state"),item.state}};
}
QUrl RemoteFiles::stageUrl(const Transfer &item)
{
    const auto filename=QStringLiteral(".kwing-transfer-")+item.id;
    if(!item.upload)return QUrl::fromLocalFile(QDir(QFileInfo(item.destination.toLocalFile()).absolutePath()).filePath(filename));
    auto parent=item.destination;parent.setPath(QFileInfo(parent.path()).path(),QUrl::DecodedMode);
    return childUrl(parent,filename);
}
bool RemoteFiles::decodeTransfer(const QJsonObject &value,Transfer &item,bool manual) const
{
    if(!value.value(QStringLiteral("upload")).isBool()||(!manual&&(value.size()!=9||!value.value(QStringLiteral("directory")).isBool()||!value.value(QStringLiteral("owned")).isBool())))return false;
    item.id=value.value(QStringLiteral("id")).toString();item.upload=value.value(QStringLiteral("upload")).toBool();
    item.directory=!manual&&value.value(QStringLiteral("directory")).toBool();
    item.stageOwned=manual||value.value(QStringLiteral("owned")).toBool();
    if(item.directory&&item.stageOwned)return false;
    const auto state=value.value(QStringLiteral("state")).toString();
    if(!manual&&state!=QLatin1String("queued")&&state!=QLatin1String("checking")&&state!=QLatin1String("transferring")&&state!=QLatin1String("failed")&&state!=QLatin1String("cancelled"))return false;
    item.source=QUrl(value.value(QStringLiteral("source")).toString(),QUrl::StrictMode);
    item.destination=QUrl(value.value(QStringLiteral("destination")).toString(),QUrl::StrictMode);
    bool sizeOk=false,timeOk=false;
    item.size=value.value(QStringLiteral("size")).toString().toLongLong(&sizeOk);
    item.modified=value.value(QStringLiteral("modified")).toString().toLongLong(&timeOk);
    if(!sizeOk||!timeOk||(!item.directory&&(item.size<0||item.modified<0))||
       !QRegularExpression(QStringLiteral("^[0-9a-f]{8}-[0-9a-f]{4}-[0-9a-f]{4}-[0-9a-f]{4}-[0-9a-f]{12}$")).match(item.id).hasMatch())return false;
    const auto remote=item.upload?item.destination:item.source;
    const auto local=item.upload?item.source:item.destination;
    if(!remote.isValid()||remote.scheme()!=QLatin1String("sftp")||remote.host()!=m_directory.host()
        ||remote.userName()!=m_directory.userName()||remote.port()!=m_directory.port()||!remote.password().isEmpty()
        ||remote.hasQuery()||remote.hasFragment()||!safePath(remote.path())||QDir::cleanPath(remote.path())!=remote.path()
        ||!safeName(QFileInfo(remote.path()).fileName())
        ||!local.isValid()||!local.isLocalFile()||!local.host().isEmpty()||!local.userInfo().isEmpty()
        ||local.hasQuery()||local.hasFragment()||!WorkflowStore::validText(local.toLocalFile()))return false;
    const QFileInfo localInfo(local.toLocalFile());
    if(!localInfo.isAbsolute()||QDir::cleanPath(local.toLocalFile())!=local.toLocalFile()||!safeLocalName(localInfo.fileName()))return false;
    // Journal recovery is strictly offline; paths are checked by startQueue
    // (including missing parents of reviewed recursive destinations).
    if(manual&&(localInfo.isSymLink()||QFileInfo(localInfo.absolutePath()).canonicalFilePath()!=localInfo.absolutePath()
        ||(item.upload?(!localInfo.isFile()||localInfo.size()!=item.size||localInfo.lastModified().toMSecsSinceEpoch()!=item.modified):localInfo.exists())))return false;
    if(!item.directory&&(item.stageOwned||(!manual&&state!=QLatin1String("queued"))))item.stage=stageUrl(item);
    if(item.stageOwned&&item.stage.isEmpty())return false;
    item.state=QStringLiteral("queued");
    if(!manual&&state!=QLatin1String("queued")){
        item.state=QStringLiteral("cancelled");
        item.error=i18n("Recovered an unfinished transfer. Review paths, then retry and start. Existing final files are never replaced.");
    }
    return true;
}
void RemoteFiles::openJournal()
{
    if(!m_queue.isEmpty()||m_directory.isEmpty())return;
    m_journalHealthy=false;
    const auto root=QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation);
    const auto folder=QDir(root).filePath(QStringLiteral("sftp-queues-v1"));
    if(root.isEmpty()||!QDir().mkpath(folder)||QFileInfo(folder).isSymLink()
       ||!QFile::setPermissions(folder,QFileDevice::ReadOwner|QFileDevice::WriteOwner|QFileDevice::ExeOwner)){
        m_recoveryStatus=i18n("Private queue storage unavailable. Browsing is available, but transfers are disabled.");return;
    }
    const auto key=QCryptographicHash::hash(m_directory.toEncoded(QUrl::RemovePath|QUrl::RemovePassword),QCryptographicHash::Sha256).toHex();
    m_journalPath=QDir(folder).filePath(QString::fromLatin1(key)+QStringLiteral(".json"));
    auto lock=std::make_unique<QLockFile>(m_journalPath+QStringLiteral(".lock"));
    // Do not time-expire a live queue belonging to another local window.
    lock->setStaleLockTime(0);
    if(!lock->tryLock(0)){m_recoveryStatus=i18n("Another window owns this endpoint's saved queue. Close or disconnect that window, then refresh.");return;}
    m_journalLock=std::move(lock);
    m_journalHealthy=readJournal();
    if(!m_journalHealthy){m_recoveryStatus=i18n("Saved queue is damaged or unreadable. No transfers will start. Discard it explicitly to begin a new queue.");return;}
    m_recoveryStatus=m_queue.isEmpty()?i18n("Unfinished transfers are saved locally and restored on reconnect. Paths are included; passwords are not.")
        :i18n("%1 unfinished transfers restored. No transfer has started. Review the queue.",m_queue.size());
}
bool RemoteFiles::readJournal()
{
    const QFileInfo info(m_journalPath);
    if(info.isSymLink())return false;
    if(!info.exists())return true;
    QFile file(m_journalPath);
    if(!info.isFile()||info.size()>MaxJournal||!file.open(QIODevice::ReadOnly))return false;
#ifndef Q_OS_WIN
    if(info.permissions()&(QFileDevice::ReadGroup|QFileDevice::WriteGroup|QFileDevice::ExeGroup|QFileDevice::ReadOther|QFileDevice::WriteOther|QFileDevice::ExeOther))return false;
#endif
    const auto raw=file.read(MaxJournal+1);
    const auto obj=QJsonDocument::fromJson(raw).object();
    if(raw.size()>MaxJournal||obj.size()!=2||obj.value(QStringLiteral("version")).toInt()!=1||!obj.value(QStringLiteral("queue")).isArray())return false;
    const auto records=obj.value(QStringLiteral("queue")).toArray();
    if(records.size()>MaxQueue)return false;
    QList<Transfer> recovered;QSet<QString> ids;QSet<QUrl> destinations;
    for(const auto &record:records){
        Transfer item;
        if(!decodeTransfer(record.toObject(),item,false)||ids.contains(item.id)||destinations.contains(item.destination))return false;
        ids.insert(item.id);destinations.insert(item.destination);recovered.append(std::move(item));
    }
    m_queue=std::move(recovered);return true;
}
bool RemoteFiles::saveJournal()
{
    if(!m_journalLock||!m_journalHealthy)return false;
    QJsonArray records;
    for(const auto &item:m_queue)if(item.state!=QLatin1String("complete"))records.append(encodeTransfer(item));
    const auto raw=QJsonDocument(QJsonObject{{QStringLiteral("version"),1},{QStringLiteral("queue"),records}}).toJson(QJsonDocument::Compact);
    QSaveFile file(m_journalPath);file.setDirectWriteFallback(false);
    if(raw.size()>MaxJournal||QFileInfo(m_journalPath).isSymLink()||!file.open(QIODevice::WriteOnly)
        ||!file.setPermissions(QFileDevice::ReadOwner|QFileDevice::WriteOwner)||file.write(raw)!=raw.size()||!file.commit()){
        m_journalHealthy=false;m_recoveryStatus=i18n("Could not update the private queue journal. Transfers have been paused; reconnect before trying again.");return false;
    }
    return true;
}
bool RemoteFiles::discardSavedQueue(bool confirmed)
{
    if(!confirmed||!recoveryDamaged()||editing()||planning()||!m_queue.isEmpty()||QFileInfo(m_journalPath).isSymLink())return false;
    if(QFileInfo::exists(m_journalPath)&&!QFile::remove(m_journalPath))return false;
    m_journalHealthy=true;m_recoveryStatus=i18n("Old queue discarded. Partial files, if any, were not removed.");Q_EMIT changed();return true;
}
bool RemoteFiles::retryTransfer(const QString &id)
{
    if(!queueAvailable()||m_running||editing()||planning())return false;
    for(auto &row:m_queue){
        if(row.id!=id||(row.state!=QLatin1String("failed")&&row.state!=QLatin1String("cancelled")))continue;
        const auto previous=row;
        row.state=QStringLiteral("queued");row.error.clear();row.progress=0;row.resumed=0;
        if(!saveJournal()){row=previous;return reject(i18n("Could not save retry; transfer remains paused."));}
        m_message=i18n("Transfer queued for verified resume. Start the queue to continue.");Q_EMIT changed();return true;
    }
    return false;
}
bool RemoteFiles::remove(const QString &id)
{
    if (m_running||!m_journalLock||!m_journalHealthy) return false;
    const auto previous=m_queue;
    QString abandoned;
    for(const auto &item:m_queue)if(item.id==id&&item.stageOwned&&!item.stage.isEmpty())abandoned=display(item.stage);
    const bool removed = m_queue.removeIf([&](const auto &item) { return item.id == id; }) > 0;
    if (removed) {
        if(!saveJournal()){m_queue=previous;return reject(i18n("Could not update queue; item not removed."));}
        if(!abandoned.isEmpty())m_message=i18n("Queue item removed. Its private partial file remains at %1 for explicit cleanup.",abandoned);
        Q_EMIT changed();
    }
    return removed;
}
void RemoteFiles::disconnectRemote()
{
    if (editing()) { reject(i18n("Wait for the remote save to finish before disconnecting.")); return; }
    m_retryTimer.stop();
    cancelPlan();
    cancelQueue();
    kill(m_listing);
    cancelPreview();
    m_directory.clear();
    m_page = DirectoryPage();
    m_listReady = false;
    m_entries.clear();
    m_queue.clear();
    m_journalLock.reset();m_journalHealthy=false;m_journalPath.clear();m_recoveryStatus.clear();
    m_message.clear();
    Q_EMIT changed();
}
}
