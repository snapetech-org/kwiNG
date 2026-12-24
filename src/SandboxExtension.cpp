// SPDX-License-Identifier: GPL-3.0-only
#include "SandboxExtension.h"
#include "WorkflowStore.h"
#include "TabModel.h"
#include "TerminalSession.h"
#include <KLocalizedString>
#include <QCryptographicHash>
#include <QDir>
#include <QDesktopServices>
#include <QJsonArray>
#include <QLockFile>
#include <QSaveFile>
#include <QSet>
#include <QUuid>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcessEnvironment>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QStringDecoder>
#include <QVariantMap>
#ifdef KWI_HAVE_ENVELOPE
#include <openssl/evp.h>
#endif
namespace Kwi {
namespace {
constexpr qsizetype MaxModule=2*1024*1024,MaxOutput=32*1024,MaxPackage=3*1024*1024,MaxRecord=5*1024*1024;
constexpr int MaxInstalled=16;
bool rawModule(const QByteArray &bytes){
    return bytes.size()>=8&&bytes.size()<=MaxModule&&bytes.startsWith(QByteArray("\0asm\1\0\0\0",8));
}
bool matches(const QString &text,const QString &pattern){const auto match=QRegularExpression(pattern).match(text);return match.hasMatch()&&match.capturedLength()==text.size();}
struct SignedPackage { QByteArray module;QString fingerprint,title,id;bool actions{}; };
QString digest(const QByteArray &bytes){return QString::fromLatin1(QCryptographicHash::hash(bytes,QCryptographicHash::Sha256).toHex());}
bool validId(const QString &id){return matches(id,QStringLiteral("^[a-z0-9][a-z0-9.-]{0,63}$"));}
bool safeLine(const QString &value,qsizetype max){return !value.isEmpty()&&value.size()<=max&&WorkflowStore::validText(value)
    &&!value.contains(QLatin1Char('\n'))&&!value.contains(QLatin1Char('\t'));}
bool trustedHttps(const QString &value){
    const QUrl url(value,QUrl::StrictMode);
    return safeLine(value,2048)&&url.isValid()&&url.scheme()==QLatin1String("https")&&!url.host().isEmpty()&&url.userInfo().isEmpty();
}
QString registryPath(bool create=false){
    const auto root=QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation);
    if(root.isEmpty())return {};
    const auto path=QDir(root).filePath(QStringLiteral("signed-extensions"));
    if(QFileInfo(path).isSymLink())return {};
    if(!QFileInfo::exists(path)){
        if(!create||!QDir().mkpath(path)||!QFile::setPermissions(path,QFileDevice::ReadOwner|QFileDevice::WriteOwner|QFileDevice::ExeOwner))return {};
    }
    return QFileInfo(path).isDir()?path:QString{};
}
QString installedPath(const QString &root,const QString &id){return validId(id)&&!root.isEmpty()?QDir(root).filePath(id+QStringLiteral(".installed")):QString{};}

SignedPackage verifiedPackage(const QByteArray &bytes){
#ifdef KWI_HAVE_ENVELOPE
    if(bytes.size()>MaxPackage)return {};
    QJsonParseError error;const auto doc=QJsonDocument::fromJson(bytes,&error);
    if(error.error!=QJsonParseError::NoError||!doc.isObject())return {};
    const auto obj=doc.object();
    if(obj.size()!=9||obj.value(QStringLiteral("version")).toInt()!=1)return {};
    for(const auto &key:{QStringLiteral("id"),QStringLiteral("name"),QStringLiteral("release"),QStringLiteral("abi"),
        QStringLiteral("capability"),QStringLiteral("publisherKey"),QStringLiteral("module"),QStringLiteral("signature")})
        if(!obj.value(key).isString())return {};
    const auto id=obj.value(QStringLiteral("id")).toString(),name=obj.value(QStringLiteral("name")).toString(),
        release=obj.value(QStringLiteral("release")).toString(),abi=obj.value(QStringLiteral("abi")).toString(),
        capability=obj.value(QStringLiteral("capability")).toString(),key=obj.value(QStringLiteral("publisherKey")).toString(),
        signature=obj.value(QStringLiteral("signature")).toString(),encoded=obj.value(QStringLiteral("module")).toString();
    if(!matches(id,QStringLiteral("^[a-z0-9][a-z0-9.-]{0,63}$"))||!matches(name,QStringLiteral("^[A-Za-z0-9][A-Za-z0-9 ._()&+-]{0,79}$"))
        ||!matches(release,QStringLiteral("^[0-9][A-Za-z0-9.+-]{0,47}$"))||abi!=QLatin1String("wasi-preview1")||(capability!=QLatin1String("explicit-context-draft")&&capability!=QLatin1String("explicit-context-actions-v2"))
        ||!matches(key,QStringLiteral("^[0-9a-f]{64}$"))||!matches(signature,QStringLiteral("^[0-9a-f]{128}$"))
        ||encoded.size()>((MaxModule+2)/3)*4)return {};
    const auto base64=encoded.toLatin1();auto decoded=QByteArray::fromBase64Encoding(base64,QByteArray::AbortOnBase64DecodingErrors);
    if(!decoded||!rawModule(decoded.decoded)||decoded.decoded.toBase64()!=base64)return {};
    auto module=std::move(decoded.decoded);const auto publicKey=QByteArray::fromHex(key.toLatin1()),sig=QByteArray::fromHex(signature.toLatin1());
    QByteArray data("KWING-EXTENSION-V1",18);data.append('\0');
    for(const auto &part:{id,name,release,abi,capability}){data.append(part.toUtf8());data.append('\0');}
    data.append(publicKey);data.append(QCryptographicHash::hash(module,QCryptographicHash::Sha256));
    auto *pkey=EVP_PKEY_new_raw_public_key(EVP_PKEY_ED25519,nullptr,reinterpret_cast<const unsigned char*>(publicKey.constData()),size_t(publicKey.size()));
    auto *ctx=EVP_MD_CTX_new();
    const bool ok=pkey&&ctx&&EVP_DigestVerifyInit(ctx,nullptr,nullptr,nullptr,pkey)==1&&
        EVP_DigestVerify(ctx,reinterpret_cast<const unsigned char*>(sig.constData()),size_t(sig.size()),
            reinterpret_cast<const unsigned char*>(data.constData()),size_t(data.size()))==1;
    EVP_MD_CTX_free(ctx);EVP_PKEY_free(pkey);
    if(!ok)return {};
    return {std::move(module),QString::fromLatin1(QCryptographicHash::hash(publicKey,QCryptographicHash::Sha256).toHex()),
        name+QStringLiteral(" (")+id+QStringLiteral(" · ")+release+QLatin1Char(')'),id,capability==QLatin1String("explicit-context-actions-v2")};
#else
    Q_UNUSED(bytes);return {};
#endif
}
struct InstalledPackage {QByteArray bytes;SignedPackage package;QString revision;};
InstalledPackage readInstalled(const QString &path,const QString &id){
    const QFileInfo info(path);
    QFile file(path);
    if(path.isEmpty()||!info.isFile()||info.isSymLink()||info.size()>MaxRecord||!file.open(QIODevice::ReadOnly))return {};
    QJsonParseError error;const auto doc=QJsonDocument::fromJson(file.read(MaxRecord+1),&error);
    if(error.error!=QJsonParseError::NoError||!doc.isObject())return {};
    const auto object=doc.object();
    if(object.size()!=4||object.value(QStringLiteral("version")).toInt()!=1)return {};
    const auto encoded=object.value(QStringLiteral("package")).toString().toLatin1();
    if(encoded.size()>((MaxPackage+2)/3)*4)return {};
    auto decoded=QByteArray::fromBase64Encoding(encoded,QByteArray::AbortOnBase64DecodingErrors);
    if(!decoded||decoded.decoded.toBase64()!=encoded)return {};
    auto bytes=std::move(decoded.decoded);
    auto package=verifiedPackage(bytes);const auto revision=digest(bytes);
    if(package.module.isEmpty()||package.id!=id||package.fingerprint!=object.value(QStringLiteral("publisher")).toString()
        ||revision!=object.value(QStringLiteral("revision")).toString())return {};
    return {std::move(bytes),std::move(package),revision};
}
QString runtime(){return QStandardPaths::findExecutable(QStringLiteral("wasmtime"));}
}
SandboxExtension::SandboxExtension(QObject *parent):QObject(parent)
{
    m_timeout.setSingleShot(true);
    m_process.setStandardErrorFile(QProcess::nullDevice());
    connect(&m_timeout,&QTimer::timeout,this,[this]{m_failed=true;m_process.kill();});
    connect(&m_process,&QProcess::readyReadStandardOutput,this,[this]{
        m_output+=m_process.readAllStandardOutput();
        if(m_output.size()>MaxOutput){m_failed=true;m_process.kill();}
    });
    connect(&m_process,&QProcess::finished,this,[this](int code,QProcess::ExitStatus status){
        finish(!m_failed&&code==0&&status==QProcess::NormalExit);
    });
    connect(&m_process,&QProcess::errorOccurred,this,[this](QProcess::ProcessError e){
        if(e==QProcess::FailedToStart)finish(false);
    });
}
SandboxExtension::~SandboxExtension(){clear();}
bool SandboxExtension::available() const{return !runtime().isEmpty();}
bool SandboxExtension::review(const QUrl &url)
{
    if(busy())return false;
    clear();
    QFile file(url.toLocalFile());const QFileInfo info(file);
    if(!url.isLocalFile()||!url.host().isEmpty()||!info.isFile()||info.isSymLink()||!file.open(QIODevice::ReadOnly))return false;
    const auto bytes=file.read(MaxPackage+1);
    const bool package=info.suffix().compare(QStringLiteral("kwiext"),Qt::CaseInsensitive)==0;
    if(package){
        if(!reviewPackage(bytes)){Q_EMIT changed();return false;}
    }else if(rawModule(bytes)){
        m_module=bytes;m_revision=QString::fromLatin1(QCryptographicHash::hash(m_module,QCryptographicHash::Sha256).toHex());
        m_message=i18n("Unsigned module reviewed: %1 bytes. Only explicitly entered context is supplied.",m_module.size());
    }else{
        m_message=i18n("Choose a raw WebAssembly v1 module no larger than 2 MiB or a signed .kwiext package.");Q_EMIT changed();return false;
    }
    Q_EMIT changed();return true;
}
bool SandboxExtension::reviewPackage(const QByteArray &bytes)
{
    auto verified=verifiedPackage(bytes);
    if(verified.module.isEmpty()){m_message=i18n("Signed extension package is invalid, unsupported, or its signature does not match.");return false;}
    m_module=std::move(verified.module);m_fingerprint=std::move(verified.fingerprint);m_packageTitle=std::move(verified.title);
    m_packageId=std::move(verified.id);m_actionProtocol=verified.actions;m_packageBytes=bytes;m_revision=digest(bytes);
    m_message=i18n("Package signature is valid. Verify its publisher fingerprint through a separate trusted source before running.");
    return true;
}
QStringList SandboxExtension::installedPackages() const
{
    const auto root=registryPath();
    if(root.isEmpty())return {};
    QStringList ids;
    for(const auto &file:QDir(root).entryInfoList({QStringLiteral("*.installed")},QDir::Files|QDir::NoSymLinks,QDir::Name)){
        const auto id=file.completeBaseName();
        if(validId(id))ids.append(id);
        if(ids.size()>=MaxInstalled)break;
    }
    return ids;
}
bool SandboxExtension::installed() const
{
    // Only an exact reviewed digest counts as installed. Loading itself
    // always revalidates signature and pinned metadata.
    if(m_packageId.isEmpty())return false;
    return readInstalled(installedPath(registryPath(),m_packageId),m_packageId).revision==m_revision&&!m_revision.isEmpty();
}
bool SandboxExtension::installReviewed(const QString &revision,bool confirmed)
{
    if(!confirmed||busy()||!signedPackage()||!publisherVerified()||revision!=m_revision||m_packageBytes.isEmpty())return false;
    const auto root=registryPath(true),path=installedPath(root,m_packageId);
    if(path.isEmpty()||QFileInfo(path).isSymLink())return false;
    QLockFile lock(QDir(root).filePath(QStringLiteral(".registry.lock")));
    if(!lock.tryLock(0)){m_message=i18n("Another window is changing installed extensions.");Q_EMIT changed();return false;}
    if(QFileInfo::exists(path)){
        const auto old=readInstalled(path,m_packageId);
        if(old.bytes.isEmpty()||old.package.fingerprint!=m_fingerprint){
            m_message=i18n("Installed package is damaged or uses another publisher. Remove the old package explicitly before replacing it.");Q_EMIT changed();return false;
        }
    }else if(installedPackages().size()>=MaxInstalled){
        m_message=i18n("Installed extension limit reached. Remove an unused extension.");Q_EMIT changed();return false;
    }
    const auto record=QJsonDocument(QJsonObject{{QStringLiteral("version"),1},{QStringLiteral("publisher"),m_fingerprint},
        {QStringLiteral("revision"),m_revision},{QStringLiteral("package"),QString::fromLatin1(m_packageBytes.toBase64())}}).toJson(QJsonDocument::Compact);
    QSaveFile file(path);file.setDirectWriteFallback(false);
    if(!file.open(QIODevice::WriteOnly)||!file.setPermissions(QFileDevice::ReadOwner|QFileDevice::WriteOwner)
        ||file.write(record)!=record.size()||!file.commit()){
        m_message=i18n("Could not atomically install the reviewed signed package.");Q_EMIT changed();return false;
    }
    m_message=i18n("Signed package installed with its exact publisher and revision. It will never run automatically.");Q_EMIT changed();return true;
}
bool SandboxExtension::loadInstalled(const QString &id)
{
    if(busy()||!validId(id))return false;
    clear();
    const auto record=readInstalled(installedPath(registryPath(),id),id);
    if(record.bytes.isEmpty()||!reviewPackage(record.bytes)){
        m_message=i18n("Installed package is missing, damaged, or no longer verifies.");Q_EMIT changed();return false;
    }
    m_publisherVerified=true;
    m_message=i18n("Installed package signature and exact pinned revision verified. Each run and host action still requires review.");Q_EMIT changed();return true;
}
bool SandboxExtension::removeInstalled(const QString &revision,bool confirmed)
{
    if(!confirmed||busy()||m_packageId.isEmpty()||revision!=m_revision)return false;
    const auto root=registryPath(),path=installedPath(root,m_packageId);
    if(path.isEmpty())return false;
    QLockFile lock(QDir(root).filePath(QStringLiteral(".registry.lock")));
    if(!lock.tryLock(0))return false;
    const auto old=readInstalled(path,m_packageId);
    if(old.revision!=revision||!QFile::remove(path)){
        m_message=i18n("Installed package changed or could not be removed. Reload it before retrying.");Q_EMIT changed();return false;
    }
    clear();m_message=i18n("Installed package and its revision approval removed.");Q_EMIT changed();return true;
}
bool SandboxExtension::removeDamagedInstalled(const QString &id,bool confirmed)
{
    if(!confirmed||busy()||!validId(id))return false;
    const auto root=registryPath(),path=installedPath(root,id);
    if(path.isEmpty())return false;
    QLockFile lock(QDir(root).filePath(QStringLiteral(".registry.lock")));
    if(!lock.tryLock(0))return false;
    const QFileInfo info(path);
    if(!info.isFile()||info.isSymLink()||!readInstalled(path,id).bytes.isEmpty()||!QFile::remove(path))return false;
    clear();m_message=i18n("Damaged installed package entry removed.");Q_EMIT changed();return true;
}
bool SandboxExtension::verifyPublisher(const QString &fingerprint,bool confirmed){
    if(busy()||!signedPackage())return false;
    m_publisherVerified=confirmed&&matches(fingerprint.trimmed().toLower(),QStringLiteral("^[0-9a-f]{64}$"))
        &&fingerprint.trimmed().compare(m_fingerprint,Qt::CaseInsensitive)==0;
    m_message=m_publisherVerified?i18n("Publisher fingerprint matched the reviewed package. Explicit run authorization is still required.")
        :i18n("Publisher fingerprint did not match. The package will not run.");
    Q_EMIT changed();return m_publisherVerified;
}
QVariantMap SandboxExtension::parseResult(const QByteArray &bytes,bool actionProtocol)
{
    if(bytes.isEmpty()||bytes.size()>MaxOutput)return {};
    QStringDecoder decoder(QStringDecoder::Utf8);
    const QString decoded=decoder(bytes);if(decoded.isEmpty()||decoder.hasError())return {};
    QJsonParseError error;const auto doc=QJsonDocument::fromJson(bytes,&error);
    if(error.error!=QJsonParseError::NoError||!doc.isObject())return {};
    const auto object=doc.object();
    if(actionProtocol){
        if(object.value(QStringLiteral("version")).toInt()!=2)return {};
        for(const auto &key:object.keys())
            if(!QStringList{QStringLiteral("version"),QStringLiteral("message"),QStringLiteral("facts"),QStringLiteral("actions")}.contains(key))return {};
        if(object.contains(QStringLiteral("message"))&&!object.value(QStringLiteral("message")).isString())return {};
        const auto message=object.value(QStringLiteral("message")).toString();
        if(message.size()>8192||!WorkflowStore::validText(message))return {};
        QVariantList facts,actions;
        if(object.contains(QStringLiteral("facts"))&&!object.value(QStringLiteral("facts")).isArray())return {};
        const auto factArray=object.value(QStringLiteral("facts")).toArray();
        if(factArray.size()>24)return {};
        for(const auto &item:factArray){
            const auto row=item.toObject();
            if(row.size()!=2||!row.value(QStringLiteral("label")).isString()||!row.value(QStringLiteral("value")).isString())return {};
            const auto label=row.value(QStringLiteral("label")).toString(),value=row.value(QStringLiteral("value")).toString();
            if(!safeLine(label,100)||value.size()>2048||!WorkflowStore::validText(value))return {};
            facts.append(QVariantMap{{QStringLiteral("label"),label},{QStringLiteral("value"),value}});
        }
        if(object.contains(QStringLiteral("actions"))&&!object.value(QStringLiteral("actions")).isArray())return {};
        const auto actionArray=object.value(QStringLiteral("actions")).toArray();
        if(actionArray.size()>8)return {};
        QSet<QString> identities;
        for(const auto &item:actionArray){
            const auto row=item.toObject();
            if(row.size()!=4)return {};
            for(const auto &key:{QStringLiteral("id"),QStringLiteral("kind"),QStringLiteral("label"),QStringLiteral("value")})
                if(!row.value(key).isString())return {};
            const auto id=row.value(QStringLiteral("id")).toString(),kind=row.value(QStringLiteral("kind")).toString(),
                label=row.value(QStringLiteral("label")).toString(),value=row.value(QStringLiteral("value")).toString();
            if(!validId(id)||identities.contains(id)||!safeLine(label,100)||value.isEmpty()||value.size()>8192||!WorkflowStore::validText(value))return {};
            if(kind==QLatin1String("paste-draft")&&!safeLine(value,4096))return {};
            if(kind==QLatin1String("open-https")&&!trustedHttps(value))return {};
            if(kind==QLatin1String("open-folder")&&(!safeLine(value,4096)||!QDir::isAbsolutePath(value)))return {};
            if(kind!=QLatin1String("copy-text")&&kind!=QLatin1String("paste-draft")&&kind!=QLatin1String("open-https")&&kind!=QLatin1String("open-folder"))return {};
            identities.insert(id);actions.append(QVariantMap{{QStringLiteral("id"),id},{QStringLiteral("kind"),kind},
                {QStringLiteral("label"),label},{QStringLiteral("value"),value}});
        }
        if(message.isEmpty()&&facts.isEmpty()&&actions.isEmpty())return {};
        return {{QStringLiteral("message"),message},{QStringLiteral("facts"),facts},{QStringLiteral("actions"),actions}};
    }
    if(object.value(QStringLiteral("version")).toInt()!=1)return {};
    for(const auto &key:object.keys())
        if(!QStringList{QStringLiteral("version"),QStringLiteral("message"),QStringLiteral("draft")}.contains(key))return {};
    if((object.contains(QStringLiteral("message"))&&!object.value(QStringLiteral("message")).isString())
        ||(object.contains(QStringLiteral("draft"))&&!object.value(QStringLiteral("draft")).isString()))return {};
    const auto message=object.value(QStringLiteral("message")).toString();
    const auto draft=object.value(QStringLiteral("draft")).toString();
    if((!message.isEmpty()&&!WorkflowStore::validText(message))||message.size()>8192||(!draft.isEmpty()&&!WorkflowStore::validText(draft))||draft.size()>4096
        ||draft.contains(QLatin1Char('\n'))||draft.contains(QLatin1Char('\t'))||draft.contains(QLatin1Char('\r')))return {};
    if(message.isEmpty()&&draft.isEmpty())return {};
    return {{QStringLiteral("message"),message},{QStringLiteral("draft"),draft}};
}
bool SandboxExtension::run(const QString &revision,const QString &context,bool confirmed)
{
    const auto binary=runtime();
    if(!confirmed||busy()||binary.isEmpty()||m_module.isEmpty()||revision!=m_revision
       ||!publisherVerified()||context.size()>8192||(!context.isEmpty()&&!WorkflowStore::validText(context)))return false;
    m_dir=std::make_unique<QTemporaryDir>();
    if(!m_dir->isValid()){m_dir.reset();return false;}
    const auto path=m_dir->filePath(QStringLiteral("extension.wasm"));
    QFile module(path);
    if(!module.open(QIODevice::WriteOnly|QIODevice::NewOnly)||module.write(m_module)!=m_module.size()){m_dir.reset();return false;}
    module.setPermissions(QFileDevice::ReadOwner|QFileDevice::WriteOwner);module.close();
    QProcessEnvironment env;
#ifdef Q_OS_WIN
    // The runtime loader may require SystemRoot; the guest does not inherit it.
    env.insert(QStringLiteral("SystemRoot"),qEnvironmentVariable("SystemRoot"));
#endif
    env.insert(QStringLiteral("HOME"),m_dir->path());env.insert(QStringLiteral("XDG_CACHE_HOME"),m_dir->path());
    m_process.setProcessEnvironment(env);m_process.setWorkingDirectory(m_dir->path());
    m_output.clear();resetResult();m_pending=true;m_failed=false;
    m_message=i18n("Running a capability-limited WebAssembly action…");
    // No host directory, environment, socket, terminal or shell capabilities.
    m_process.start(binary,{QStringLiteral("run"),QStringLiteral("-C"),QStringLiteral("cache=n"),
        QStringLiteral("-W"),QStringLiteral("fuel=20000000"),QStringLiteral("-W"),QStringLiteral("max-memory-size=33554432"),
        QStringLiteral("-W"),QStringLiteral("max-instances=1"),QStringLiteral("-W"),QStringLiteral("max-memories=1"),
        QStringLiteral("-W"),QStringLiteral("max-tables=2"),QStringLiteral("-W"),QStringLiteral("max-table-elements=4096"),
        QStringLiteral("-S"),QStringLiteral("inherit-network=n"),QStringLiteral("-S"),QStringLiteral("inherit-env=n"),path});
    const auto payload=QJsonDocument(QJsonObject{{QStringLiteral("version"),m_actionProtocol?2:1},{QStringLiteral("context"),context}}).toJson(QJsonDocument::Compact);
    m_process.write(payload);m_process.closeWriteChannel();m_timeout.start(5000);
    Q_EMIT changed();return true;
}
void SandboxExtension::finish(bool success)
{
    if(!m_pending)return;
    m_timeout.stop();m_output+=m_process.readAllStandardOutput();
    const auto result=success?parseResult(m_output,m_actionProtocol):QVariantMap{};
    m_message=result.isEmpty()?(m_actionProtocol?i18n("Extension stopped, exceeded its limits, or returned an invalid v2 result."):i18n("Extension stopped, exceeded its limits, or returned an invalid v1 result.")):result.value(QStringLiteral("message")).toString();
    m_draft=result.value(QStringLiteral("draft")).toString();
    if(m_actionProtocol&&!result.isEmpty()){
        m_proposals=result.value(QStringLiteral("actions")).toList();m_facts=result.value(QStringLiteral("facts")).toList();
        m_resultRevision=QUuid::createUuid().toString(QUuid::WithoutBraces);
    }
    m_pending=false;m_output.clear();m_dir.reset();Q_EMIT changed();
}
void SandboxExtension::resetResult()
{
    m_draft.clear();m_resultRevision.clear();m_proposals.clear();m_facts.clear();
}
QString SandboxExtension::previewPaneContext(TabModel *model,const QString &pane,bool confirmed)
{
    if(!confirmed||busy()||!model||pane.isEmpty()||pane!=model->currentPaneId())return {};
    auto *session=model->currentSession();
    if(!session||session->privatePane()||session->alternateScreen())return {};
    bool complete=false;
    const auto sample=session->recentHistorySample(complete);
    if(!complete)return {};
    QString text=sample.right(8192);
    if(!text.isEmpty()&&text.at(0).isLowSurrogate())text.remove(0,1);
    return WorkflowStore::validText(text)?text:QString{};
}
bool SandboxExtension::applyProposal(TabModel *model,const QString &id,const QString &resultRevision,const QString &pane,bool confirmed)
{
    if(!confirmed||busy()||!m_actionProtocol||resultRevision.isEmpty()||resultRevision!=m_resultRevision||!model)return false;
    for(qsizetype index=0;index<m_proposals.size();++index){
        const auto proposal=m_proposals.at(index).toMap();
        if(proposal.value(QStringLiteral("id")).toString()!=id)continue;
        const auto kind=proposal.value(QStringLiteral("kind")).toString(),value=proposal.value(QStringLiteral("value")).toString();
        bool accepted=false;
        if(kind==QLatin1String("copy-text"))accepted=model->copyDraft(value);
        else if(kind==QLatin1String("paste-draft")){
            auto *session=model->currentSession();
            accepted=session&&!session->privatePane()&&pane==model->currentPaneId()&&safeLine(value,4096)&&model->pasteDraft(pane,value);
        }else if(kind==QLatin1String("open-https")){
            accepted=trustedHttps(value)&&QDesktopServices::openUrl(QUrl(value,QUrl::StrictMode));
        }else if(kind==QLatin1String("open-folder")){
            const QFileInfo path(value);const auto canonical=path.canonicalFilePath();
            accepted=path.isAbsolute()&&path.isDir()&&path.isReadable()&&!path.isSymLink()&&!canonical.isEmpty()
                &&QDir::cleanPath(value)==canonical&&QDesktopServices::openUrl(QUrl::fromLocalFile(canonical));
        }
        if(accepted){m_proposals.removeAt(index);m_message=i18n("Reviewed action applied. Other proposals remain independent.");}
        else m_message=i18n("Action was refused: the target changed, is private, or the requested resource is unavailable.");
        Q_EMIT changed();return accepted;
    }
    return false;
}
void SandboxExtension::clear()
{
    m_timeout.stop();m_pending=false;
    if(m_process.state()!=QProcess::NotRunning){m_process.kill();m_process.waitForFinished(1000);}
    m_module.clear();m_output.clear();m_packageBytes.clear();m_fingerprint.clear();m_packageTitle.clear();m_packageId.clear();m_publisherVerified=false;m_actionProtocol=false;m_revision.clear();resetResult();m_message.clear();m_dir.reset();Q_EMIT changed();
}
}
