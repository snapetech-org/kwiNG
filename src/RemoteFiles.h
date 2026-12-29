// SPDX-FileCopyrightText: 2026 SnapeTech contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
#pragma once
#include <QObject>
#include "DirectoryPage.h"
#include <memory>
#include <optional>
#include <QJsonObject>
#include <QPointer>
#include <QTimer>
#include <QUrl>
#include <QVariantList>
#include <QtQmlIntegration/qqmlintegration.h>

class KJob;
class QLockFile;
namespace Kwi
{
class ResumableSftp;
class RemoteFiles : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(bool available READ available CONSTANT)
    Q_PROPERTY(bool listing READ listing NOTIFY changed)
    Q_PROPERTY(bool previewing READ previewing NOTIFY changed)
    Q_PROPERTY(bool editing READ editing NOTIFY changed)
    Q_PROPERTY(bool planning READ planning NOTIFY changed)
    Q_PROPERTY(bool editable READ editable NOTIFY changed)
    Q_PROPERTY(bool autoReconnect READ autoReconnect WRITE setAutoReconnect NOTIFY changed)
    Q_PROPERTY(bool transferring READ transferring NOTIFY changed)
    Q_PROPERTY(bool queueAvailable READ queueAvailable NOTIFY changed)
    Q_PROPERTY(QString recoveryStatus READ recoveryStatus NOTIFY changed)
    Q_PROPERTY(bool recoveryDamaged READ recoveryDamaged NOTIFY changed)
    Q_PROPERTY(QString path READ path NOTIFY changed)
    Q_PROPERTY(QString endpoint READ endpoint NOTIFY changed)
    Q_PROPERTY(QVariantMap page READ page NOTIFY changed)
    Q_PROPERTY(QVariantList entries READ entries NOTIFY changed)
    Q_PROPERTY(QVariantList queue READ queue NOTIFY changed)
    Q_PROPERTY(QString message READ message NOTIFY changed)
    Q_PROPERTY(QString previewText READ previewText NOTIFY changed)
    Q_PROPERTY(QString previewName READ previewName NOTIFY changed)
public:
    explicit RemoteFiles(QObject *parent = nullptr);
    ~RemoteFiles() override;
    static QUrl directoryUrl(const QString &destination, int port, const QString &directory);
    static QUrl childUrl(const QUrl &parent, const QString &name);
    [[nodiscard]] bool available() const;
    [[nodiscard]] bool listing() const;
    [[nodiscard]] bool previewing() const;
    bool editing() const { return !m_edit.isNull(); }
    bool planning() const { return !m_plan.isNull(); }
    bool editable() const { return m_editReady && !editing() && !previewing(); }
    bool autoReconnect() const { return m_retryEnabled; }
    void setAutoReconnect(bool enabled);
    [[nodiscard]] bool transferring() const { return m_running; }
    bool queueAvailable() const { return m_journalLock && m_journalHealthy && m_listReady; }
    QString recoveryStatus() const { return m_recoveryStatus; }
    bool recoveryDamaged() const { return m_journalLock && !m_journalHealthy && !m_running; }
    Q_INVOKABLE bool discardSavedQueue(bool confirmed);
    [[nodiscard]] QString path() const { return m_directory.path(); }
    [[nodiscard]] QString endpoint() const;
    [[nodiscard]] QVariantList entries() const { return m_entries; }
    [[nodiscard]] QVariantList queue() const;
    [[nodiscard]] QString message() const { return m_message; }
    [[nodiscard]] QString previewText() const { return m_previewText; }
    [[nodiscard]] QString previewName() const { return m_previewName; }
    Q_INVOKABLE bool connectDirectory(const QString &destination, int port, const QString &path);
    [[nodiscard]] QVariantMap page() const { return m_page.info(); }
    Q_INVOKABLE bool restorePage(const QString &path, const QString &filter, bool hidden, const QString &cursor, bool previous);
    Q_INVOKABLE bool listPage(const QString &filter, bool hidden, const QString &cursor, bool previous);
    Q_INVOKABLE bool navigate(const QString &path);
    Q_INVOKABLE bool openFolder(const QString &name);
    Q_INVOKABLE bool goParent();
    Q_INVOKABLE void cancelListing();
    Q_INVOKABLE bool preview(const QString &name);
    Q_INVOKABLE void cancelPreview();
    Q_INVOKABLE bool compareText();
    Q_INVOKABLE void cancelComparison();
    Q_INVOKABLE bool loadComparison();
    Q_INVOKABLE bool saveText(const QString &name, const QString &text, bool replace, bool confirmed);
    Q_INVOKABLE bool queueUploadTree(const QUrl &folder);
    Q_INVOKABLE bool queueDownloadTree(const QString &name, const QUrl &folder);
    Q_INVOKABLE void cancelPlan();
    Q_INVOKABLE bool queueDownload(const QString &name, const QUrl &folder);
    Q_INVOKABLE bool queueUpload(const QUrl &file);
    Q_INVOKABLE bool startQueue();
    Q_INVOKABLE bool retryTransfer(const QString &id);
    Q_INVOKABLE bool saveResumeCheckpoint(const QString &id,const QUrl &file);
    Q_INVOKABLE bool restoreResumeCheckpoint(const QUrl &file);
    Q_INVOKABLE void cancelQueue();
    Q_INVOKABLE bool remove(const QString &id);
    Q_INVOKABLE void disconnectRemote();
Q_SIGNALS:
    void changed();
    void comparisonFinished(bool ok, const QString &text, bool different, const QString &detail);
    void editFinished(bool saved, const QString &detail);
private:
    struct Transfer {
        QString id, state, error;
        QUrl source, destination;
        bool upload{};
        qint64 size{-1}, modified{-1};
        int progress{};
        bool directory{};
        bool stageOwned{};
        qint64 resumed{};
        QUrl stage{};
    };
    bool browse(const QUrl &url, bool retry = false, bool preservePage = false);
    void openJournal();
    bool saveJournal();
    bool readJournal();
    bool decodeTransfer(const QJsonObject &value, Transfer &item, bool manual) const;
    static QJsonObject encodeTransfer(const Transfer &item);
    static QUrl stageUrl(const Transfer &item);
    bool enqueueTree(QList<Transfer> plan);
    enum class TextOperation { Compare, Replace, Create };
    bool checkText(const QUrl &target, const QByteArray &bytes, TextOperation operation);
    void putText(const QUrl &target, QByteArray bytes, bool replace, int permissions);
    void renameStage(const QUrl &stage,const QUrl &target,bool replace);
    void editFailed(const QString &message);
    const QVariantMap findEntry(const QString &name) const;
    bool reject(const QString &message);
    bool enqueue(Transfer item);
    void next();
    void finishTransfer(bool success, const QString &message);
    void kill(QPointer<KJob> &job);
    QUrl m_directory;
    QPointer<KJob> m_listing, m_preview, m_transfer, m_edit, m_plan;
    ResumableSftp *m_stream{};
    DirectoryPage m_page;
    QVariantList m_entries;
    QList<Transfer> m_queue;
    QString m_message, m_previewText, m_previewName;
    QByteArray m_previewBytes, m_originalBytes, m_compareBytes;
    QUrl m_editUrl;
    bool m_comparing{};
    std::optional<QString> m_reviewText;
    QList<Transfer> m_treePlan;
    QTimer m_retryTimer;
    int m_attempts{};
    bool m_editReady{}, m_retryEnabled{};
    QString m_active;
    bool m_running{}, m_listReady{};
    std::unique_ptr<QLockFile> m_journalLock;
    QString m_journalPath, m_recoveryStatus;
    bool m_journalHealthy{};
};
}
