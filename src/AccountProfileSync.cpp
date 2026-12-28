// SPDX-FileCopyrightText: 2026 SnapeTech contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
#include "AccountProfileSync.h"
#include "TabModel.h"
#include "TeamSyncClient.h"
#include "WorkflowStore.h"
#include <KLocalizedString>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLockFile>
#include <QMessageAuthenticationCode>
#include <QRegularExpression>
#include <QSet>
#include <QNetworkRequest>
#include <QSaveFile>
#include <QSslError>
#include <QStandardPaths>
#include <QSettings>
#include <QStringDecoder>
#include <QTemporaryFile>
#include <QtConcurrentRun>
#ifdef KWI_HAVE_ENVELOPE
#include "SecureEnvelope.h"
#include <openssl/crypto.h>
#include <openssl/evp.h>
#include <openssl/rand.h>
#endif
namespace Kwi {
namespace {
const QString SavedService=QStringLiteral("io.github.snapetech_org.kwing.account-sync");
const QString SavedLabel=QStringLiteral("profile-sync-v1");
const QString SavedSetting=QStringLiteral("accountSync/hasSaved");
const QString AutoSetting=QStringLiteral("accountSync/autostart");
constexpr qsizetype MaxSaved=2400;
constexpr qsizetype MaxBox=128*1024+64,MaxIndex=512*1024,MaxRevisions=1024,MaxProfiles=64;
const QRegularExpression NamePattern(QStringLiteral("^kwi-live-(a-[0-9a-f]{32})-([0-9a-f]{32})\\.kwisync$"));
bool validDigest(const QString &s){return QRegularExpression(QStringLiteral("^[0-9a-f]{64}$")).match(s).hasMatch();}
QString hash(const QByteArray &b){return QString::fromLatin1(QCryptographicHash::hash(b,QCryptographicHash::Sha256).toHex());}
void wipe(QByteArray &b){b.fill('\0');b.clear();}
QByteArray readFile(const QString &path,qsizetype limit){
    const QFileInfo info(path);QFile file(path);
    if(info.isSymLink()||!info.isFile()||info.size()<=0||info.size()>limit||!file.open(QIODevice::ReadOnly))return {};
    const auto data=file.read(limit+1);
    return data.size()<=limit&&file.error()==QFileDevice::NoError?data:QByteArray{};
}
bool immutableFile(const QString &directory,const QString &name,const QByteArray &body){
    const auto target=QDir(directory).filePath(name);
    if(QFileInfo::exists(target)||QFileInfo(target).isSymLink())return false;
    QTemporaryFile f(QDir(directory).filePath(QStringLiteral(".account-XXXXXX")));
    if(!f.open()||!f.setPermissions(QFileDevice::ReadOwner|QFileDevice::WriteOwner)||f.write(body)!=body.size()||!f.flush())return false;
    f.close();if(!f.rename(target))return false;f.setAutoRemove(false);return true;
}
}
AccountProfileSync::AccountProfileSync(QObject *parent):QObject(parent){
    m_timer.setInterval(30000);
    connect(&m_timer,&QTimer::timeout,this,&AccountProfileSync::poll);
    connect(&m_scan,&QFutureWatcher<Catalog>::finished,this,&AccountProfileSync::catalogReady);
    connect(&m_credentialJob,&QFutureWatcher<CredentialVault::Result>::finished,this,&AccountProfileSync::credentialFinished);
}
AccountProfileSync::~AccountProfileSync(){
    stop();m_scan.waitForFinished();
    m_credentialJob.waitForFinished();
    if(m_credentialJob.future().isValid()&&m_credentialJob.future().resultCount()>0){
        auto leftover=m_credentialJob.future().takeResult();
        if(leftover.ok&&m_credentialMode==CredentialMode::Store){
            QSettings settings;settings.setValue(SavedSetting,true);settings.setValue(AutoSetting,true);settings.sync();
        }else if(leftover.ok&&m_credentialMode==CredentialMode::Remove){
            QSettings settings;settings.remove(SavedSetting);settings.remove(AutoSetting);settings.sync();
        }
        wipe(leftover.secret);
    }
    // Destruction of children joins their bounded local worker tasks before releasing the cache lock.
    for(auto *child:m_children)delete child;
    m_children.clear();
}
bool AccountProfileSync::available() const{
#ifdef KWI_HAVE_ENVELOPE
    return true;
#else
    return false;
#endif
}
bool AccountProfileSync::keychainAvailable() const{
#if defined(Q_OS_WIN) || defined(Q_OS_MACOS)
    return true;
#else
    return !QStandardPaths::findExecutable(QStringLiteral("secret-tool")).isEmpty();
#endif
}
bool AccountProfileSync::remembered() const{return QSettings().value(SavedSetting,false).toBool();}
bool AccountProfileSync::autoReconnectEnabled() const{return remembered()&&QSettings().value(AutoSetting,false).toBool();}
void AccountProfileSync::disableAutostart(){
    QSettings settings;settings.setValue(AutoSetting,false);settings.sync();
}
QByteArray AccountProfileSync::encodeSavedAccount(const SavedAccount &record){
    if(record.origin.size()>400||TeamSyncClient::teamUrl(record.origin,record.account).isEmpty()
        ||!QRegularExpression(QStringLiteral("^[0-9a-f]{32}\\.[0-9a-f]{64}$")).match(QString::fromLatin1(record.token)).hasMatch()
        ||record.pass.size()<12||record.pass.size()>1024)return {};
    const auto data=QJsonDocument(QJsonObject{{QStringLiteral("version"),1},{QStringLiteral("origin"),record.origin},
        {QStringLiteral("account"),record.account},{QStringLiteral("token"),QString::fromLatin1(record.token)},
        {QStringLiteral("pass"),QString::fromLatin1(record.pass.toBase64(QByteArray::Base64UrlEncoding|QByteArray::OmitTrailingEquals))}}).toJson(QJsonDocument::Compact);
    return data.size()<=MaxSaved?data:QByteArray{};
}
bool AccountProfileSync::decodeSavedAccount(const QByteArray &bytes,SavedAccount &record){
    if(bytes.isEmpty()||bytes.size()>MaxSaved)return false;
    QJsonParseError err;const auto doc=QJsonDocument::fromJson(bytes,&err);
    if(err.error!=QJsonParseError::NoError||!doc.isObject())return false;
    const auto obj=doc.object();
    if(obj.size()!=5||obj.value(QStringLiteral("version")).toInt()!=1)return false;
    SavedAccount decoded;
    decoded.origin=obj.value(QStringLiteral("origin")).toString();decoded.account=obj.value(QStringLiteral("account")).toString();
    decoded.token=obj.value(QStringLiteral("token")).toString().toLatin1();
    const auto encoded=obj.value(QStringLiteral("pass")).toString().toLatin1();
    auto base64=QByteArray::fromBase64Encoding(encoded,QByteArray::Base64UrlEncoding|QByteArray::AbortOnBase64DecodingErrors);
    if(!base64){wipe(decoded.token);return false;}
    decoded.pass=std::move(base64.decoded);
    QStringDecoder utf8(QStringDecoder::Utf8);QString pass=utf8(decoded.pass);const bool validUtf8=!utf8.hasError()&&pass.toUtf8()==decoded.pass;
    pass.fill(QChar::Null);
    auto canonical=encodeSavedAccount(decoded);
    const bool valid=validUtf8&&!canonical.isEmpty()&&canonical==bytes;
    wipe(canonical);
    if(!valid){wipe(decoded.token);wipe(decoded.pass);return false;}
    record=std::move(decoded);return true;
}
bool AccountProfileSync::connectAccount(TabModel *model,const QString &origin,const QString &account,const QString &token,const QString &passphrase,bool confirmed,bool remember){
    if(remembered()||!confirmed||(remember&&!keychainAvailable()))return false;
    if(remember){
        auto raw=encodeSavedAccount({origin,account,token.toLatin1(),passphrase.toUtf8()});
        if(raw.isEmpty()){m_message=i18n("The account address or secret exceeds the credential-store limit.");Q_EMIT changed();return false;}
        wipe(raw);
    }
    if(!start(model,origin,account,token,passphrase,true))return false;
    m_rememberAfterAuth=remember;return true;
}
bool AccountProfileSync::resumeRemembered(TabModel *model,bool confirmed){
    if(!confirmed||busy()||active()||!available()||!keychainAvailable()||!remembered()||!model)return false;
    m_resumeModel=model;credentialOperation(CredentialMode::Read);return true;
}
bool AccountProfileSync::forgetRemembered(bool confirmed){
    if(!confirmed||m_credentialPending||!remembered())return false;
    m_removeFailed=false;disableAutostart();if(active())stop();
    if(!keychainAvailable()){m_removeFailed=true;m_message=i18n("Automatic reconnection disabled. Open the system credential store to remove the saved account.");Q_EMIT changed();return false;}
    credentialOperation(CredentialMode::Remove);return true;
}
bool AccountProfileSync::resetSavedPreference(bool confirmed){
    // This is deliberately separate from forgetting the keychain item. The
    // operating system may not distinguish a missing entry from access denial.
    if(!confirmed||!canResetSavedPreference())return false;
    QSettings settings;settings.remove(SavedSetting);settings.remove(AutoSetting);settings.sync();
    if(settings.status()!=QSettings::NoError){
        m_message=i18n("Could not clear the local account marker. No system credential was changed.");Q_EMIT changed();return false;
    }
    m_removeFailed=false;m_message=i18n("Local account marker cleared. This did not delete or verify any system credential.");Q_EMIT changed();return true;
}
void AccountProfileSync::credentialOperation(CredentialMode mode,QByteArray secret){
    m_credentialMode=mode;m_credentialPending=true;
    m_message=i18n("Waiting for the system credential store…");
    const auto operation=mode==CredentialMode::Store?CredentialVault::Mode::Store:
        mode==CredentialMode::Read?CredentialVault::Mode::Read:CredentialVault::Mode::Remove;
    m_credentialJob.setFuture(QtConcurrent::run([operation,secret=std::move(secret)]() mutable{
        return CredentialVault::operateScoped(operation,SavedService,SavedLabel,std::move(secret),MaxSaved);
    }));Q_EMIT changed();
}
void AccountProfileSync::credentialFinished(){
    auto result=m_credentialJob.future().takeResult();m_credentialPending=false;
    const auto mode=m_credentialMode;
    if(mode==CredentialMode::Read){
        SavedAccount record;
        const auto model=m_resumeModel;m_resumeModel.clear();
        if(result.ok&&model&&decodeSavedAccount(result.secret,record)){
            auto pass=QString::fromUtf8(record.pass);auto token=QString::fromLatin1(record.token);
            const bool started=start(model,record.origin,record.account,token,pass,true);
            pass.fill(QChar::Null);token.fill(QChar::Null);wipe(record.pass);wipe(record.token);
            if(started)m_resumeAfterAuth=true;
            else if(m_message.isEmpty())m_message=i18n("Saved account could not be resumed. Review the account or forget it.");
        }else m_message=i18n("Could not unlock the saved account. No connection was made. Retry or forget the account.");
    }else if(mode==CredentialMode::Store){
        if(result.ok){
            QSettings settings;settings.setValue(SavedSetting,true);settings.setValue(AutoSetting,true);settings.sync();
            m_message=settings.status()==QSettings::NoError?i18n("Account cycle completed. Saved only in the system credential store; reconnects at launch.")
                :i18n("Account saved to the system credential store, but startup preference could not be saved.");
        }else m_message=i18n("Account cycle completed. Credential store refused saving; reconnect manually next launch.");
    }else{
        QSettings settings;
        if(result.ok){settings.remove(SavedSetting);settings.remove(AutoSetting);settings.sync();m_message=i18n("Saved account removed. Automatic reconnection is disabled.");}
        else {m_removeFailed=true;m_message=i18n("Automatic reconnection disabled; the credential store refused removal or the item was missing. Retry or verify removal in the system credential store before clearing the local marker.");}
    }
    wipe(result.secret);Q_EMIT changed();
}
void AccountProfileSync::saveRemembered(){
    m_rememberAfterAuth=false;
    auto raw=encodeSavedAccount({m_origin,m_account,m_token,m_pass});
    if(raw.isEmpty()){m_message=i18n("Account cycle completed. The account could not be saved within credential-store limits.");Q_EMIT changed();return;}
    credentialOperation(CredentialMode::Store,std::move(raw));
}
QString AccountProfileSync::newRecoveryPassphrase() const{
#ifdef KWI_HAVE_ENVELOPE
    QByteArray random(32,'\0');
    if(RAND_bytes(reinterpret_cast<unsigned char*>(random.data()),int(random.size()))!=1)return {};
    const auto encoded=QString::fromLatin1(random.toBase64(QByteArray::Base64UrlEncoding|QByteArray::OmitTrailingEquals));
    wipe(random);return encoded;
#else
    return {};
#endif
}
QString AccountProfileSync::channelFor(const QString &name,const QByteArray &routingKey){
    const QByteArray message=QByteArray("kwing-account-profile/v1:")+name.toUtf8();
    return QStringLiteral("a-")+QString::fromLatin1(QMessageAuthenticationCode::hash(message,routingKey,QCryptographicHash::Sha256).toHex().left(32));
}
bool AccountProfileSync::start(TabModel *model,const QString &origin,const QString &account,const QString &token,const QString &passphrase,bool confirmed){
    if(!confirmed||!available()||m_active||busy()||!model||passphrase.toUtf8().size()<12||passphrase.toUtf8().size()>1024
        ||!QRegularExpression(QStringLiteral("^[0-9a-f]{32}\\.[0-9a-f]{64}$")).match(token).hasMatch())return false;
    auto url=TeamSyncClient::teamUrl(origin,account);
    if(url.isEmpty())return false;
    url.setPath(url.path().chopped(QStringLiteral("packages").size())+QStringLiteral("profile-revisions"));
    const auto root=QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation);
    auto directory=QDir(root).filePath(QStringLiteral("account-sync-v1/")+hash(url.toEncoded()));
    if(root.isEmpty()||!QDir().mkpath(directory)||QFileInfo(directory).isSymLink()
       ||!QFile::setPermissions(directory,QFileDevice::ReadOwner|QFileDevice::WriteOwner|QFileDevice::ExeOwner)){
        m_message=i18n("Cannot create private encrypted account cache.");Q_EMIT changed();return false;
    }
    directory=QFileInfo(directory).canonicalFilePath();
    if(directory.isEmpty())return false;
    auto lock=std::make_unique<QLockFile>(QDir(directory).filePath(QStringLiteral(".sync.lock")));
    lock->setStaleLockTime(0);
    if(!lock->tryLock(0)){m_message=i18n("Another window is synchronizing this account.");Q_EMIT changed();return false;}
    m_directory=directory;m_receipts.clear();
    if(!loadReceipts()){m_message=i18n("Account recovery receipts are damaged. Restore from a verified backup before synchronizing.");Q_EMIT changed();return false;}
    // A profile filename must not create a fast offline passphrase oracle.
    // Derive a separate routing key using the same work factor as the envelope.
#ifdef KWI_HAVE_ENVELOPE
    auto secret=passphrase.toUtf8();const QByteArray salt=QByteArray("kwing-account-routing/v1:")+url.toEncoded();
    QByteArray key(32,'\0');
    const bool derived=PKCS5_PBKDF2_HMAC(secret.constData(),int(secret.size()),
        reinterpret_cast<const unsigned char*>(salt.constData()),int(salt.size()),600000,EVP_sha256(),
        int(key.size()),reinterpret_cast<unsigned char*>(key.data()))==1;
    if(!derived){wipe(secret);wipe(key);return false;}
    m_pass=std::move(secret);m_routingKey=std::move(key);
#else
    return false;
#endif
    m_lock=std::move(lock);m_url=url;m_token=token.toLatin1();m_model=model;
    auto endpoint=url;endpoint.setPath(QString{});m_origin=QString::fromLatin1(endpoint.toEncoded());m_account=account;
    m_active=true;m_timer.start();poll();return true;
}
void AccountProfileSync::poll(){
    if(!m_active||busy()||!m_model)return;
    m_message=i18n("Checking the authenticated account relay…");request(Phase::Index);
}
void AccountProfileSync::request(Phase phase,const QString &name,const QByteArray &payload){
    auto url=m_url;if(!name.isEmpty())url.setPath(url.path()+QLatin1Char('/')+name);
    QNetworkRequest req(url);req.setRawHeader("Authorization","Bearer "+m_token);
    req.setRawHeader("Accept",phase==Phase::Download?"application/octet-stream":"application/json");
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute,QNetworkRequest::ManualRedirectPolicy);
    req.setAttribute(QNetworkRequest::CacheLoadControlAttribute,QNetworkRequest::AlwaysNetwork);
    req.setAttribute(QNetworkRequest::CacheSaveControlAttribute,false);
    req.setAttribute(QNetworkRequest::CookieLoadControlAttribute,QNetworkRequest::Manual);
    req.setAttribute(QNetworkRequest::CookieSaveControlAttribute,QNetworkRequest::Manual);
    req.setAttribute(QNetworkRequest::AuthenticationReuseAttribute,QNetworkRequest::Manual);
    req.setTransferTimeout(15000);
    m_phase=phase;m_name=name;m_body.clear();m_oversized=false;
    if(phase==Phase::Upload)req.setHeader(QNetworkRequest::ContentTypeHeader,QStringLiteral("application/octet-stream"));
    if(!m_network)m_network=new QNetworkAccessManager(this);
    auto *reply=phase==Phase::Upload?m_network->post(req,payload):m_network->get(req);
    m_reply=reply;reply->setReadBufferSize(MaxIndex+1);
    connect(reply,&QNetworkReply::sslErrors,this,[reply](const QList<QSslError>&){reply->abort();});
    connect(reply,&QNetworkReply::readyRead,this,[this,reply]{
        if(m_reply!=reply)return;
        m_body+=reply->readAll();
        if(m_body.size()>(m_phase==Phase::Download?MaxBox:MaxIndex)){m_oversized=true;reply->abort();}
    });
    connect(reply,&QNetworkReply::finished,this,[this,reply]{received(reply);});
    QTimer::singleShot(30000,reply,[reply]{if(reply->isRunning())reply->abort();});
    Q_EMIT changed();
}
void AccountProfileSync::received(QNetworkReply *reply){
    reply->deleteLater();if(m_reply!=reply)return;m_reply.clear();
    m_body+=reply->readAll();
    const auto status=reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    if(status==401||status==403){if(remembered())disableAutostart();stop();m_message=i18n("Account grant expired or was revoked. Reconnect with an approved device token.");Q_EMIT changed();return;}
    if(m_oversized||m_body.size()>(m_phase==Phase::Download?MaxBox:MaxIndex)||reply->error()!=QNetworkReply::NoError
        ||(status!=200&&status!=201)||reply->attribute(QNetworkRequest::RedirectionTargetAttribute).isValid()){
        failed(i18n("Account relay request refused or interrupted. Check trusted HTTPS, writer membership and storage limits. Pending encrypted revisions remain local."));return;
    }
    if(m_phase==Phase::Index){
        const auto obj=QJsonDocument::fromJson(m_body).object();const auto rows=obj.value(QStringLiteral("revisions")).toArray();
        if(obj.value(QStringLiteral("version")).toInt()!=1||obj.value(QStringLiteral("role")).toString()!=QLatin1String("writer")
           ||!obj.value(QStringLiteral("revisions")).isArray()||rows.size()>MaxRevisions){failed(i18n("Unsupported account revision index or missing writer access."));return;}
        QMap<QString,Entry> index;qint64 total=0;
        for(const auto &value:rows){
            const auto row=value.toObject();const auto name=row.value(QStringLiteral("name")).toString(),digest=row.value(QStringLiteral("digest")).toString();
            const auto size=row.value(QStringLiteral("size")).toInteger();
            if(!NamePattern.match(name).hasMatch()||!validDigest(digest)||size<=52||size>MaxBox||total+size>64*1024*1024||index.contains(name)){
                failed(i18n("Invalid account revision index."));return;
            }
            total+=size;index.insert(name,{digest,size});
        }
        for(auto it=m_receipts.cbegin();it!=m_receipts.cend();++it)if(!index.contains(it.key())||index.value(it.key()).digest!=it.value()){
            failed(i18n("Previously acknowledged revisions are missing or changed. Refusing rollback; contact the relay administrator."));return;
        }
        m_remote=index;m_pending.clear();
        for(auto it=index.cbegin();it!=index.cend();++it){
            const auto path=QDir(m_directory).filePath(it.key());
            if(QFileInfo::exists(path)||QFileInfo(path).isSymLink()){
                const auto local=localBytes(it.key());
                if(local.size()!=it->size||hash(local)!=it->digest){failed(i18n("Encrypted cache conflicts with an immutable relay revision."));return;}
            }else m_pending.append(it.key());
        }
        fetchNext();return;
    }
    if(m_phase==Phase::Download){
        const auto expected=m_remote.value(m_name);
        if(m_body.size()!=expected.size||hash(m_body)!=expected.digest||!m_body.startsWith("KWISYNC1")
            ||!immutableFile(m_directory,m_name,m_body)){failed(i18n("Received revision failed immutable cache verification."));return;}
        fetchNext();return;
    }
    if(m_phase==Phase::Upload){
        if(QJsonDocument::fromJson(m_body).object().value(QStringLiteral("digest")).toString()!=m_sentDigest){failed(i18n("Relay returned a different revision digest."));return;}
        const auto local=localBytes(m_name);
        if(hash(local)!=m_sentDigest){failed(i18n("Local immutable revision changed during upload."));return;}
        m_receipts.insert(m_name,m_sentDigest);m_remote.insert(m_name,{m_sentDigest,local.size()});
        if(!saveReceipts()){failed(i18n("Cannot save local acknowledgement receipts."));return;}
        uploadNext();
    }
}
QByteArray AccountProfileSync::localBytes(const QString &name) const{
    return NamePattern.match(name).hasMatch()?readFile(QDir(m_directory).filePath(name),MaxBox):QByteArray{};
}
void AccountProfileSync::fetchNext(){
    if(!m_pending.isEmpty()){m_message=i18n("Fetching %1 encrypted account revisions…",m_pending.size());request(Phase::Download,m_pending.takeFirst());return;}
    for(auto it=m_remote.cbegin();it!=m_remote.cend();++it)m_receipts.insert(it.key(),it->digest);
    if(!saveReceipts()){failed(i18n("Cannot save account revision acknowledgements."));return;}
    scanCatalog();
}
AccountProfileSync::Catalog AccountProfileSync::readCatalog(const QString &directory,QByteArray pass,QByteArray routingKey,Catalog previous){
    Catalog result;
#ifdef KWI_HAVE_ENVELOPE
    const auto files=QDir(directory).entryInfoList({QStringLiteral("kwi-live-a-*.kwisync")},QDir::Files|QDir::Hidden|QDir::System,QDir::Name);
    if(files.size()>MaxRevisions)result.error=QStringLiteral("Account revision limit reached");
    QMap<QString,QString> groups;
    for(const auto &file:files){
        const auto match=NamePattern.match(file.fileName());
        if(!match.hasMatch()||file.isSymLink()||!file.isFile()||file.size()<=52||file.size()>MaxBox){result.error=QStringLiteral("Invalid cached revision");break;}
        if(!groups.contains(match.captured(1)))groups.insert(match.captured(1),file.absoluteFilePath());
    }
    if(groups.size()>MaxProfiles)result.error=QStringLiteral("Account profile limit reached");
    if(result.error.isEmpty())for(auto it=groups.cbegin();it!=groups.cend();++it){
        QString name=previous.channels.key(it.key());
        if(name.isEmpty()){
            const auto box=readFile(it.value(),MaxBox);std::string plain;
            if(!Platform::unseal({box.constData(),static_cast<std::size_t>(box.size())},{pass.constData(),static_cast<std::size_t>(pass.size())},plain)){
                result.error=QStringLiteral("Wrong recovery passphrase or damaged account revision");break;
            }
            const auto obj=QJsonDocument::fromJson(QByteArray(plain.data(),plain.size())).object();
            OPENSSL_cleanse(plain.data(),plain.size());
            name=obj.value(QStringLiteral("document")).toObject().value(QStringLiteral("name")).toString();
        }
        if(!WorkflowStore::validName(name)||channelFor(name,routingKey)!=it.key()||result.channels.contains(name)){
            result.error=QStringLiteral("Invalid account profile identity");break;
        }
        auto graph=ProfileSync::readGraph(directory,it.key(),name,pass,previous.graphs.value(name));
        if(!graph.ok||graph.nodes.isEmpty()){result.error=graph.error.isEmpty()?QStringLiteral("Empty revision graph"):graph.error;break;}
        result.channels.insert(name,it.key());result.graphs.insert(name,std::move(graph.nodes));
    }
    if(result.error.isEmpty())for(auto it=previous.channels.cbegin();it!=previous.channels.cend();++it)if(!result.channels.contains(it.key())){
        result.error=QStringLiteral("Previously authenticated account profile disappeared");break;
    }
    result.ok=result.error.isEmpty();
#endif
    wipe(pass);wipe(routingKey);return result;
}
void AccountProfileSync::scanCatalog(){
    m_phase=Phase::Catalog;m_catalogPending=true;m_message=i18n("Authenticating encrypted account history…");Q_EMIT changed();
    const auto dir=m_directory;const auto pass=m_pass;const auto routingKey=m_routingKey;const auto previous=m_catalog;
    m_scan.setFuture(QtConcurrent::run([dir,pass,routingKey,previous]{return readCatalog(dir,pass,routingKey,previous);}));
}
void AccountProfileSync::catalogReady(){
    auto catalog=m_scan.future().takeResult();m_catalogPending=false;
    if(!m_active){finishStop();return;}
    if(!catalog.ok){failed(catalog.error);return;}
    if(!m_model){stop();return;}
    for(auto it=catalog.graphs.cbegin();it!=catalog.graphs.cend();++it)for(const auto &node:it.value()){
        const auto raw=QJsonDocument(node.document).toJson(QJsonDocument::Indented);
        if(!m_model->teamReview(QStringLiteral("preset"),it.key(),raw).value(QStringLiteral("valid")).toBool()){
            failed(i18n("An authenticated account profile is invalid on this device. No profile was applied in this cycle."));return;
        }
    }
    m_catalog=std::move(catalog);
    m_pending=m_model->syncableProfiles();
    QSet<QString> allNames;for(const auto &name:m_pending)allNames.insert(name);
    for(const auto &name:m_catalog.channels.keys())allNames.insert(name);
    if(allNames.size()>MaxProfiles){failed(i18n("Account limit is 64 editable launch profiles."));return;}
    for(auto it=m_children.begin();it!=m_children.end();){
        if(!m_pending.contains(it.key())){delete it.value();it=m_children.erase(it);}else ++it;
    }
    m_phase=Phase::Profiles;processNext();
}
void AccountProfileSync::processNext(){
    if(!m_active||!m_model){stop();return;}
    if(m_pending.isEmpty()){
        const auto local=QDir(m_directory).entryList({QStringLiteral("kwi-live-a-*.kwisync")},QDir::Files|QDir::Hidden|QDir::System,QDir::Name);
        if(local.size()>MaxRevisions){failed(i18n("Account history quota reached."));return;}
        m_pending.clear();
        QSet<QString> pending;
        for(const auto &file:local){
            if(!NamePattern.match(file).hasMatch()){failed(i18n("Invalid local account revision filename."));return;}
            if(!m_remote.contains(file))pending.insert(file);
        }
        // Publish parents before descendants, even after an interrupted
        // previous cycle. A remotely observed prefix should be a valid DAG.
        // New nodes created by this cycle's per-profile operations only refer
        // to the already authenticated catalog or acknowledged revisions.
        for(auto it=m_catalog.graphs.cbegin();it!=m_catalog.graphs.cend();++it){
            const QString prefix=QStringLiteral("kwi-live-")+m_catalog.channels.value(it.key())+QLatin1Char('-');
            QSet<QString> remaining;
            for(const auto &node:it.value())if(pending.contains(prefix+node.id+QStringLiteral(".kwisync")))remaining.insert(node.id);
            while(!remaining.isEmpty()){
                QStringList ready;
                for(const auto &id:remaining){
                    bool parentsReady=true;
                    for(const auto &parent:it.value().value(id).parents)if(remaining.contains(parent)){parentsReady=false;break;}
                    if(parentsReady)ready.append(id);
                }
                if(ready.isEmpty()){failed(i18n("Invalid pending revision ancestry."));return;}
                ready.sort();
                for(const auto &id:ready){
                    const QString name=prefix+id+QStringLiteral(".kwisync");
                    m_pending.append(name);pending.remove(name);remaining.remove(id);
                }
            }
        }
        // At most one new immutable node per managed profile operation.
        QStringList newNodes=pending.values();newNodes.sort();m_pending.append(newNodes);
        uploadNext();return;
    }
    const auto name=m_pending.takeFirst();
    auto *child=m_children.value(name);
    if(!child){
        child=new ProfileSync(this);m_children.insert(name,child);
        connect(child,&ProfileSync::changed,this,[this,guard=QPointer<ProfileSync>(child)]{if(guard)childChanged(guard);},Qt::QueuedConnection);
        m_current=child;
        if(!child->startManaged(m_model,QUrl::fromLocalFile(m_directory),channelFor(name,m_routingKey),name,QString::fromUtf8(m_pass))){
            m_current.clear();m_children.remove(name);child->deleteLater();failed(i18n("Cannot synchronize an editable account profile."));return;
        }
    }else{m_current=child;child->poll();}
    m_message=i18n("Synchronizing profile %1…",name);Q_EMIT changed();
}
void AccountProfileSync::childChanged(ProfileSync *child){
    if(!m_active){finishStop();return;}
    if(m_current!=child||child->busy())return;
    m_current.clear();
    if(m_phase==Phase::Profiles)processNext();
    else if(m_phase==Phase::Resolution){m_phase=Phase::Profiles;m_pending.clear();processNext();}
}
void AccountProfileSync::uploadNext(){
    if(m_pending.isEmpty()){
        m_phase=Phase::Idle;m_message=i18n("Account cycle completed. Review profile-specific conflicts and recovery items. No session was launched.");
        if(m_rememberAfterAuth){saveRemembered();return;}
        if(m_resumeAfterAuth){m_resumeAfterAuth=false;QSettings settings;settings.setValue(AutoSetting,true);settings.sync();}
        Q_EMIT changed();return;
    }
    const auto name=m_pending.takeFirst();const auto data=localBytes(name);
    if(data.size()<=52||!data.startsWith("KWISYNC1")){failed(i18n("Cannot publish invalid encrypted account revision."));return;}
    m_sentDigest=hash(data);m_message=i18n("Publishing authenticated account revisions…");request(Phase::Upload,name,data);
}
QVariantList AccountProfileSync::profiles() const{
    QVariantList rows;QStringList names=m_catalog.channels.keys();
    for(const auto &name:m_children.keys())if(!names.contains(name))names.append(name);
    names.sort(Qt::CaseInsensitive);
    for(const auto &name:names){
        auto *child=m_children.value(name);QString detail,status;QVariantList choices;
        if(child){detail=child->conflict();status=child->message();choices=child->choices();}
        else{
            status=i18n("Available for device recovery; not imported.");
            if(m_model&&m_model->teamNames(QStringLiteral("preset")).contains(name)){
                rows.append(QVariantMap{{QStringLiteral("name"),name},{QStringLiteral("status"),i18n("An existing non-editable profile uses this name. Recovery will not overwrite it.")},{QStringLiteral("detail"),QString{}},{QStringLiteral("choices"),QVariantList{}}});continue;
            }
            const auto graph=m_catalog.graphs.value(name);QJsonArray docs;
            for(const auto &id:ProfileSync::heads(graph)){
                docs.append(QJsonObject{{QStringLiteral("revision"),id},{QStringLiteral("preset"),graph.value(id).document}});
                choices.append(QVariantMap{{QStringLiteral("id"),id},{QStringLiteral("label"),i18n("Restore reviewed revision %1",id.left(10))}});
            }
            detail=QString::fromUtf8(QJsonDocument(docs).toJson(QJsonDocument::Indented));
        }
        rows.append(QVariantMap{{QStringLiteral("name"),name},{QStringLiteral("status"),status},{QStringLiteral("detail"),detail},{QStringLiteral("choices"),choices}});
    }
    return rows;
}
bool AccountProfileSync::choose(const QString &name,const QString &revision,bool confirmed){
    if(!confirmed||!m_active||busy()||!m_model)return false;
    if(auto *child=m_children.value(name)){
        m_current=child;m_phase=Phase::Resolution;
        if(!child->resolve(revision,true)){m_current.clear();m_phase=Phase::Idle;return false;}
        Q_EMIT changed();return true;
    }
    const auto graph=m_catalog.graphs.value(name);
    if(!ProfileSync::heads(graph).contains(revision)||m_model->teamNames(QStringLiteral("preset")).contains(name))return false;
    const auto raw=QJsonDocument(graph.value(revision).document).toJson(QJsonDocument::Indented);
    const auto review=m_model->teamReview(QStringLiteral("preset"),name,raw);
    if(!review.value(QStringLiteral("valid")).toBool()||review.value(QStringLiteral("conflict")).toBool()
        ||!m_model->teamImport(QStringLiteral("preset"),name,raw,review.value(QStringLiteral("revision")).toString(),false,true,true,true,true)){
        failed(i18n("Recovery failed; an existing or invalid device profile was not replaced."));return false;
    }
    poll();return true;
}
void AccountProfileSync::failed(const QString &reason){
    m_phase=Phase::Idle;m_pending.clear();m_current.clear();m_body.clear();m_message=reason;Q_EMIT changed();
}
bool AccountProfileSync::loadReceipts(){
    const auto path=QDir(m_directory).filePath(QStringLiteral("acknowledged.json"));
    if(QFileInfo(path).isSymLink())return false;
    if(!QFileInfo::exists(path))return true;
    const auto raw=readFile(path,MaxIndex);const auto obj=QJsonDocument::fromJson(raw).object();
    if(obj.value(QStringLiteral("version")).toInt()!=1||!obj.value(QStringLiteral("revisions")).isObject())return false;
    const auto records=obj.value(QStringLiteral("revisions")).toObject();if(records.size()>MaxRevisions)return false;
    for(auto it=records.begin();it!=records.end();++it){
        if(!NamePattern.match(it.key()).hasMatch()||!validDigest(it.value().toString()))return false;
        m_receipts.insert(it.key(),it.value().toString());
    }
    return true;
}
bool AccountProfileSync::saveReceipts(){
    QJsonObject records;for(auto it=m_receipts.cbegin();it!=m_receipts.cend();++it)records.insert(it.key(),it.value());
    const auto raw=QJsonDocument(QJsonObject{{QStringLiteral("version"),1},{QStringLiteral("revisions"),records}}).toJson(QJsonDocument::Compact);
    const auto path=QDir(m_directory).filePath(QStringLiteral("acknowledged.json"));QSaveFile file(path);file.setDirectWriteFallback(false);
    return !QFileInfo(path).isSymLink()&&file.open(QIODevice::WriteOnly)&&file.setPermissions(QFileDevice::ReadOwner|QFileDevice::WriteOwner)
        &&file.write(raw)==raw.size()&&file.commit();
}
void AccountProfileSync::stop(){
    m_active=false;m_timer.stop();m_stopping=true;m_rememberAfterAuth=false;m_resumeAfterAuth=false;m_resumeModel.clear();
    if(m_reply){auto *reply=m_reply.data();m_reply.clear();reply->disconnect(this);reply->abort();reply->deleteLater();}
    for(auto *child:m_children)child->stop();
    wipe(m_token);wipe(m_pass);wipe(m_routingKey);m_model.clear();m_pending.clear();m_current.clear();
    finishStop();
}
void AccountProfileSync::finishStop(){
    if(m_active||!m_stopping||m_catalogPending)return;
    for(auto *child:m_children)if(child->busy())return;
    for(auto *child:m_children)child->deleteLater();
    m_children.clear();m_catalog={};m_remote.clear();m_receipts.clear();m_lock.reset();m_body.clear();
    m_phase=Phase::Idle;m_stopping=false;m_message=i18n("Account sync stopped. Encrypted cached revisions remain for recovery; bearer and passphrase are no longer retained.");Q_EMIT changed();
}
}
