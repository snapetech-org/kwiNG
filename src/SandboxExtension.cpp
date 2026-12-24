// SPDX-License-Identifier: GPL-3.0-only
#include "SandboxExtension.h"
#include "WorkflowStore.h"
#include <KLocalizedString>
#include <QCryptographicHash>
#include <QDir>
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
constexpr qsizetype MaxModule=2*1024*1024,MaxOutput=32*1024,MaxPackage=3*1024*1024;
bool rawModule(const QByteArray &bytes){
    return bytes.size()>=8&&bytes.size()<=MaxModule&&bytes.startsWith(QByteArray("\0asm\1\0\0\0",8));
}
bool matches(const QString &text,const QString &pattern){const auto match=QRegularExpression(pattern).match(text);return match.hasMatch()&&match.capturedLength()==text.size();}
struct SignedPackage { QByteArray module;QString fingerprint,title; };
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
        ||!matches(release,QStringLiteral("^[0-9][A-Za-z0-9.+-]{0,47}$"))||abi!=QLatin1String("wasi-preview1")||capability!=QLatin1String("explicit-context-draft")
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
        name+QStringLiteral(" (")+id+QStringLiteral(" · ")+release+QLatin1Char(')')};
#else
    Q_UNUSED(bytes);return {};
#endif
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
        auto verified=verifiedPackage(bytes);
        if(verified.module.isEmpty()){m_message=i18n("Signed extension package is invalid, unsupported, or its signature does not match.");Q_EMIT changed();return false;}
        m_module=std::move(verified.module);m_fingerprint=std::move(verified.fingerprint);m_packageTitle=std::move(verified.title);
        // Bind the review to the whole package (including identity and signature)
        // rather than merely the executable module.
        m_revision=QString::fromLatin1(QCryptographicHash::hash(bytes,QCryptographicHash::Sha256).toHex());
        m_message=i18n("Package signature is valid. Verify its publisher fingerprint through a separate trusted source before running.");
    }else if(rawModule(bytes)){
        m_module=bytes;m_revision=QString::fromLatin1(QCryptographicHash::hash(m_module,QCryptographicHash::Sha256).toHex());
        m_message=i18n("Unsigned module reviewed: %1 bytes. Only explicitly entered context is supplied.",m_module.size());
    }else{
        m_message=i18n("Choose a raw WebAssembly v1 module no larger than 2 MiB or a signed .kwiext package.");Q_EMIT changed();return false;
    }
    Q_EMIT changed();return true;
}
bool SandboxExtension::verifyPublisher(const QString &fingerprint,bool confirmed){
    if(busy()||!signedPackage())return false;
    m_publisherVerified=confirmed&&matches(fingerprint.trimmed().toLower(),QStringLiteral("^[0-9a-f]{64}$"))
        &&fingerprint.trimmed().compare(m_fingerprint,Qt::CaseInsensitive)==0;
    m_message=m_publisherVerified?i18n("Publisher fingerprint matched the reviewed package. Explicit run authorization is still required.")
        :i18n("Publisher fingerprint did not match. The package will not run.");
    Q_EMIT changed();return m_publisherVerified;
}
QVariantMap SandboxExtension::parseResult(const QByteArray &bytes)
{
    if(bytes.isEmpty()||bytes.size()>MaxOutput)return {};
    QStringDecoder decoder(QStringDecoder::Utf8);
    const QString decoded=decoder(bytes);if(decoded.isEmpty()||decoder.hasError())return {};
    QJsonParseError error;const auto doc=QJsonDocument::fromJson(bytes,&error);
    if(error.error!=QJsonParseError::NoError||!doc.isObject())return {};
    const auto object=doc.object();
    if(object.value(QStringLiteral("version")).toInt()!=1)return {};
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
    m_output.clear();m_draft.clear();m_pending=true;m_failed=false;
    m_message=i18n("Running a capability-limited WebAssembly action…");
    // No host directory, environment, socket, terminal or shell capabilities.
    m_process.start(binary,{QStringLiteral("run"),QStringLiteral("-C"),QStringLiteral("cache=n"),
        QStringLiteral("-W"),QStringLiteral("fuel=20000000"),QStringLiteral("-W"),QStringLiteral("max-memory-size=33554432"),
        QStringLiteral("-W"),QStringLiteral("max-instances=1"),QStringLiteral("-W"),QStringLiteral("max-memories=1"),
        QStringLiteral("-W"),QStringLiteral("max-tables=2"),QStringLiteral("-W"),QStringLiteral("max-table-elements=4096"),
        QStringLiteral("-S"),QStringLiteral("inherit-network=n"),QStringLiteral("-S"),QStringLiteral("inherit-env=n"),path});
    const auto payload=QJsonDocument(QJsonObject{{QStringLiteral("version"),1},{QStringLiteral("context"),context}}).toJson(QJsonDocument::Compact);
    m_process.write(payload);m_process.closeWriteChannel();m_timeout.start(5000);
    Q_EMIT changed();return true;
}
void SandboxExtension::finish(bool success)
{
    if(!m_pending)return;
    m_timeout.stop();m_output+=m_process.readAllStandardOutput();
    const auto result=success?parseResult(m_output):QVariantMap{};
    m_message=result.isEmpty()?i18n("Extension stopped, exceeded its limits, or returned an invalid v1 result."):result.value(QStringLiteral("message")).toString();
    m_draft=result.value(QStringLiteral("draft")).toString();
    m_pending=false;m_output.clear();m_dir.reset();Q_EMIT changed();
}
void SandboxExtension::clear()
{
    m_timeout.stop();m_pending=false;
    if(m_process.state()!=QProcess::NotRunning){m_process.kill();m_process.waitForFinished(1000);}
    m_module.clear();m_output.clear();m_fingerprint.clear();m_packageTitle.clear();m_publisherVerified=false;m_revision.clear();m_draft.clear();m_message.clear();m_dir.reset();Q_EMIT changed();
}
}
