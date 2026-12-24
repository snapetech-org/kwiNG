// SPDX-FileCopyrightText: 2026 SnapeTech contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
#pragma once
#include <QFile>
#include <QObject>
#include <QPointer>
#include <QUrl>
class KJob;
namespace KIO { class FileJob; }
namespace Kwi {
// The final destination is never opened for writing. A reviewed, randomly
// named sibling is reused only by its owning queue entry and verified bytewise.
class ResumableSftp final : public QObject {
    Q_OBJECT
public:
    explicit ResumableSftp(QObject *parent=nullptr);
    ~ResumableSftp() override;
    void start(const QUrl &source,const QUrl &destination,const QUrl &stage,
               qint64 size,qint64 modified,bool upload,bool owned);
    void cancel();
Q_SIGNALS:
    void stageOwned();
    void progress(qint64 bytes,qint64 resumed);
    void finished(bool success,const QString &message);
private:
    enum class Phase { Prefix, Transfer, Verify, Closing };
    void openRemote();
    void nextBlock();
    void closeRemote();
    void publish();
    void fail(const QString &message);
    void stopJob();
    bool localSourceMatches() const;
    QUrl m_source,m_destination,m_stage;
    QFile m_local;
    QPointer<KJob> m_job;
    QPointer<KIO::FileJob> m_file;
    qint64 m_size{},m_modified{},m_prefix{},m_offset{},m_pending{};
    bool m_upload{},m_owned{},m_active{};
    Phase m_phase{Phase::Prefix};
};
}
