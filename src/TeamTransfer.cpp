// SPDX-FileCopyrightText: 2026 SnapeTech contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
#include "TeamTransfer.h"
#include "TabModel.h"
#include "WorkflowStore.h"
#include <KLocalizedString>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryFile>
#include <QUuid>
#include <QtConcurrentRun>
#ifdef KWI_HAVE_ENVELOPE
#include "SecureEnvelope.h"
#include <openssl/crypto.h>
#endif
namespace Kwi {
namespace {
constexpr qsizetype Limit=2*1024*1024+52;
bool validPass(const QString &value){const auto n=value.toUtf8().size();return n>=12&&n<=1024&&!value.contains(QChar::Null);}
QString localPath(const QUrl &url){
    const QFileInfo info(url.toLocalFile());
    if(!url.isLocalFile()||!url.host().isEmpty()||!info.isAbsolute()||info.isSymLink()||info.suffix()!=QLatin1String("kwisync"))return {};
    const auto parent=QFileInfo(info.absolutePath()).canonicalFilePath();
    return parent.isEmpty()?QString{}:QDir(parent).filePath(info.fileName());
}
void wipe(QByteArray &bytes){bytes.fill('\0');bytes.clear();}
}
TeamTransfer::TeamTransfer(QObject *parent):QObject(parent)
{
    connect(&m_watch,&QFileSystemWatcher::directoryChanged,this,[this]{Q_EMIT changed();});
    connect(&m_job,&QFutureWatcher<Result>::finished,this,[this]{
        auto future=m_job.future();auto result=future.takeResult();
        m_busy=false;
        if(m_discard){wipe(result.bytes);m_discard=false;Q_EMIT changed();return;}
        if(!result.ok)m_message=i18n("Encrypted transfer failed. Check the passphrase, file, provider and destination. Nothing was imported.");
        else if(m_incoming)unpack(std::move(result.bytes));
        else {m_message=i18n("Encrypted package saved. Share the password through a separate trusted channel.");wipe(m_payload);wipe(m_document);m_preview.clear();}
        Q_EMIT changed();
    });
}
bool TeamTransfer::available() const {
#ifdef KWI_HAVE_ENVELOPE
    return true;
#else
    return false;
#endif
}
QVariantList TeamTransfer::packages() const{
    QVariantList result;
    if(m_folder.isEmpty())return result;
    const auto files=QDir(m_folder).entryInfoList({QStringLiteral("*.kwisync")},QDir::Files|QDir::NoSymLinks,QDir::Time);
    for(const auto &file:files){
        if(file.size()>Limit)continue;
        result.append(QVariantMap{{QStringLiteral("name"),file.fileName()},{QStringLiteral("url"),QUrl::fromLocalFile(file.absoluteFilePath())}});
        if(result.size()>=256)break;
    }
    return result;
}
bool TeamTransfer::watchFolder(const QUrl &url){
    if(!url.isLocalFile()||!url.host().isEmpty())return false;
    const QFileInfo info(url.toLocalFile());
    const auto path=info.canonicalFilePath();
    if(!info.isDir()||info.isSymLink()||path.isEmpty())return false;
    if(!m_watch.directories().isEmpty())m_watch.removePaths(m_watch.directories());
    if(!m_watch.addPath(path))return false;
    m_folder=path;Q_EMIT changed();return true;
}
bool TeamTransfer::prepare(TabModel *model,const QString &kind,const QString &name,bool command,bool directory,bool container,bool appearance){
    if(busy()||!available()||!model)return false;
    clear();
    const auto document=model->teamDocument(kind,name,command,directory,container,appearance);
    const auto json=QJsonDocument::fromJson(document);
    if(document.isEmpty()||!json.isObject())return false;
    m_review=model->teamReview(kind,name,document);
    if(!m_review.value(QStringLiteral("valid")).toBool())return false;
    m_document=document;m_kind=kind;m_name=name;m_model=model;
    m_preview=QString::fromUtf8(json.toJson(QJsonDocument::Indented));
    m_payload=QJsonDocument(QJsonObject{{QStringLiteral("format"),QStringLiteral("kwing-team-item")},
        {QStringLiteral("version"),1},{QStringLiteral("kind"),kind},{QStringLiteral("name"),name},
        {QStringLiteral("id"),QUuid::createUuid().toString(QUuid::WithoutBraces)},
        {QStringLiteral("document"),json.object()}}).toJson(QJsonDocument::Compact);
    m_message=i18n("Review the exact portable item before encrypting. Remove secrets embedded in your own commands or labels.");
    Q_EMIT changed();return true;
}
bool TeamTransfer::exportEncrypted(const QUrl &file,const QString &pass,bool confirmed){
    if(busy()||m_incoming||!available()||!confirmed||m_payload.isEmpty()||!validPass(pass)||localPath(file).isEmpty())return false;
    m_busy=true;m_discard=false;
    const auto payload=m_payload;
    m_job.setFuture(QtConcurrent::run([payload,file,passphrase=pass.toUtf8()]()mutable{return encrypt(payload,std::move(passphrase),file);}));
    Q_EMIT changed();return true;
}
bool TeamTransfer::openEncrypted(TabModel *model,const QUrl &file,const QString &pass){
    if(busy()||!available()||!model||!validPass(pass)||localPath(file).isEmpty())return false;
    clear();m_model=model;m_incoming=true;m_busy=true;m_discard=false;
    m_message=i18n("Authenticating and decrypting the package…");
    m_job.setFuture(QtConcurrent::run([file,passphrase=pass.toUtf8()]()mutable{return decrypt(file,std::move(passphrase));}));
    Q_EMIT changed();return true;
}
void TeamTransfer::unpack(QByteArray bytes){
    const auto doc=QJsonDocument::fromJson(bytes).object();
    wipe(bytes);
    if(!m_model||doc.value(QStringLiteral("format")).toString()!=QLatin1String("kwing-team-item")
        ||doc.value(QStringLiteral("version")).toInt()!=1||!doc.value(QStringLiteral("document")).isObject()){
        m_message=i18n("Authenticated package has an unsupported format.");return;
    }
    const auto kind=doc.value(QStringLiteral("kind")).toString(),name=doc.value(QStringLiteral("name")).toString();
    const auto payload=QJsonDocument(doc.value(QStringLiteral("document")).toObject()).toJson(QJsonDocument::Compact);
    const auto review=m_model->teamReview(kind,name,payload);
    if(!review.value(QStringLiteral("valid")).toBool()){m_message=i18n("Package item is invalid or the destination store cannot be reviewed.");return;}
    m_kind=kind;m_name=name;m_document=payload;m_review=review;
    m_preview=QString::fromUtf8(QJsonDocument(QJsonObject{{QStringLiteral("incoming"),doc.value(QStringLiteral("document"))},
        {QStringLiteral("destinationReview"),QJsonObject::fromVariantMap(review)}}).toJson(QJsonDocument::Indented));
    m_message=i18n("Authenticated package. Review the item and local conflicts. No action runs until you apply it.");
}
bool TeamTransfer::apply(bool replace,bool command,bool directory,bool container,bool appearance,bool confirmed){
    if(busy()||!m_incoming||!m_model||!confirmed||m_document.isEmpty()||!m_review.value(QStringLiteral("valid")).toBool())return false;
    if(!m_model->teamImport(m_kind,m_name,m_document,m_review.value(QStringLiteral("revision")).toString(),replace,command,directory,container,appearance)){
        m_message=i18n("Import refused: the destination changed, conflicts, or is unreadable. Reopen the package to review again.");Q_EMIT changed();return false;
    }
    clear();m_message=i18n("Item imported locally. Nothing was launched.");Q_EMIT changed();return true;
}
void TeamTransfer::clear(){
    if(m_busy)m_discard=true;
    wipe(m_document);wipe(m_payload);m_preview.clear();m_review.clear();m_kind.clear();m_name.clear();m_message.clear();m_model.clear();m_incoming=false;
    Q_EMIT changed();
}
TeamTransfer::Result TeamTransfer::encrypt(const QByteArray &bytes,QByteArray pass,const QUrl &file){
    Result result;
#ifdef KWI_HAVE_ENVELOPE
    std::string sealed;
    const bool ok=Platform::seal({bytes.constData(),static_cast<std::size_t>(bytes.size())},{pass.constData(),static_cast<std::size_t>(pass.size())},sealed);
    const auto path=localPath(file);
    if(ok&&!path.isEmpty()&&!QFileInfo::exists(path)){
        QTemporaryFile target(QDir(QFileInfo(path).absolutePath()).filePath(QStringLiteral(".kwi-encrypted-XXXXXX")));
        if(target.open()&&target.setPermissions(QFileDevice::ReadOwner|QFileDevice::WriteOwner)
            &&target.write(sealed.data(),sealed.size())==static_cast<qint64>(sealed.size())&&target.flush()){
            target.close();
            if(target.rename(path)){target.setAutoRemove(false);result.ok=true;}
        }
    }
#endif
    wipe(pass);return result;
}
TeamTransfer::Result TeamTransfer::decrypt(const QUrl &file,QByteArray pass){
    Result result;
#ifdef KWI_HAVE_ENVELOPE
    const auto path=localPath(file);QFile source(path);
    if(!path.isEmpty()&&QFileInfo(path).isFile()&&source.open(QIODevice::ReadOnly)&&source.size()<=Limit){
        const auto data=source.read(Limit+1);std::string plain;
        if(data.size()<=Limit&&source.error()==QFileDevice::NoError
            &&Platform::unseal({data.constData(),static_cast<std::size_t>(data.size())},{pass.constData(),static_cast<std::size_t>(pass.size())},plain)){
            result.bytes=QByteArray(plain.data(),plain.size());result.ok=true;
            OPENSSL_cleanse(plain.data(),plain.size());
        }
    }
#endif
    wipe(pass);return result;
}
}
