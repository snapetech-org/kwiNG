// SPDX-FileCopyrightText: 2026 SnapeTech contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
#include "TeamSyncClient.h"
#include <KLocalizedString>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSet>
#include <QSslError>
#include <QTemporaryFile>
namespace Kwi {
namespace {
constexpr qsizetype MaxEnvelope=2*1024*1024+52,MaxIndex=256*1024;
bool idValid(const QString &id){return QRegularExpression(QStringLiteral("^[0-9a-f]{64}$")).match(id).hasMatch();}
QString digest(const QByteArray &bytes){return QString::fromLatin1(QCryptographicHash::hash(bytes,QCryptographicHash::Sha256).toHex());}
QString localPath(const QUrl &url){
    const QFileInfo info(url.toLocalFile());
    if(!url.isLocalFile()||!url.host().isEmpty()||!info.isAbsolute()||info.isSymLink()||info.suffix()!=QLatin1String("kwisync"))return {};
    const auto parent=QFileInfo(info.absolutePath()).canonicalFilePath();
    return parent.isEmpty()?QString{}:QDir(parent).filePath(info.fileName());
}
}
TeamSyncClient::TeamSyncClient(QObject *parent):QObject(parent){
    m_poll.setInterval(60000);
    connect(&m_poll,&QTimer::timeout,this,[this]{if(connected()&&!busy())refresh();});
}
QUrl TeamSyncClient::teamUrl(const QString &origin,const QString &team){
    QUrl url(origin,QUrl::StrictMode);
    if(!url.isValid()||url.scheme()!=QLatin1String("https")||url.host().isEmpty()||!url.userInfo().isEmpty()
        ||url.hasQuery()||url.hasFragment()||(!url.path().isEmpty()&&url.path()!=QLatin1String("/"))
        ||!QRegularExpression(QStringLiteral("^[a-z0-9][a-z0-9-]{0,63}$")).match(team).hasMatch())return {};
    url.setPath(QStringLiteral("/v1/teams/")+team+QStringLiteral("/packages"));return url;
}
bool TeamSyncClient::validEnvelope(const QByteArray &bytes){return bytes.size()>52&&bytes.size()<=MaxEnvelope&&bytes.startsWith("KWISYNC1");}
bool TeamSyncClient::reject(const QString &message){m_message=message;Q_EMIT changed();return false;}
bool TeamSyncClient::connectTeam(const QString &origin,const QString &team,const QString &token){
    if(busy()||!QRegularExpression(QStringLiteral("^[0-9a-f]{32}\\.[0-9a-f]{64}$")).match(token).hasMatch())return reject(i18n("Use a valid team member token."));
    const auto url=teamUrl(origin,team);
    if(url.isEmpty())return reject(i18n("Enter a verified HTTPS origin and team identifier. No credentials in the URL."));
    disconnectTeam();m_url=url;m_token=token.toLatin1();return refresh();
}
bool TeamSyncClient::refresh(){return !busy()&&!m_url.isEmpty()&&!m_token.isEmpty()&&start(Operation::List,m_url);}
bool TeamSyncClient::publish(const QUrl &file,bool confirmed){
    if(!confirmed||!connected()||!writable()||busy())return false;
    const auto path=localPath(file);QFile source(path);
    if(path.isEmpty()||!QFileInfo(path).isFile()||!source.open(QIODevice::ReadOnly)||source.size()>MaxEnvelope)return reject(i18n("Select a regular encrypted .kwisync file."));
    const auto bytes=source.read(MaxEnvelope+1);
    if(!validEnvelope(bytes)||source.error()!=QFileDevice::NoError)return reject(i18n("Only versioned encrypted packages can be published."));
    m_expected=digest(bytes);return start(Operation::Publish,m_url,bytes);
}
bool TeamSyncClient::download(const QString &id,const QUrl &destination,bool confirmed){
    if(!confirmed||!connected()||busy()||!idValid(id))return false;
    bool found=false;for(const auto &row:m_packages)if(row.toMap().value(QStringLiteral("id")).toString()==id)found=true;
    const auto path=localPath(destination);
    if(!found||path.isEmpty()||QFileInfo::exists(path))return reject(i18n("Choose a reviewed package and a new local .kwisync file."));
    auto url=m_url;url.setPath(url.path()+QLatin1Char('/')+id);
    m_destination=destination;m_expected=id;return start(Operation::Download,url);
}
bool TeamSyncClient::start(Operation operation,const QUrl &url,const QByteArray &bytes){
    QNetworkRequest request(url);
    request.setRawHeader("Authorization","Bearer "+m_token);
    request.setRawHeader("Accept",operation==Operation::Download?"application/octet-stream":"application/json");
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute,QNetworkRequest::ManualRedirectPolicy);
    request.setAttribute(QNetworkRequest::CacheLoadControlAttribute,QNetworkRequest::AlwaysNetwork);
    request.setAttribute(QNetworkRequest::CacheSaveControlAttribute,false);
    request.setAttribute(QNetworkRequest::CookieLoadControlAttribute,QNetworkRequest::Manual);
    request.setAttribute(QNetworkRequest::CookieSaveControlAttribute,QNetworkRequest::Manual);
    request.setAttribute(QNetworkRequest::AuthenticationReuseAttribute,QNetworkRequest::Manual);
    request.setTransferTimeout(15000);
    if(operation==Operation::Publish)request.setHeader(QNetworkRequest::ContentTypeHeader,QStringLiteral("application/octet-stream"));
    m_operation=operation;m_bytes.clear();m_oversized=false;
    if(!m_network)m_network=new QNetworkAccessManager(this);
    auto *reply=operation==Operation::Publish?m_network->post(request,bytes):m_network->get(request);
    m_reply=reply;reply->setReadBufferSize(MaxEnvelope+1);
    connect(reply,&QNetworkReply::sslErrors,this,[reply](const QList<QSslError> &){reply->abort();});
    connect(reply,&QNetworkReply::readyRead,this,[this,reply]{
        if(m_reply!=reply)return;
        const auto limit=m_operation==Operation::Download?MaxEnvelope:MaxIndex;
        m_bytes+=reply->readAll();
        if(m_bytes.size()>limit){m_oversized=true;reply->abort();}
    });
    connect(reply,&QNetworkReply::finished,this,[this,reply]{finished(reply);});
    m_message=i18n("Contacting the authenticated team relay…");Q_EMIT changed();return true;
}
void TeamSyncClient::finished(QNetworkReply *reply){
    reply->deleteLater();if(m_reply!=reply)return;
    m_reply.clear();m_bytes+=reply->readAll();
    const auto limit=m_operation==Operation::Download?MaxEnvelope:MaxIndex;
    const int status=reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    if(m_oversized||m_bytes.size()>limit||reply->error()!=QNetworkReply::NoError
        ||(status!=200&&status!=201)||reply->attribute(QNetworkRequest::RedirectionTargetAttribute).isValid()){
        if(status==401||status==403){m_connected=false;m_writer=false;m_poll.stop();m_packages.clear();}
        reject(i18n("Relay request failed or was refused. Check HTTPS trust, membership, connection and limits. No item was applied."));return;
    }
    if(m_operation==Operation::List){
        const auto obj=QJsonDocument::fromJson(m_bytes).object();const auto rows=obj.value(QStringLiteral("packages")).toArray();
        const auto role=obj.value(QStringLiteral("role")).toString();QVariantList result;QSet<QString> seen;
        if(obj.value(QStringLiteral("version")).toInt()!=1||!obj.value(QStringLiteral("packages")).isArray()||rows.size()>256
            ||(role!=QLatin1String("reader")&&role!=QLatin1String("writer"))){reject(i18n("Unsupported relay index."));return;}
        for(const auto &value:rows){
            const auto row=value.toObject();const auto id=row.value(QStringLiteral("id")).toString();
            const auto size=row.value(QStringLiteral("size")).toInteger(),created=row.value(QStringLiteral("created")).toInteger();
            const auto uploader=row.value(QStringLiteral("uploader")).toString();
            if(!idValid(id)||seen.contains(id)||size<=52||size>MaxEnvelope||created<=0||uploader.size()>80){reject(i18n("Invalid relay package metadata."));return;}
            seen.insert(id);result.append(QVariantMap{{QStringLiteral("id"),id},{QStringLiteral("size"),size},{QStringLiteral("created"),created},{QStringLiteral("uploader"),uploader}});
        }
        m_packages=result;m_connected=true;m_writer=role==QLatin1String("writer");m_poll.start();
        m_message=i18n("%1 encrypted packages. Incoming items are never applied automatically.",result.size());
    }else if(m_operation==Operation::Publish){
        if(QJsonDocument::fromJson(m_bytes).object().value(QStringLiteral("id")).toString()!=m_expected){reject(i18n("Relay returned a different package identity."));return;}
        m_message=i18n("Encrypted package published.");Q_EMIT changed();refresh();return;
    }else{
        const auto path=localPath(m_destination);
        if(!validEnvelope(m_bytes)||digest(m_bytes)!=m_expected||path.isEmpty()||QFileInfo::exists(path)){
            reject(i18n("Package integrity or destination check failed; no local file was written."));return;
        }
        QTemporaryFile file(QDir(QFileInfo(path).absolutePath()).filePath(QStringLiteral(".kwi-relay-XXXXXX")));
        if(!file.open()||!file.setPermissions(QFileDevice::ReadOwner|QFileDevice::WriteOwner)||file.write(m_bytes)!=m_bytes.size()||!file.flush()){
            reject(i18n("Cannot write a private encrypted package."));return;}
        file.close();if(!file.rename(path)){reject(i18n("Cannot save the new package without overwriting."));return;}
        file.setAutoRemove(false);m_message=i18n("Package downloaded. Enter its independent encryption passphrase to review and apply.");
        Q_EMIT downloaded(m_destination);
    }
    m_bytes.clear();Q_EMIT changed();
}
void TeamSyncClient::disconnectTeam(){
    m_poll.stop();if(m_reply){auto *reply=m_reply.data();m_reply.clear();reply->disconnect(this);reply->abort();reply->deleteLater();}
    m_token.fill('\0');m_token.clear();m_bytes.clear();m_packages.clear();m_url.clear();m_destination.clear();m_expected.clear();
    m_connected=false;m_writer=false;m_message.clear();Q_EMIT changed();
}
}
