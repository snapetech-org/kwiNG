// SPDX-FileCopyrightText: 2026 SnapeTech contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
#include "ResumableSftp.h"
#include <KIO/FileJob>
#include <KIO/Global>
#include <KIO/StatJob>
#include <KIO/StoredTransferJob>
#include <KIO/SimpleJob>
#include <KIO/UDSEntry>
#include <KJob>
#include <KLocalizedString>
#include <QDateTime>
#include <QFileInfo>
namespace Kwi {
namespace {
constexpr qint64 Block=128*1024;
bool regular(const KIO::UDSEntry &e){return !e.isLink()&&(e.numberValue(KIO::UDSEntry::UDS_FILE_TYPE)&0170000)==0100000;}
bool localRegular(const QFileInfo &i){return i.isFile()&&!i.isSymLink()&&i.canonicalFilePath()==i.absoluteFilePath();}
}
ResumableSftp::ResumableSftp(QObject *parent):QObject(parent){}
ResumableSftp::~ResumableSftp(){cancel();}
void ResumableSftp::stopJob(){
    m_file.clear();
    if(auto *job=m_job.data()){m_job.clear();job->disconnect(this);job->kill(KJob::Quietly);}
}
void ResumableSftp::cancel(){m_active=false;stopJob();m_local.close();}
void ResumableSftp::fail(const QString &message){
    if(!m_active)return;
    cancel();
    Q_EMIT finished(false,message);
}
bool ResumableSftp::localSourceMatches() const{
    const QFileInfo i(m_source.toLocalFile());
    return localRegular(i)&&i.size()==m_size&&i.lastModified().toMSecsSinceEpoch()==m_modified;
}
void ResumableSftp::start(const QUrl &source,const QUrl &destination,const QUrl &stage,
                          qint64 size,qint64 modified,bool upload,bool owned){
    if(m_active)return;
    m_source=source;m_destination=destination;m_stage=stage;m_size=size;m_modified=modified;
    m_upload=upload;m_owned=owned;m_active=true;m_phase=Phase::Prefix;m_offset=m_prefix=m_pending=0;
    if(size<0||stage==destination||stage.isEmpty()){fail(i18n("Invalid staged transfer."));return;}
    if(upload){
        const QFileInfo local(source.toLocalFile());
        m_local.setFileName(local.absoluteFilePath());
        if(!localSourceMatches()||!m_local.open(QIODevice::ReadOnly)){fail(i18n("The local source changed or cannot be opened."));return;}
        auto *stat=KIO::stat(stage,KIO::HideProgressInfo);stat->setRedirectionHandlingEnabled(false);m_job=stat;
        connect(stat,&KIO::StatJob::redirection,this,[this](KIO::Job*,const QUrl&){fail(i18n("Unexpected staging redirection."));});
        connect(stat,&KJob::result,this,[this,stat](KJob *done){
            m_job.clear();
            if(!done->error()){
                const auto info=stat->statResult();const auto length=info.numberValue(KIO::UDSEntry::UDS_SIZE,-1);
                if(!m_owned||!regular(info)||length<0||length>m_size){fail(i18n("Unrecognized or invalid remote staging file. Nothing overwritten."));return;}
                m_prefix=length;openRemote();return;
            }
            if(done->error()!=KIO::ERR_DOES_NOT_EXIST){fail(done->errorString());return;}
            auto *create=KIO::storedPut(QByteArray{},m_stage,0600,KIO::HideProgressInfo);create->setRedirectionHandlingEnabled(false);m_job=create;
            connect(create,&KIO::TransferJob::redirection,this,[this](KIO::Job*,const QUrl&){fail(i18n("Unexpected staging redirection."));});
            connect(create,&KJob::result,this,[this](KJob *result){
                m_job.clear();if(result->error()){fail(result->errorString());return;}
                m_owned=true;m_prefix=0;Q_EMIT stageOwned();if(m_active)openRemote();
            });
        });
    }else{
        const QFileInfo info(stage.toLocalFile());
        if(QFileInfo(info.absolutePath()).canonicalFilePath()!=info.absolutePath()||info.isSymLink()){
            fail(i18n("Local staging directory changed."));return;
        }
        m_local.setFileName(info.absoluteFilePath());
        if(info.exists()){
            if(!m_owned||!localRegular(info)||info.size()>m_size||!m_local.open(QIODevice::ReadWrite)){
                fail(i18n("Unrecognized or invalid local staging file. Nothing overwritten."));return;
            }
            m_prefix=info.size();
        }else{
            if(!m_local.open(QIODevice::ReadWrite|QIODevice::NewOnly)||!m_local.setPermissions(QFileDevice::ReadOwner|QFileDevice::WriteOwner)){
                fail(i18n("Cannot create a private staging file."));return;
            }
            m_owned=true;Q_EMIT stageOwned();if(!m_active)return;
        }
        openRemote();
    }
}
void ResumableSftp::openRemote(){
    auto *file=KIO::open(m_upload?m_stage:m_source,m_upload?QIODevice::ReadWrite:QIODevice::ReadOnly);
    m_file=file;m_job=file;
    connect(file,&KIO::FileJob::redirection,this,[this](KIO::Job*,const QUrl&){fail(i18n("Unexpected streaming redirection."));});
    connect(file,qOverload<KIO::Job*>(&KIO::FileJob::open),this,[this,file](KIO::Job*){
        if(file->size()!=static_cast<KIO::filesize_t>(m_upload?m_prefix:m_size)){
            fail(i18n("The opened remote size changed. The staging file was retained."));return;
        }
        if(!m_local.seek(0)){fail(i18n("Cannot seek the local file."));return;}
        file->seek(0);
    });
    connect(file,&KIO::FileJob::position,this,[this](KIO::Job*,KIO::filesize_t offset){
        if(offset!=0){fail(i18n("Provider refused the verified seek."));return;}
        nextBlock();
    });
    connect(file,&KIO::FileJob::data,this,[this](KIO::Job*,const QByteArray &bytes){
        if(!m_active)return;
        if(bytes.isEmpty()||bytes.size()>m_pending){fail(i18n("Unexpected end or oversized remote block."));return;}
        if(m_phase==Phase::Prefix||m_phase==Phase::Verify){
            if(m_local.read(bytes.size())!=bytes){fail(i18n("Partial or final bytes disagree with the source. Nothing was published."));return;}
        }else if(m_phase==Phase::Transfer&&!m_upload){
            if(m_local.write(bytes)!=bytes.size()){fail(i18n("Could not write the local staging block."));return;}
        }else{fail(i18n("Unexpected remote read."));return;}
        m_offset+=bytes.size();
        if(m_phase==Phase::Transfer)Q_EMIT progress(m_offset,m_prefix);
        if(m_active)nextBlock();
    });
    connect(file,&KIO::FileJob::written,this,[this](KIO::Job*,KIO::filesize_t count){
        if(!m_active)return;
        if(m_phase!=Phase::Transfer||!m_upload||count!=static_cast<KIO::filesize_t>(m_pending)){
            fail(i18n("Incomplete remote write. Verified partial data may be retried."));return;
        }
        m_offset+=m_pending;Q_EMIT progress(m_offset,m_prefix);if(m_active)nextBlock();
    });
    connect(file,&KJob::result,this,[this](KJob *result){
        m_file.clear();m_job.clear();
        if(!m_active)return;
        if(result->error()||m_phase!=Phase::Closing){fail(result->error()?result->errorString():i18n("Remote stream closed unexpectedly."));return;}
        publish();
    });
}
void ResumableSftp::nextBlock(){
    if(!m_active||!m_file)return;
    if(m_phase==Phase::Prefix&&m_offset==m_prefix){
        m_phase=Phase::Transfer;Q_EMIT progress(m_offset,m_prefix);if(!m_active)return;
    }
    if(m_phase==Phase::Transfer&&m_offset==m_size){
        // Verify all bytes before publishing, including data written in this
        // attempt. Neither provider resume flags nor size alone establish integrity.
        if(!m_upload&&!m_local.flush()){fail(i18n("Cannot flush the local staging file."));return;}
        m_phase=Phase::Verify;m_offset=0;
        if(!m_local.seek(0)){fail(i18n("Cannot rewind for verification."));return;}
        m_file->seek(0);return;
    }
    if(m_phase==Phase::Verify&&m_offset==m_size){closeRemote();return;}
    const auto end=m_phase==Phase::Prefix?m_prefix:m_size;
    m_pending=qMin(Block,end-m_offset);
    if(m_pending<=0){fail(i18n("Invalid streaming position."));return;}
    if(m_phase==Phase::Transfer&&m_upload){
        const auto bytes=m_local.read(m_pending);
        if(bytes.size()!=m_pending){fail(i18n("The local source shortened while uploading."));return;}
        m_file->write(bytes);
    }else m_file->read(static_cast<KIO::filesize_t>(m_pending));
}
void ResumableSftp::closeRemote(){
    m_phase=Phase::Closing;
    m_file->close();
}
void ResumableSftp::publish(){
    if(!m_active)return;
    if(m_upload&&!localSourceMatches()){fail(i18n("The local source changed during transfer."));return;}
    if(!m_upload&&(m_local.size()!=m_size||!m_local.flush())){fail(i18n("Local staging verification failed."));return;}
    m_local.close();
    if(m_upload){
        auto *stat=KIO::stat(m_destination,KIO::StatJob::DestinationSide,KIO::StatDefaultDetails,KIO::HideProgressInfo);
        stat->setRedirectionHandlingEnabled(false);m_job=stat;
        connect(stat,&KIO::StatJob::redirection,this,[this](KIO::Job*,const QUrl&){fail(i18n("Unexpected destination redirection."));});
        connect(stat,&KJob::result,this,[this](KJob *done){
            m_job.clear();if(done->error()!=KIO::ERR_DOES_NOT_EXIST){fail(i18n("The remote destination is no longer available. Staging retained."));return;}
            auto *rename=KIO::rename(m_stage,m_destination,KIO::HideProgressInfo);rename->setRedirectionHandlingEnabled(false);m_job=rename;
            connect(rename,&KJob::result,this,[this](KJob *result){
                m_job.clear();if(result->error()){fail(result->errorString());return;}
                m_active=false;Q_EMIT finished(true,{});
            });
        });
    }else{
        auto *stat=KIO::stat(m_source,KIO::HideProgressInfo);stat->setRedirectionHandlingEnabled(false);m_job=stat;
        connect(stat,&KIO::StatJob::redirection,this,[this](KIO::Job*,const QUrl&){fail(i18n("Unexpected source redirection."));});
        connect(stat,&KJob::result,this,[this,stat](KJob *done){
            m_job.clear();const auto info=stat->statResult();
            const QFileInfo stage(m_stage.toLocalFile()),dest(m_destination.toLocalFile());
            if(done->error()||!regular(info)||info.numberValue(KIO::UDSEntry::UDS_SIZE,-1)!=m_size
                ||info.numberValue(KIO::UDSEntry::UDS_MODIFICATION_TIME,-1)!=m_modified
                ||!localRegular(stage)||stage.size()!=m_size||dest.exists()||dest.isSymLink()
                ||QFileInfo(dest.absolutePath()).canonicalFilePath()!=dest.absolutePath()
                ||!QFile::rename(stage.absoluteFilePath(),dest.absoluteFilePath())){
                fail(i18n("Source or destination changed, or the private stage could not be published."));return;
            }
            m_active=false;Q_EMIT finished(true,{});
        });
    }
}
}
