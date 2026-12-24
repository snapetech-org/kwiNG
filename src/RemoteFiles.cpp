// SPDX-FileCopyrightText: 2026 SnapeTech contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
#include "RemoteFiles.h"
#include "WorkflowStore.h"
#include <KIO/FileCopyJob>
#include <KIO/Global>
#include <KIO/ListJob>
#include <KIO/StatJob>
#include <KIO/TransferJob>
#include <KIO/UDSEntry>
#include <KJob>
#include <KLocalizedString>
#include <KProtocolInfo>
#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QStringDecoder>
#include <QUuid>
#include <algorithm>
#include <sys/stat.h>

namespace Kwi
{
namespace
{
constexpr qsizetype MaxEntries = 2000;
constexpr qsizetype MaxQueue = 32;
constexpr qsizetype MaxPreview = 128 * 1024;
bool safeName(const QString &name)
{
    return !name.isEmpty() && name != QLatin1String(".") && name != QLatin1String("..") && name.size() <= 255
        && !name.contains(QLatin1Char('/')) && WorkflowStore::validText(name) && !name.contains(QLatin1Char('\n')) && !name.contains(QLatin1Char('\t'));
}
bool safePath(const QString &path)
{
    return path.startsWith(QLatin1Char('/')) && path.size() <= 4096 && WorkflowStore::validText(path)
        && !path.contains(QLatin1Char('\n')) && !path.contains(QLatin1Char('\t'));
}
bool regular(const KIO::UDSEntry &entry)
{
    return !entry.isLink() && (entry.numberValue(KIO::UDSEntry::UDS_FILE_TYPE) & S_IFMT) == S_IFREG;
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
RemoteFiles::RemoteFiles(QObject *parent) : QObject(parent) {}
RemoteFiles::~RemoteFiles()
{
    kill(m_listing);
    kill(m_preview);
    kill(m_transfer);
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
    return browse(url);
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
    kill(m_listing);
    m_entries.clear();
    m_listReady = false;
    m_message = i18n("Directory request cancelled.");
    Q_EMIT changed();
}
bool RemoteFiles::browse(const QUrl &url)
{
    kill(m_listing);
    cancelPreview();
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
            if (m_entries.size() >= MaxEntries) {
                cancelListing();
                reject(i18n("Directory exceeds 2,000 entries. Open a narrower directory by path."));
                return;
            }
            m_entries.append(QVariantMap{{QStringLiteral("name"), name}, {QStringLiteral("directory"), entry.isDir()},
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
        } else {
            m_listReady = true;
            std::stable_sort(m_entries.begin(), m_entries.end(), [](const auto &a, const auto &b) {
                const auto x = a.toMap(), y = b.toMap();
                const bool xd = x.value(QStringLiteral("directory")).toBool(), yd = y.value(QStringLiteral("directory")).toBool();
                return xd != yd ? xd : QString::localeAwareCompare(x.value(QStringLiteral("name")).toString(), y.value(QStringLiteral("name")).toString()) < 0;
            });
            m_message = i18n("%1 entries", m_entries.size());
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
    kill(m_preview);
    m_previewBytes.clear(); m_previewText.clear(); m_previewName.clear();
    Q_EMIT changed();
}
bool RemoteFiles::preview(const QString &name)
{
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
            } else m_previewText = text;
        }
        m_previewBytes.clear();
        Q_EMIT changed();
    });
    Q_EMIT changed();
    return true;
}
bool RemoteFiles::enqueue(Transfer item)
{
    if (m_running || m_queue.size() >= MaxQueue) return reject(i18n("Stop an active queue or remove completed transfers."));
    if (std::ranges::any_of(m_queue, [&](const auto &existing) { return existing.state == QLatin1String("queued") && existing.destination == item.destination; }))
        return reject(i18n("That destination is already queued."));
    item.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    item.state = QStringLiteral("queued");
    m_queue.append(std::move(item));
    m_message = i18n("Transfer queued. Review both paths, then start the queue.");
    Q_EMIT changed();
    return true;
}
bool RemoteFiles::queueDownload(const QString &name, const QUrl &folder)
{
    const auto entry = findEntry(name);
    const auto remote = childUrl(m_directory, name);
    const QFileInfo parent(folder.toLocalFile());
    if (!entry.value(QStringLiteral("file")).toBool() || remote.isEmpty() || !folder.isLocalFile() || !folder.host().isEmpty()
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
            {QStringLiteral("size"), item.size}, {QStringLiteral("progress"), item.progress}, {QStringLiteral("upload"), item.upload}});
    }
    return out;
}
bool RemoteFiles::startQueue()
{
    if (m_running || !std::ranges::any_of(m_queue, [](const auto &item) { return item.state == QLatin1String("queued"); })) return false;
    m_running = true;
    next();
    return true;
}
void RemoteFiles::next()
{
    if (!m_running) return;
    const auto it = std::ranges::find_if(m_queue, [](const auto &item) { return item.state == QLatin1String("queued"); });
    if (it == m_queue.end()) {
        m_running = false; m_active.clear(); m_message = i18n("Transfer queue finished."); Q_EMIT changed(); return;
    }
    it->state = QStringLiteral("checking");
    m_active = it->id;
    const auto item = *it;
    const auto beginCopy = [this, item] {
        auto current = std::ranges::find_if(m_queue, [&](const auto &row) { return row.id == item.id; });
        if (!m_running || current == m_queue.end() || m_active != item.id) return;
        current->state = QStringLiteral("transferring");
        // No overwrite or resume flags. Existing destinations must fail; no automatic replacement.
        auto *job = KIO::file_copy(item.source, item.destination, 0600, KIO::HideProgressInfo);
        if (item.size >= 0) job->setSourceSize(item.size);
        m_transfer = job;
        connect(job, &KJob::percentChanged, this, [this, id = item.id](KJob *, unsigned long percent) {
            for (auto &row : m_queue) if (row.id == id) row.progress = static_cast<int>(qMin(percent, 100UL));
            Q_EMIT changed();
        });
        connect(job, &KJob::result, this, [this](KJob *completed) {
            m_transfer.clear();
            finishTransfer(!completed->error(), completed->error() ? completed->errorString() : QString{});
        });
        Q_EMIT changed();
    };
    if (item.upload) {
        const QFileInfo source(item.source.toLocalFile());
        if (!source.isFile() || source.isSymLink() || source.canonicalFilePath() != source.absoluteFilePath() || source.size() != item.size || source.lastModified().toMSecsSinceEpoch() != item.modified) {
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
            if (!completed->error() && sameVersion(job->statResult(), item.size, item.modified)) beginCopy();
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
        if (success) row.progress = 100;
    }
    m_active.clear();
    if (!success) {
        m_running = false;
        m_message = i18n("Queue paused after a failure. Review the destination for partial files before retrying.");
    }
    Q_EMIT changed();
    if (success && m_running) QMetaObject::invokeMethod(this, [this] { if (m_running && m_active.isEmpty()) next(); }, Qt::QueuedConnection);
}
void RemoteFiles::cancelQueue()
{
    if (!m_running) return;
    m_running = false;
    kill(m_transfer);
    for (auto &row : m_queue) if (row.id == m_active) row.state = QStringLiteral("cancelled");
    m_active.clear();
    m_message = i18n("Queue stopped. The provider may have left a partial file; check the destination.");
    Q_EMIT changed();
}
bool RemoteFiles::remove(const QString &id)
{
    if (m_running) return false;
    const bool removed = m_queue.removeIf([&](const auto &item) { return item.id == id; }) > 0;
    if (removed) Q_EMIT changed();
    return removed;
}
void RemoteFiles::disconnectRemote()
{
    cancelQueue();
    kill(m_listing);
    cancelPreview();
    m_directory.clear();
    m_listReady = false;
    m_entries.clear();
    m_queue.clear();
    m_message.clear();
    Q_EMIT changed();
}
}
