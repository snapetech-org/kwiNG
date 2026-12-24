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
#include <QStandardPaths>
#include <QStringDecoder>
#include <QVariantMap>
namespace Kwi {
namespace {
constexpr qsizetype MaxModule=2*1024*1024,MaxOutput=32*1024;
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
    QFile file(url.toLocalFile());
    if(!url.isLocalFile()||!url.host().isEmpty()||!QFileInfo(file).isFile()||!file.open(QIODevice::ReadOnly))return false;
    auto bytes=file.read(MaxModule+1);
    // Only raw WebAssembly v1 modules, not native serialized artifacts or components.
    if(bytes.size()<8||bytes.size()>MaxModule||!bytes.startsWith(QByteArray("\0asm\1\0\0\0",8))){
        m_message=i18n("Choose a raw WebAssembly v1 module no larger than 2 MiB.");Q_EMIT changed();return false;
    }
    m_module=std::move(bytes);
    m_revision=QString::fromLatin1(QCryptographicHash::hash(m_module,QCryptographicHash::Sha256).toHex());
    m_message=i18n("Module reviewed: %1 bytes. Only explicitly entered context is supplied.",m_module.size());
    Q_EMIT changed();return true;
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
       ||context.size()>8192||(!context.isEmpty()&&!WorkflowStore::validText(context)))return false;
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
    m_module.clear();m_output.clear();m_revision.clear();m_draft.clear();m_message.clear();m_dir.reset();Q_EMIT changed();
}
}
