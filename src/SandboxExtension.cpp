// SPDX-License-Identifier: GPL-3.0-only
#include "SandboxExtension.h"
#include "WorkflowStore.h"
#include "TabModel.h"
#include "TerminalSession.h"
#include <KLocalizedString>
#include <QCryptographicHash>
#include <QByteArrayView>
#include <QDir>
#include <QDirIterator>
#include <QtConcurrentRun>
#include <algorithm>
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
#include <utility>
#include <QVariantMap>
#ifdef KWI_HAVE_ENVELOPE
#include <openssl/evp.h>
#endif
namespace Kwi {
namespace {
constexpr qsizetype MaxModule=2*1024*1024,MaxOutput=32*1024,MaxPackage=3*1024*1024,MaxRecord=9*1024*1024;
constexpr int MaxInstalled=16;
bool rawModule(const QByteArray &bytes){
    return bytes.size()>=8&&bytes.size()<=MaxModule&&bytes.startsWith(QByteArray("\0asm\1\0\0\0",8));
}
bool matches(const QString &text,const QString &pattern){const auto match=QRegularExpression(pattern).match(text);return match.hasMatch()&&match.capturedLength()==text.size();}
struct SignedPackage { QByteArray module;QString fingerprint,title,id;int protocol{1}; };
QString digest(const QByteArray &bytes){return QString::fromLatin1(QCryptographicHash::hash(bytes,QCryptographicHash::Sha256).toHex());}
bool validId(const QString &id){return matches(id,QStringLiteral("^[a-z0-9][a-z0-9.-]{0,63}$"));}
bool safeLine(const QString &value,qsizetype max){return !value.isEmpty()&&value.size()<=max&&WorkflowStore::validText(value)
    &&!value.contains(QLatin1Char('\n'))&&!value.contains(QLatin1Char('\t'));}
bool trustedHttps(const QString &value){
    const QUrl url(value,QUrl::StrictMode);
    return safeLine(value,2048)&&url.isValid()&&url.scheme()==QLatin1String("https")&&!url.host().isEmpty()&&url.userInfo().isEmpty();
}
// Qt's JSON object parser retains only one value for duplicate names.
// Signature review and protocol validation must not disagree with the SDK's
// strict wire format. Scan only after Qt has validated JSON grammar, decoding
// object keys (including escapes) without copying large base64 string values.
class UniqueJsonKeys {
public:
    explicit UniqueJsonKeys(QByteArrayView input):m_input(input){}
    bool check(){space();return value(0)&&(space(),m_pos==m_input.size());}
private:
    char peek() const{return m_pos<m_input.size()?m_input[m_pos]:'\0';}
    void space(){while(peek()==' '||peek()=='\t'||peek()=='\r'||peek()=='\n')++m_pos;}
    bool take(char c){space();if(peek()!=c)return false;++m_pos;return true;}
    bool string(QString *key=nullptr){
        if(!take('"'))return false;
        const auto start=m_pos-1;
        while(m_pos<m_input.size()){
            const auto c=m_input[m_pos++];
            if(c=='\\'){if(m_pos==m_input.size())return false;++m_pos;}
            else if(c=='"'){
                if(key){
                    if(m_pos-start>1024||++m_keys>4096)return false;
                    QByteArray wrapped="[";
                    wrapped.append(m_input.data()+start,m_pos-start);wrapped+=']';
                    const auto doc=QJsonDocument::fromJson(wrapped);
                    if(!doc.isArray()||doc.array().size()!=1||!doc.array().first().isString())return false;
                    *key=doc.array().first().toString();
                }
                return true;
            }
        }
        return false;
    }
    bool value(int depth){
        if(depth>32)return false;
        space();
        if(peek()=='{'){
            ++m_pos;QSet<QString> keys;
            if(take('}'))return true;
            do{
                QString key;
                if(!string(&key)||keys.contains(key)||!take(':'))return false;
                keys.insert(key);
                if(!value(depth+1))return false;
            }while(take(','));
            return take('}');
        }
        if(peek()=='['){
            ++m_pos;if(take(']'))return true;
            do{if(!value(depth+1))return false;}while(take(','));
            return take(']');
        }
        if(peek()=='"')return string();
        const auto start=m_pos;
        // The native parser has already validated literal and number syntax.
        while(m_pos<m_input.size()&&peek()!=','&&peek()!=']'&&peek()!='}'
              &&peek()!=' '&&peek()!='\t'&&peek()!='\r'&&peek()!='\n')++m_pos;
        return m_pos!=start;
    }
    QByteArrayView m_input;
    qsizetype m_pos{};
    int m_keys{};
};
QJsonObject strictObject(const QByteArray &bytes){
    QJsonParseError error;const auto doc=QJsonDocument::fromJson(bytes,&error);
    if(error.error!=QJsonParseError::NoError||!doc.isObject()||!UniqueJsonKeys(QByteArrayView(bytes)).check())return {};
    return doc.object();
}
QString registryPath(bool create=false){
    const auto root=QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation);
    if(root.isEmpty())return {};
    const auto path=QDir(root).filePath(QStringLiteral("signed-extensions"));
    if(QFileInfo(path).isSymLink())return {};
    if(!QFileInfo::exists(path)){
        if(!create)return path;
        if(!QDir().mkpath(path)||!QFile::setPermissions(path,QFileDevice::ReadOwner|QFileDevice::WriteOwner|QFileDevice::ExeOwner))return {};
    }
    return QFileInfo(path).isDir()?path:QString{};
}
QString installedPath(const QString &root,const QString &id){return validId(id)&&!root.isEmpty()?QDir(root).filePath(id+QStringLiteral(".installed")):QString{};}

SignedPackage verifiedPackage(const QByteArray &bytes){
#ifdef KWI_HAVE_ENVELOPE
    if(bytes.size()>MaxPackage)return {};
    const auto obj=strictObject(bytes);
    if(obj.size()!=9||obj.value(QStringLiteral("version")).toInt()!=1)return {};
    for(const auto &key:{QStringLiteral("id"),QStringLiteral("name"),QStringLiteral("release"),QStringLiteral("abi"),
        QStringLiteral("capability"),QStringLiteral("publisherKey"),QStringLiteral("module"),QStringLiteral("signature")})
        if(!obj.value(key).isString())return {};
    const auto id=obj.value(QStringLiteral("id")).toString(),name=obj.value(QStringLiteral("name")).toString(),
        release=obj.value(QStringLiteral("release")).toString(),abi=obj.value(QStringLiteral("abi")).toString(),
        capability=obj.value(QStringLiteral("capability")).toString(),key=obj.value(QStringLiteral("publisherKey")).toString(),
        signature=obj.value(QStringLiteral("signature")).toString(),encoded=obj.value(QStringLiteral("module")).toString();
    if(!matches(id,QStringLiteral("^[a-z0-9][a-z0-9.-]{0,63}$"))||!matches(name,QStringLiteral("^[A-Za-z0-9][A-Za-z0-9 ._()&+-]{0,79}$"))
        ||!matches(release,QStringLiteral("^[0-9][A-Za-z0-9.+-]{0,47}$"))||abi!=QLatin1String("wasi-preview1")||(capability!=QLatin1String("explicit-context-draft")&&capability!=QLatin1String("explicit-context-actions-v2")&&capability!=QLatin1String("explicit-context-actions-v3")&&capability!=QLatin1String("explicit-context-actions-v4")&&capability!=QLatin1String("explicit-context-actions-v5")&&capability!=QLatin1String("explicit-context-actions-v6"))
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
        name+QStringLiteral(" (")+id+QStringLiteral(" · ")+release+QLatin1Char(')'),id,capability==QLatin1String("explicit-context-actions-v6")?6:capability==QLatin1String("explicit-context-actions-v5")?5:capability==QLatin1String("explicit-context-actions-v4")?4:capability==QLatin1String("explicit-context-actions-v3")?3:capability==QLatin1String("explicit-context-actions-v2")?2:1};
#else
    Q_UNUSED(bytes);return {};
#endif
}
// Discovery is metadata-only. No guest is instantiated, no key is trusted,
// and a bounded scan cannot read every package in a huge directory.
QVariantMap readCatalog(const QString &directory)
{
    QVariantList rows;
    int inspected=0,invalid=0,walked=0;
    qsizetype remaining=24*1024*1024;
    bool truncated=false;
    QDirIterator files(directory,QDir::AllEntries|QDir::NoDotAndDotDot|QDir::Hidden|QDir::System);
    while(files.hasNext()){
        if(walked++>=512||inspected>=64||remaining<=0){truncated=true;break;}
        const auto path=files.next();
        const QFileInfo info(path);
        if(info.suffix().compare(QStringLiteral("kwiext"),Qt::CaseInsensitive)!=0)continue;
        ++inspected;
        if(!info.isFile()||info.isSymLink()||info.canonicalFilePath()!=path||info.size()>MaxPackage){++invalid;continue;}
        if(info.size()>remaining){truncated=true;break;}
        QFile file(path);
        if(!file.open(QIODevice::ReadOnly)){++invalid;continue;}
        const auto bytes=file.read(qMin(MaxPackage+1,remaining+1));
        remaining-=bytes.size();
        if(remaining<0){truncated=true;break;}
        const auto package=verifiedPackage(bytes);
        if(package.module.isEmpty()){++invalid;continue;}
        rows.append(QVariantMap{{QStringLiteral("path"),path},{QStringLiteral("filename"),info.fileName()},
            {QStringLiteral("title"),package.title},{QStringLiteral("id"),package.id},
            {QStringLiteral("fingerprint"),package.fingerprint},{QStringLiteral("revision"),digest(bytes)},
            {QStringLiteral("protocol"),package.protocol}});
    }
    std::sort(rows.begin(),rows.end(),[](const QVariant &a,const QVariant &b){
        const auto left=a.toMap(),right=b.toMap();
        const int compare=left.value(QStringLiteral("title")).toString().compare(right.value(QStringLiteral("title")).toString(),Qt::CaseInsensitive);
        return compare<0||(compare==0&&left.value(QStringLiteral("path")).toString()<right.value(QStringLiteral("path")).toString());
    });
    return {{QStringLiteral("rows"),rows},{QStringLiteral("invalid"),invalid},{QStringLiteral("truncated"),truncated}};
}
struct InstalledPackage {QByteArray bytes;SignedPackage package;QString revision;};
// Local, non-secret opaque UTF-8 state; the revision is independent of
// package authorization so concurrent replacements cannot silently overwrite.
bool validSavedState(const QString &value){
    return value.size()<=4096&&value.isValidUtf16()&&value.toUtf8().size()<=8192&&WorkflowStore::validText(value);
}
bool validStorageKey(const QString &key){return matches(key,QStringLiteral("^[a-z0-9][a-z0-9._-]{0,63}$"));}
bool validStorageValue(const QString &value){
    return value.size()<=2048&&value.isValidUtf16()&&value.toUtf8().size()<=4096&&WorkflowStore::validText(value);
}
bool validSavedStorage(const QJsonObject &storage){
    if(storage.size()>16)return false;
    qsizetype total=0;
    for(auto it=storage.begin();it!=storage.end();++it){
        if(!validStorageKey(it.key())||!it.value().isString())return false;
        const auto value=it.value().toString();
        if(value.isEmpty()||!validStorageValue(value))return false;
        total+=it.key().toUtf8().size()+value.toUtf8().size();
        if(total>16384)return false;
    }
    return true;
}
struct RegistryEntry {InstalledPackage current,previous;QString generation;bool enabled{true};QString state,stateRevision;QJsonObject storage;};
QString initialStateRevision(const QString &generation){return digest(QByteArray("state:")+generation.toUtf8());}
InstalledPackage decodeInstalled(const QJsonObject &object,const QString &id){
    if(object.size()!=3||!object.value(QStringLiteral("package")).isString()||
        !object.value(QStringLiteral("publisher")).isString()||!object.value(QStringLiteral("revision")).isString())return {};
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
RegistryEntry readRegistry(const QString &path,const QString &id){
    const QFileInfo info(path);
    QFile file(path);
    if(path.isEmpty()||!info.isFile()||info.isSymLink()||info.size()>MaxRecord||!file.open(QIODevice::ReadOnly))return {};
    const auto bytes=file.read(MaxRecord+1);
    if(bytes.size()>MaxRecord||file.error()!=QFileDevice::NoError)return {};
    auto object=strictObject(bytes);
    if(object.isEmpty())return {};
    const auto version=object.value(QStringLiteral("version")).toInt();
    if(version==1&&object.size()==4){
        object.remove(QStringLiteral("version"));
        auto current=decodeInstalled(object,id);
        if(current.bytes.isEmpty())return {};
        const auto generation=digest(bytes);
        return {std::move(current),{},generation,true,{},initialStateRevision(generation),{}};
    }
    if(!((version==2&&object.size()==5)||(version==3&&object.size()==7)||(version==4&&object.size()==8))||!object.value(QStringLiteral("enabled")).isBool()||
        !object.value(QStringLiteral("current")).isObject()||!object.value(QStringLiteral("generation")).isString())return {};
    const auto generation=object.value(QStringLiteral("generation")).toString();
    if(QUuid(generation).isNull()||QUuid(generation).toString(QUuid::WithoutBraces)!=generation)return {};
    auto current=decodeInstalled(object.value(QStringLiteral("current")).toObject(),id);
    if(current.bytes.isEmpty())return {};
    InstalledPackage previous;
    const auto prior=object.value(QStringLiteral("previous"));
    if(!prior.isNull()){
        if(!prior.isObject())return {};
        previous=decodeInstalled(prior.toObject(),id);
        if(previous.bytes.isEmpty()||previous.revision==current.revision||previous.package.fingerprint!=current.package.fingerprint)return {};
    }
    QString state,stateRevision=initialStateRevision(generation);
    if(version>=3){
        if(!object.value(QStringLiteral("state")).isString()||!object.value(QStringLiteral("stateRevision")).isString())return {};
        state=object.value(QStringLiteral("state")).toString();
        stateRevision=object.value(QStringLiteral("stateRevision")).toString();
        if(!validSavedState(state)||!matches(stateRevision,QStringLiteral("^[0-9a-f]{64}$")))return {};
    }
    QJsonObject storage;
    if(version==4){
        if(!object.value(QStringLiteral("storage")).isObject())return {};
        storage=object.value(QStringLiteral("storage")).toObject();
        if(!validSavedStorage(storage))return {};
    }
    return {std::move(current),std::move(previous),generation,object.value(QStringLiteral("enabled")).toBool(),state,stateRevision,storage};
}
QJsonObject encodeInstalled(const InstalledPackage &entry){
    return {{QStringLiteral("publisher"),entry.package.fingerprint},{QStringLiteral("revision"),entry.revision},
        {QStringLiteral("package"),QString::fromLatin1(entry.bytes.toBase64())}};
}
bool writeRegistry(const QString &path,const RegistryEntry &entry){
    const auto record=QJsonDocument(QJsonObject{{QStringLiteral("version"),4},{QStringLiteral("generation"),entry.generation},
        {QStringLiteral("state"),entry.state},{QStringLiteral("stateRevision"),entry.stateRevision.isEmpty()?initialStateRevision(entry.generation):entry.stateRevision},
        {QStringLiteral("storage"),entry.storage},
        {QStringLiteral("enabled"),entry.enabled},{QStringLiteral("current"),encodeInstalled(entry.current)},
        {QStringLiteral("previous"),entry.previous.bytes.isEmpty()?QJsonValue(QJsonValue::Null):QJsonValue(encodeInstalled(entry.previous))}}).toJson(QJsonDocument::Compact);
    QSaveFile file(path);file.setDirectWriteFallback(false);
    return record.size()<=MaxRecord&&file.open(QIODevice::WriteOnly)&&file.setPermissions(QFileDevice::ReadOwner|QFileDevice::WriteOwner)
        &&file.write(record)==record.size()&&file.commit();
}
QString newGeneration(){return QUuid::createUuid().toString(QUuid::WithoutBraces);}
QStringList proposalKinds(int protocol){
    QStringList kinds{QStringLiteral("copy-text"),QStringLiteral("paste-draft"),QStringLiteral("open-https"),QStringLiteral("open-folder")};
    if(protocol>=3)kinds.append(QStringList{QStringLiteral("save-snippet"),QStringLiteral("save-runbook"),QStringLiteral("save-watch")});
    if(protocol>=4)kinds.append(QStringList{QStringLiteral("save-host"),QStringLiteral("save-composed-watch"),
        QStringLiteral("save-serial-profile"),QStringLiteral("open-local-shell"),QStringLiteral("connect-ssh")});
    if(protocol>=5)kinds.append(QStringLiteral("save-state"));
    if(protocol>=6)kinds.append(QStringLiteral("save-storage"));
    return kinds;
}
bool paneProposal(const QString &kind){
    return kind==QLatin1String("paste-draft")||(kind.startsWith(QLatin1String("save-"))
        &&kind!=QLatin1String("save-state")&&kind!=QLatin1String("save-storage"))
        ||kind==QLatin1String("open-local-shell")||kind==QLatin1String("connect-ssh");
}
bool reviewedPane(TabModel *model,const QString &pane){
    return model&&!pane.isEmpty()&&model->currentPaneId()==pane&&model->currentSession()&&!model->currentSession()->privatePane();
}
QString canonicalFolder(const QString &value){
    const QFileInfo path(value);const auto canonical=path.canonicalFilePath();
    return path.isAbsolute()&&path.isDir()&&path.isReadable()&&!path.isSymLink()&&!canonical.isEmpty()
        &&QDir::cleanPath(value)==canonical?canonical:QString{};
}
QVariantMap composedWatch(const QString &value){
    const auto row=strictObject(value.toUtf8());
    if(row.size()!=3||!row.value(QStringLiteral("terms")).isArray()||!row.value(QStringLiteral("mode")).isString()
        ||!row.value(QStringLiteral("repeat")).isBool())return {};
    QStringList terms;
    for(const auto &term:row.value(QStringLiteral("terms")).toArray()){
        if(!term.isString())return {};
        terms.append(term.toString());
    }
    const auto mode=row.value(QStringLiteral("mode")).toString();
    if(terms.size()<2||!WorkflowStore::validWatchConditions(terms,mode))return {};
    return {{QStringLiteral("terms"),terms},{QStringLiteral("mode"),mode},{QStringLiteral("repeat"),row.value(QStringLiteral("repeat")).toBool()}};
}
QJsonObject serialProfile(const QString &value){
    const auto row=strictObject(value.toUtf8());
    if(row.size()!=5||!row.value(QStringLiteral("parity")).isString()||!row.value(QStringLiteral("flow")).isString()
        ||!WorkflowStore::serialFramingValid(row.value(QStringLiteral("baud")).toInt(-1),row.value(QStringLiteral("dataBits")).toInt(-1),
            row.value(QStringLiteral("stopBits")).toInt(-1),row.value(QStringLiteral("parity")).toString(),row.value(QStringLiteral("flow")).toString()))return {};
    return row;
}
QString runtime(){return QStandardPaths::findExecutable(QStringLiteral("wasmtime"));}
}
SandboxExtension::SandboxExtension(QObject *parent):QObject(parent)
{
    connect(&m_catalogJob,&QFutureWatcher<QVariantMap>::finished,this,[this]{
        const auto result=m_catalogJob.future().takeResult();
        m_catalogPending=false;
        if(!m_catalogDiscard){
            m_catalog=result.value(QStringLiteral("rows")).toList();
            m_catalogStatus=i18n("Found %1 signed packages; %2 invalid or unsupported. Publisher identities are not trusted until separately verified.",
                m_catalog.size(),result.value(QStringLiteral("invalid")).toInt());
            if(result.value(QStringLiteral("truncated")).toBool())m_catalogStatus+=QStringLiteral(" ")+i18n("Scan limit reached; choose a smaller folder or review a specific file.");
        }
        Q_EMIT catalogChanged();
    });
    m_timeout.setSingleShot(true);
    m_process.setStandardErrorFile(QProcess::nullDevice());
    connect(&m_timeout,&QTimer::timeout,this,[this]{m_failed=true;m_process.kill();});
    connect(&m_process,&QProcess::readyReadStandardOutput,this,[this]{
        if(m_failed)return;
        m_output+=m_process.read(MaxOutput+1-m_output.size());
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
bool SandboxExtension::scanCatalog(const QUrl &url)
{
    if(busy()||m_catalogPending||!url.isLocalFile()||!url.host().isEmpty())return false;
    const QFileInfo folder(url.toLocalFile());
    const auto directory=folder.canonicalFilePath();
    if(!folder.isDir()||folder.isSymLink()||directory.isEmpty()||!folder.isReadable()){
        m_catalog.clear();m_catalogStatus=i18n("Choose an existing readable local folder.");Q_EMIT catalogChanged();return false;
    }
    m_catalog.clear();m_catalogStatus=i18n("Checking signed package metadata…");m_catalogDiscard=false;m_catalogPending=true;
    m_catalogJob.setFuture(QtConcurrent::run([directory]{return readCatalog(directory);}));
    Q_EMIT catalogChanged();return true;
}
void SandboxExtension::clearCatalog()
{
    m_catalogDiscard=true;m_catalog.clear();m_catalogStatus.clear();Q_EMIT catalogChanged();
}
bool SandboxExtension::reviewCatalogEntry(const QString &path,const QString &revision)
{
    if(busy()||m_catalogPending||revision.isEmpty())return false;
    const bool listed=std::any_of(m_catalog.cbegin(),m_catalog.cend(),[&](const QVariant &entry){
        const auto row=entry.toMap();return row.value(QStringLiteral("path")).toString()==path&&row.value(QStringLiteral("revision")).toString()==revision;
    });
    if(!listed)return false;
    clear(); // Never leave an unrelated reviewed module active after refusal.
    const QFileInfo info(path);QFile file(path);
    if(!info.isFile()||info.isSymLink()||info.canonicalFilePath()!=path||!file.open(QIODevice::ReadOnly)){
        m_message=i18n("Catalog file is no longer available. Scan the folder again.");Q_EMIT changed();return false;
    }
    const auto bytes=file.read(MaxPackage+1);
    if(bytes.size()>MaxPackage||digest(bytes)!=revision){
        m_message=i18n("Catalog file changed since discovery. Scan the folder again or review the exact new file.");Q_EMIT changed();return false;
    }
    if(!reviewPackage(bytes)){Q_EMIT changed();return false;}
    rememberRegistry(false);Q_EMIT changed();return true;
}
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
        rememberRegistry(false);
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
    m_packageId=std::move(verified.id);m_protocolVersion=verified.protocol;m_packageBytes=bytes;m_revision=digest(bytes);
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
    return !m_revision.isEmpty()&&m_registryInfo.value(QStringLiteral("currentRevision")).toString()==m_revision;
}
void SandboxExtension::rememberRegistry(bool bound)
{
    m_registryBound=bound;m_registryGeneration.clear();m_registryInfo.clear();
    if(!signedPackage())return;
    const auto root=registryPath(),path=installedPath(root,m_packageId);
    if(path.isEmpty()){m_registryInfo.insert(QStringLiteral("exists"),true);m_registryInfo.insert(QStringLiteral("valid"),false);return;}
    if(!QFileInfo::exists(path)&&!QFileInfo(path).isSymLink())return;
    const auto entry=readRegistry(path,m_packageId);
    m_registryInfo.insert(QStringLiteral("exists"),true);
    m_registryInfo.insert(QStringLiteral("valid"),!entry.generation.isEmpty());
    if(entry.generation.isEmpty())return;
    m_registryGeneration=entry.generation;
    m_registryInfo.insert(QStringLiteral("enabled"),entry.enabled);
    m_registryInfo.insert(QStringLiteral("hasSavedState"),!entry.state.isEmpty()||!entry.storage.isEmpty());
    m_registryInfo.insert(QStringLiteral("publisher"),entry.current.package.fingerprint);
    m_registryInfo.insert(QStringLiteral("currentRevision"),entry.current.revision);
    m_registryInfo.insert(QStringLiteral("currentTitle"),entry.current.package.title);
    m_registryInfo.insert(QStringLiteral("currentActions"),entry.current.package.protocol>=2);
    m_registryInfo.insert(QStringLiteral("currentProtocol"),entry.current.package.protocol);
    m_registryInfo.insert(QStringLiteral("previousRevision"),entry.previous.revision);
    m_registryInfo.insert(QStringLiteral("previousTitle"),entry.previous.package.title);
    m_registryInfo.insert(QStringLiteral("previousActions"),entry.previous.package.protocol>=2);
    m_registryInfo.insert(QStringLiteral("previousProtocol"),entry.previous.package.protocol);
}
bool SandboxExtension::reviewedEnabled() const
{
    if(!signedPackage())return true;
    if(!m_registryInfo.value(QStringLiteral("exists")).toBool())return !m_registryBound;
    return m_registryInfo.value(QStringLiteral("valid")).toBool()&&m_registryInfo.value(QStringLiteral("enabled")).toBool()&&
        m_registryInfo.value(QStringLiteral("publisher")).toString()==m_fingerprint&&(!m_registryBound||installed());
}
bool SandboxExtension::mayUseReviewedPackage() const
{
    if(!publisherVerified())return false;
    if(!signedPackage())return true;
    // Recheck the actual registry on every run/result/host-action boundary.
    // A different window can disable, update, roll back, or remove a package.
    const auto root=registryPath(),path=installedPath(root,m_packageId);
    if(path.isEmpty())return false;
    if(!QFileInfo::exists(path)&&!QFileInfo(path).isSymLink())
        return !m_registryBound&&m_registryGeneration.isEmpty()&&!m_registryInfo.value(QStringLiteral("exists")).toBool();
    const auto entry=readRegistry(path,m_packageId);
    return !entry.generation.isEmpty()&&entry.generation==m_registryGeneration&&entry.enabled&&
        entry.current.package.fingerprint==m_fingerprint&&(!m_registryBound||entry.current.revision==m_revision);
}
bool SandboxExtension::installReviewed(const QString &revision,bool confirmed)
{
    if(!confirmed||busy()||!signedPackage()||!publisherVerified()||revision!=m_revision||m_packageBytes.isEmpty())return false;
    const auto root=registryPath(true),path=installedPath(root,m_packageId);
    if(path.isEmpty()||QFileInfo(path).isSymLink())return false;
    QLockFile lock(QDir(root).filePath(QStringLiteral(".registry.lock")));
    if(!lock.tryLock(0)){m_message=i18n("Another window is changing installed extensions.");Q_EMIT changed();return false;}
    RegistryEntry next;
    if(QFileInfo::exists(path)){
        next=readRegistry(path,m_packageId);
        if(next.generation.isEmpty()||next.current.package.fingerprint!=m_fingerprint||next.generation!=m_registryGeneration){
            m_message=i18n("Installed package changed, is damaged, or uses another publisher. Review it again before replacing it.");Q_EMIT changed();return false;
        }
        if(next.current.revision==m_revision){rememberRegistry(true);resetResult();Q_EMIT changed();return true;}
        next.previous=std::move(next.current);
    }else if(!m_registryGeneration.isEmpty()||m_registryInfo.value(QStringLiteral("exists")).toBool()){
        m_message=i18n("Installed package was removed since review. Review the file again.");Q_EMIT changed();return false;
    }else if(installedPackages().size()>=MaxInstalled){
        m_message=i18n("Installed extension limit reached. Remove an unused extension.");Q_EMIT changed();return false;
    }
    next.current={m_packageBytes,verifiedPackage(m_packageBytes),m_revision};
    if(next.current.package.module.isEmpty())return false;
    next.generation=newGeneration();
    if(!writeRegistry(path,next)){
        m_message=i18n("Could not atomically install the reviewed signed package.");Q_EMIT changed();return false;
    }
    rememberRegistry(true);resetResult();
    m_message=next.enabled?i18n("Signed package installed with its exact publisher and revision. It will never run automatically.")
        :i18n("Signed update installed but remains disabled. Enable it explicitly before running.");
    Q_EMIT changed();return true;
}
bool SandboxExtension::loadInstalled(const QString &id)
{
    if(busy()||!validId(id))return false;
    clear();
    const auto entry=readRegistry(installedPath(registryPath(),id),id);
    if(entry.current.bytes.isEmpty()||!reviewPackage(entry.current.bytes)){
        m_message=i18n("Installed package is missing, damaged, or no longer verifies.");Q_EMIT changed();return false;
    }
    m_publisherVerified=true;rememberRegistry(true);
    m_message=entry.enabled?i18n("Installed package signature and exact pinned revision verified. Each run and host action still requires review.")
        :i18n("This installed extension is disabled. Review it and explicitly enable it to allow runs.");
    Q_EMIT changed();return true;
}
bool SandboxExtension::setInstalledEnabled(const QString &revision,bool enabled,bool confirmed)
{
    if(!confirmed||busy()||!signedPackage()||!publisherVerified()||revision!=m_revision)return false;
    const auto root=registryPath(),path=installedPath(root,m_packageId);
    if(path.isEmpty())return false;
    QLockFile lock(QDir(root).filePath(QStringLiteral(".registry.lock")));
    if(!lock.tryLock(0))return false;
    auto entry=readRegistry(path,m_packageId);
    if(entry.generation.isEmpty()||entry.generation!=m_registryGeneration||entry.current.revision!=revision||
        entry.current.package.fingerprint!=m_fingerprint){
        m_message=i18n("Installed revision changed. Reload it before changing authorization.");Q_EMIT changed();return false;
    }
    if(entry.enabled==enabled)return false;
    entry.enabled=enabled;entry.generation=newGeneration();
    if(!writeRegistry(path,entry))return false;
    resetResult();rememberRegistry(true);
    m_message=enabled?i18n("Extension enabled. Every run still requires review."):i18n("Extension disabled. Pending approvals and results in other windows can no longer be used.");
    Q_EMIT changed();return true;
}
bool SandboxExtension::rollbackInstalled(const QString &revision,const QString &previousRevision,bool confirmed)
{
    if(!confirmed||busy()||!signedPackage()||!publisherVerified()||revision!=m_revision||previousRevision.isEmpty())return false;
    const auto root=registryPath(),path=installedPath(root,m_packageId);
    if(path.isEmpty())return false;
    QLockFile lock(QDir(root).filePath(QStringLiteral(".registry.lock")));
    if(!lock.tryLock(0))return false;
    auto entry=readRegistry(path,m_packageId);
    if(entry.generation.isEmpty()||entry.generation!=m_registryGeneration||entry.current.revision!=revision||
        entry.current.package.fingerprint!=m_fingerprint||entry.previous.revision!=previousRevision||entry.previous.bytes.isEmpty()){
        m_message=i18n("Rollback target changed or no longer verifies. Review the installed revision again.");Q_EMIT changed();return false;
    }
    std::swap(entry.current,entry.previous);entry.generation=newGeneration();
    if(!writeRegistry(path,entry))return false;
    resetResult();if(!reviewPackage(entry.current.bytes)){clear();return false;}
    m_publisherVerified=true;rememberRegistry(true);
    m_message=i18n("Previous signed revision restored. Its enabled state was preserved; no extension was run.");
    Q_EMIT changed();return true;
}
bool SandboxExtension::removeInstalled(const QString &revision,bool confirmed)
{
    if(!confirmed||busy()||m_packageId.isEmpty()||revision!=m_revision)return false;
    const auto root=registryPath(),path=installedPath(root,m_packageId);
    if(path.isEmpty())return false;
    QLockFile lock(QDir(root).filePath(QStringLiteral(".registry.lock")));
    if(!lock.tryLock(0))return false;
    const auto old=readRegistry(path,m_packageId);
    if(old.generation.isEmpty()||old.generation!=m_registryGeneration||old.current.revision!=revision||!QFile::remove(path)){
        m_message=i18n("Installed package changed or could not be removed. Reload it before retrying.");Q_EMIT changed();return false;
    }
    clear();m_message=i18n("Installed package, rollback revision, saved state and its approval removed.");Q_EMIT changed();return true;
}
bool SandboxExtension::removeDamagedInstalled(const QString &id,bool confirmed)
{
    if(!confirmed||busy()||!validId(id))return false;
    const auto root=registryPath(),path=installedPath(root,id);
    if(path.isEmpty())return false;
    QLockFile lock(QDir(root).filePath(QStringLiteral(".registry.lock")));
    if(!lock.tryLock(0))return false;
    const QFileInfo info(path);
    if(!info.isFile()||info.isSymLink()||!readRegistry(path,id).current.bytes.isEmpty()||!QFile::remove(path))return false;
    clear();m_message=i18n("Damaged installed package entry removed.");Q_EMIT changed();return true;
}
bool SandboxExtension::verifyPublisher(const QString &fingerprint,bool confirmed){
    if(busy()||!signedPackage())return false;
    m_publisherVerified=confirmed&&matches(fingerprint.trimmed().toLower(),QStringLiteral("^[0-9a-f]{64}$"))
        &&fingerprint.trimmed().compare(m_fingerprint,Qt::CaseInsensitive)==0;
    if(!m_publisherVerified)resetResult();
    m_message=m_publisherVerified?i18n("Publisher fingerprint matched the reviewed package. Explicit run authorization is still required.")
        :i18n("Publisher fingerprint did not match. The package will not run.");
    Q_EMIT changed();return m_publisherVerified;
}
QVariantMap SandboxExtension::parseResult(const QByteArray &bytes,bool actionProtocol)
{
    return parseVersionedResult(bytes,actionProtocol?2:1);
}
QVariantMap SandboxExtension::parseVersionedResult(const QByteArray &bytes,int protocol)
{
    if(protocol<1||protocol>6||bytes.isEmpty()||bytes.size()>MaxOutput)return {};
    QStringDecoder decoder(QStringDecoder::Utf8);
    const QString decoded=decoder(bytes);if(decoded.isEmpty()||decoder.hasError())return {};
    const auto object=strictObject(bytes);
    if(object.isEmpty())return {};
    if(protocol>=2){
        if(object.value(QStringLiteral("version")).toInt()!=protocol)return {};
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
        QSet<QString> identities,storageKeys;bool stateProposal=false;
        for(const auto &item:actionArray){
            const auto row=item.toObject();
            if(row.size()!=4)return {};
            for(const auto &key:{QStringLiteral("id"),QStringLiteral("kind"),QStringLiteral("label"),QStringLiteral("value")})
                if(!row.value(key).isString())return {};
            const auto id=row.value(QStringLiteral("id")).toString(),kind=row.value(QStringLiteral("kind")).toString(),
                label=row.value(QStringLiteral("label")).toString(),value=row.value(QStringLiteral("value")).toString();
            const bool storageProposal=kind==QLatin1String("save-storage");
            if(!validId(id)||identities.contains(id)||!safeLine(label,100)||(!storageProposal&&value.isEmpty())
                ||value.size()>8192||!WorkflowStore::validText(value))return {};
            if(kind==QLatin1String("paste-draft")&&!safeLine(value,4096))return {};
            if(kind==QLatin1String("open-https")&&!trustedHttps(value))return {};
            if((kind==QLatin1String("open-folder")||kind==QLatin1String("open-local-shell"))&&(!safeLine(value,4096)||!QDir::isAbsolutePath(value)))return {};
            if(!proposalKinds(protocol).contains(kind))return {};
            if(kind.startsWith(QLatin1String("save-"))&&!storageProposal&&!WorkflowStore::validName(label))return {};
            if(kind==QLatin1String("save-state")){
                if(stateProposal||!validSavedState(value))return {};
                stateProposal=true;
            }
            if(storageProposal){
                if(!validStorageKey(label)||storageKeys.contains(label)||!validStorageValue(value))return {};
                storageKeys.insert(label);
            }
            if(kind==QLatin1String("save-snippet")&&value.trimmed().isEmpty())return {};
            if(kind==QLatin1String("save-runbook")&&(strictObject(value.toUtf8()).isEmpty()||!WorkflowStore::validMacroRecipe(value)))return {};
            if(kind==QLatin1String("save-watch")&&!WorkflowStore::validWatchPhrase(value))return {};
            if((kind==QLatin1String("save-host")||kind==QLatin1String("connect-ssh"))&&!WorkflowStore::validDestination(value))return {};
            if(kind==QLatin1String("save-composed-watch")&&composedWatch(value).isEmpty())return {};
            if(kind==QLatin1String("save-serial-profile")&&serialProfile(value).isEmpty())return {};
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
    return runWithGrants(revision,context,{},confirmed);
}
bool SandboxExtension::runWithGrants(const QString &revision,const QString &context,const QStringList &grants,bool confirmed)
{
    return runInternal(revision,context,grants,nullptr,{},{},confirmed);
}
QVariantMap SandboxExtension::previewPaneMetadata(TabModel *model,const QString &pane,bool confirmed) const
{
    if(!confirmed||busy()||!reviewedPane(model,pane))return {};
    const auto *session=model->currentSession();const auto grid=session->gridSize();
    return {{QStringLiteral("columns"),grid.width()},{QStringLiteral("rows"),grid.height()},
        {QStringLiteral("alternateScreen"),session->alternateScreen()},{QStringLiteral("sshMetadataAvailable"),session->hasSshInfo()}};
}
bool SandboxExtension::runForPane(TabModel *model,const QString &revision,const QString &context,const QStringList &grants,
                                  const QString &pane,const QVariantMap &reviewedMetadata,bool confirmed)
{
    return runInternal(revision,context,grants,model,pane,reviewedMetadata,confirmed);
}
QVariantMap SandboxExtension::previewSavedState(const QString &revision,bool confirmed) const
{
    if(!confirmed||busy()||!m_registryBound||!publisherVerified()||revision!=m_revision||!signedPackage())return {};
    const auto entry=readRegistry(installedPath(registryPath(),m_packageId),m_packageId);
    if(entry.generation.isEmpty()||entry.generation!=m_registryGeneration||entry.current.revision!=revision
       ||entry.current.package.fingerprint!=m_fingerprint)return {};
    return {{QStringLiteral("revision"),entry.stateRevision},{QStringLiteral("text"),entry.state},
        {QStringLiteral("values"),entry.storage.toVariantMap()}};
}
bool SandboxExtension::replaceSavedState(const QString &stateRevision,const QString &value,bool requireEnabled)
{
    if(!m_registryBound||!signedPackage()||!publisherVerified()||stateRevision.isEmpty()||!validSavedState(value))return false;
    const auto root=registryPath(),path=installedPath(root,m_packageId);
    if(path.isEmpty())return false;
    QLockFile lock(QDir(root).filePath(QStringLiteral(".registry.lock")));
    if(!lock.tryLock(0))return false;
    auto entry=readRegistry(path,m_packageId);
    if(entry.generation.isEmpty()||entry.generation!=m_registryGeneration||entry.current.revision!=m_revision
       ||entry.current.package.fingerprint!=m_fingerprint||entry.stateRevision!=stateRevision||(requireEnabled&&!entry.enabled))return false;
    entry.state=value;
    if(value.isEmpty())entry.storage={};
    entry.stateRevision=initialStateRevision(newGeneration());
    // A legacy v1 record used a digest rather than a UUID generation.
    if(QUuid(entry.generation).isNull())entry.generation=newGeneration();
    if(!writeRegistry(path,entry))return false;
    rememberRegistry(true);
    return true;
}
bool SandboxExtension::replaceSavedStorage(const QString &stateRevision,const QString &key,const QString &value,bool requireEnabled)
{
    if(m_protocolVersion<6||!m_registryBound||!signedPackage()||!publisherVerified()||stateRevision.isEmpty()
       ||!validStorageKey(key)||!validStorageValue(value))return false;
    const auto root=registryPath(),path=installedPath(root,m_packageId);
    if(path.isEmpty())return false;
    QLockFile lock(QDir(root).filePath(QStringLiteral(".registry.lock")));
    if(!lock.tryLock(0))return false;
    auto entry=readRegistry(path,m_packageId);
    if(entry.generation.isEmpty()||entry.generation!=m_registryGeneration||entry.current.revision!=m_revision
       ||entry.current.package.fingerprint!=m_fingerprint||entry.stateRevision!=stateRevision||(requireEnabled&&!entry.enabled))return false;
    if(value.isEmpty())entry.storage.remove(key);
    else entry.storage.insert(key,value);
    if(!validSavedStorage(entry.storage))return false;
    entry.stateRevision=initialStateRevision(newGeneration());
    if(QUuid(entry.generation).isNull())entry.generation=newGeneration();
    if(!writeRegistry(path,entry))return false;
    rememberRegistry(true);
    return true;
}
bool SandboxExtension::clearSavedState(const QString &revision,const QString &stateRevision,bool confirmed)
{
    if(!confirmed||busy()||revision!=m_revision)return false;
    if(!replaceSavedState(stateRevision,{},false)){
        m_message=i18n("Saved state changed or could not be cleared. Refresh the review before trying again.");Q_EMIT changed();return false;
    }
    resetResult();m_message=i18n("Local extension state cleared. No guest was run.");Q_EMIT changed();return true;
}
bool SandboxExtension::runWithState(TabModel *model,const QString &revision,const QString &context,const QStringList &grants,
                                     const QString &pane,const QVariantMap &metadata,const QString &stateRevision,bool includeState,bool confirmed)
{
    return runInternal(revision,context,grants,model,pane,metadata,confirmed,stateRevision,includeState);
}
bool SandboxExtension::runInternal(const QString &revision,const QString &context,const QStringList &grants,
                                   TabModel *model,const QString &pane,const QVariantMap &metadata,bool confirmed,
                                   const QString &stateRevision,bool includeState)
{
    const auto binary=runtime();
    if(!confirmed||busy()||binary.isEmpty()||m_module.isEmpty()||revision!=m_revision
       ||!publisherVerified()||context.size()>8192||(!context.isEmpty()&&!WorkflowStore::validText(context)))return false;
    if(!mayUseReviewedPackage()){
        resetResult();m_message=i18n("Extension authorization changed or is disabled. Review the installed revision again.");Q_EMIT changed();return false;
    }
    QSet<QString> selected;
    const auto allowed=proposalKinds(m_protocolVersion);
    if(grants.size()>allowed.size())return false;
    for(const auto &grant:grants){
        if(!actionProtocol()||!allowed.contains(grant)||selected.contains(grant))return false;
        selected.insert(grant);
    }
    QVariantMap canonicalState;
    if(includeState||selected.contains(QStringLiteral("save-state"))||selected.contains(QStringLiteral("save-storage"))){
        if(m_protocolVersion>=5)canonicalState=previewSavedState(revision,true);
        if(stateRevision.isEmpty()||canonicalState.isEmpty()||canonicalState.value(QStringLiteral("revision")).toString()!=stateRevision){
            resetResult();m_message=i18n("Review the current installed extension's local state before granting state access.");Q_EMIT changed();return false;
        }
    }else if(!stateRevision.isEmpty())return false;
    QVariantMap canonicalMetadata;
    if(m_protocolVersion>=4){
        const bool needsPane=std::any_of(grants.cbegin(),grants.cend(),paneProposal)||!metadata.isEmpty()||!pane.isEmpty();
        if(!metadata.isEmpty())canonicalMetadata=previewPaneMetadata(model,pane,true);
        if((needsPane&&!reviewedPane(model,pane))||(!metadata.isEmpty()&&canonicalMetadata!=metadata)){
            resetResult();m_message=i18n("Review the current non-private pane and refresh its metadata before running this extension.");Q_EMIT changed();return false;
        }
    }else if(model||!pane.isEmpty()||!metadata.isEmpty())return false;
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
    m_output.clear();resetResult();m_grants=std::move(selected);m_stateRevision=stateRevision;m_boundModel=model;m_boundPane=pane;m_pending=true;m_failed=false;
    m_message=i18n("Running a capability-limited WebAssembly action…");
    // No host directory, environment, socket, terminal or shell capabilities.
    m_process.start(binary,{QStringLiteral("run"),QStringLiteral("-C"),QStringLiteral("cache=n"),
        QStringLiteral("-W"),QStringLiteral("fuel=20000000"),QStringLiteral("-W"),QStringLiteral("max-memory-size=33554432"),
        QStringLiteral("-W"),QStringLiteral("max-instances=1"),QStringLiteral("-W"),QStringLiteral("max-memories=1"),
        QStringLiteral("-W"),QStringLiteral("max-tables=2"),QStringLiteral("-W"),QStringLiteral("max-table-elements=4096"),
        QStringLiteral("-S"),QStringLiteral("inherit-network=n"),QStringLiteral("-S"),QStringLiteral("inherit-env=n"),path});
    QJsonObject request{{QStringLiteral("version"),m_protocolVersion},{QStringLiteral("context"),context}};
    if(m_protocolVersion>=3){auto ordered=grants;ordered.sort();request.insert(QStringLiteral("grants"),QJsonArray::fromStringList(ordered));}
    if(m_protocolVersion>=4){
        QJsonObject target{{QStringLiteral("scope"),pane.isEmpty()?QStringLiteral("none"):QStringLiteral("reviewed-pane")}};
        if(!canonicalMetadata.isEmpty())target.insert(QStringLiteral("metadata"),QJsonObject::fromVariantMap(canonicalMetadata));
        request.insert(QStringLiteral("target"),target);
    }
    if(includeState){
        QJsonObject storage{{QStringLiteral("text"),canonicalState.value(QStringLiteral("text")).toString()}};
        if(m_protocolVersion>=6)storage.insert(QStringLiteral("values"),QJsonObject::fromVariantMap(canonicalState.value(QStringLiteral("values")).toMap()));
        request.insert(QStringLiteral("storage"),storage);
    }
    const auto payload=QJsonDocument(request).toJson(QJsonDocument::Compact);
    m_process.write(payload);m_process.closeWriteChannel();m_timeout.start(5000);
    Q_EMIT changed();return true;
}
void SandboxExtension::finish(bool success)
{
    if(!m_pending)return;
    m_timeout.stop();
    if(!m_failed&&m_output.size()<=MaxOutput)m_output+=m_process.read(MaxOutput+1-m_output.size());
    if(m_output.size()>MaxOutput)success=false;
    const bool authorized=mayUseReviewedPackage();
    const auto result=success&&authorized?parseVersionedResult(m_output,m_protocolVersion):QVariantMap{};
    m_message=result.isEmpty()?i18n("Extension stopped, exceeded its limits, or returned an invalid v%1 result.",m_protocolVersion):result.value(QStringLiteral("message")).toString();
    m_draft=result.value(QStringLiteral("draft")).toString();
    if(!authorized)m_message=i18n("Extension authorization changed while it was running. Results were discarded.");
    if(!result.isEmpty()){
        if(actionProtocol()){
            int withheld=0;
            for(const auto &proposal:result.value(QStringLiteral("actions")).toList()){
                if(m_grants.contains(proposal.toMap().value(QStringLiteral("kind")).toString()))m_proposals.append(proposal);
                else ++withheld;
            }
            m_facts=result.value(QStringLiteral("facts")).toList();
            if(withheld)m_message+=QStringLiteral("\n")+i18np("%1 proposal withheld because its type was not granted.","%1 proposals withheld because their types were not granted.",withheld);
        }
        m_resultRevision=newGeneration();
    }
    m_pending=false;m_output.clear();m_dir.reset();Q_EMIT changed();
}
void SandboxExtension::resetResult()
{
    m_draft.clear();m_resultRevision.clear();m_proposals.clear();m_facts.clear();m_grants.clear();m_boundModel.clear();m_boundPane.clear();m_stateRevision.clear();
}
QString SandboxExtension::previewPaneContext(TabModel *model,const QString &pane,bool confirmed)
{
    if(busy()||!model)return {};
    return model->previewPaneOutput(pane,confirmed);
}
bool SandboxExtension::applyProposal(TabModel *model,const QString &id,const QString &resultRevision,const QString &pane,bool confirmed)
{
    if(!confirmed||busy()||!actionProtocol()||resultRevision.isEmpty()||resultRevision!=m_resultRevision||!model)return false;
    if(!mayUseReviewedPackage()){
        resetResult();m_message=i18n("Extension authorization changed. Review the current package before requesting another action.");Q_EMIT changed();return false;
    }
    for(qsizetype index=0;index<m_proposals.size();++index){
        const auto proposal=m_proposals.at(index).toMap();
        if(proposal.value(QStringLiteral("id")).toString()!=id)continue;
        const auto kind=proposal.value(QStringLiteral("kind")).toString(),value=proposal.value(QStringLiteral("value")).toString();
        if(!m_grants.contains(kind))return false;
        if(m_protocolVersion>=4&&paneProposal(kind)&&(m_boundModel.data()!=model||m_boundPane!=pane||!reviewedPane(model,pane))){
            m_message=i18n("This action belongs to the original non-private pane. Return to that pane or review a new run.");Q_EMIT changed();return false;
        }
        bool accepted=false;
        if(kind==QLatin1String("copy-text"))accepted=model->copyDraft(value);
        else if(kind==QLatin1String("paste-draft")){
            auto *session=model->currentSession();
            accepted=session&&!session->privatePane()&&pane==model->currentPaneId()&&safeLine(value,4096)&&model->pasteDraft(pane,value);
        }else if(kind==QLatin1String("open-https")){
            accepted=trustedHttps(value)&&QDesktopServices::openUrl(QUrl(value,QUrl::StrictMode));
        }else if(kind==QLatin1String("open-folder")){
            const auto canonical=canonicalFolder(value);
            accepted=!canonical.isEmpty()&&QDesktopServices::openUrl(QUrl::fromLocalFile(canonical));
        }else if(kind==QLatin1String("open-local-shell")&&m_protocolVersion>=4){
            const auto canonical=canonicalFolder(value);accepted=!canonical.isEmpty()&&model->openLocalShell(canonical);
        }else if(kind==QLatin1String("connect-ssh")&&m_protocolVersion>=4){
            accepted=WorkflowStore::validDestination(value)&&model->connectSsh(value);
        }else if(kind==QLatin1String("save-state")&&m_protocolVersion>=5){
            if(!replaceSavedState(m_stateRevision,value,true)){
                m_message=i18n("Saved state changed or could not be written. Preview it and run the extension again; nothing was overwritten.");Q_EMIT changed();return false;
            }
            accepted=true;
        }else if(kind==QLatin1String("save-storage")&&m_protocolVersion>=6){
            const auto key=proposal.value(QStringLiteral("label")).toString();
            if(!replaceSavedStorage(m_stateRevision,key,value,true)){
                m_message=i18n("Package-local storage changed or could not be written. Review it and run the extension again; nothing was overwritten.");Q_EMIT changed();return false;
            }
            accepted=true;
        }else if(kind.startsWith(QLatin1String("save-"))&&m_protocolVersion>=3){
            auto *session=model->currentSession();
            const auto name=proposal.value(QStringLiteral("label")).toString();
            if(session&&!session->privatePane()&&!pane.isEmpty()&&pane==model->currentPaneId()){
                // Create-only under the workflow store lock. No runbook is
                // launched, watch armed, or command submitted by importing it.
                if(kind==QLatin1String("save-snippet"))accepted=WorkflowStore::saveNew(WorkflowStore::Kind::Snippets,name,value);
                else if(kind==QLatin1String("save-runbook")&&WorkflowStore::validMacroRecipe(value))
                    accepted=WorkflowStore::saveNew(WorkflowStore::Kind::MacroRecipes,name,value);
                else if(kind==QLatin1String("save-watch")&&WorkflowStore::validWatchPhrase(value))
                    accepted=session->saveOutputWatchRecipe(name,value,false,{});
                else if(m_protocolVersion>=4&&kind==QLatin1String("save-host"))
                    accepted=WorkflowStore::saveNew(WorkflowStore::Kind::Hosts,name,value);
                else if(m_protocolVersion>=4&&kind==QLatin1String("save-composed-watch")){
                    const auto watch=composedWatch(value);
                    if(!watch.isEmpty())accepted=WorkflowStore::saveComposedWatchRecipe(name,watch.value(QStringLiteral("terms")).toStringList(),
                        watch.value(QStringLiteral("mode")).toString(),watch.value(QStringLiteral("repeat")).toBool(),{});
                }else if(m_protocolVersion>=4&&kind==QLatin1String("save-serial-profile")){
                    const auto profile=serialProfile(value);
                    if(!profile.isEmpty())accepted=WorkflowStore::saveSerialProfile(name,profile.value(QStringLiteral("baud")).toInt(),
                        profile.value(QStringLiteral("dataBits")).toInt(),profile.value(QStringLiteral("stopBits")).toInt(),
                        profile.value(QStringLiteral("parity")).toString(),profile.value(QStringLiteral("flow")).toString(),{});
                }
                if(!accepted){m_message=i18n("Workflow was not saved. Its name may already exist or the local store rejected it. No existing definition was replaced.");Q_EMIT changed();return false;}
            }
        }
        if(accepted){m_proposals.removeAt(index);m_message=i18n("Reviewed action applied. Other proposals remain independent.");}
        else m_message=i18n("Action was refused: the target changed, is private, or the requested resource is unavailable.");
        Q_EMIT changed();return accepted;
    }
    return false;
}
bool SandboxExtension::copyResultDraft(TabModel *model,const QString &resultRevision,bool confirmed)
{
    if(!confirmed||busy()||actionProtocol()||!model||m_draft.isEmpty()||resultRevision.isEmpty()||resultRevision!=m_resultRevision)return false;
    if(!mayUseReviewedPackage()){
        resetResult();m_message=i18n("Extension authorization changed. The draft was not copied.");Q_EMIT changed();return false;
    }
    if(!model->copyDraft(m_draft))return false;
    m_draft.clear();m_message=i18n("Reviewed draft copied. No terminal input was sent.");Q_EMIT changed();return true;
}
void SandboxExtension::clear()
{
    m_timeout.stop();m_pending=false;
    if(m_process.state()!=QProcess::NotRunning){m_process.kill();m_process.waitForFinished(1000);}
    m_module.clear();m_output.clear();m_packageBytes.clear();m_fingerprint.clear();m_packageTitle.clear();m_packageId.clear();m_publisherVerified=false;m_protocolVersion=1;m_revision.clear();m_registryGeneration.clear();m_registryInfo.clear();m_registryBound=false;resetResult();m_message.clear();m_dir.reset();Q_EMIT changed();
}
}
