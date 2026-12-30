// SPDX-FileCopyrightText: 2026 SnapeTech contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
#include "CredentialVault.h"
#include "TabModel.h"
#include "TerminalSession.h"
#include "WorkflowStore.h"
#include <KLocalizedString>
#include <QProcess>
#include <QRegularExpression>
#include <QSettings>
#include <QStandardPaths>
#include <QStringDecoder>
#include <QtConcurrentRun>
#if defined(Q_OS_WIN) || defined(Q_OS_MACOS)
#include "NativeCredential.h"
#endif

namespace Kwi
{
namespace {
const QString Service=QStringLiteral("io.github.snapetech_org.kwing");
const QString Index=QStringLiteral("credentialVault/labels");
constexpr qsizetype MaxSecret=1024;
void wipe(QByteArray &value) { value.fill('\0'); value.clear(); }

}
CredentialVault::CredentialVault(QObject *parent):QObject(parent)
{
    connect(&m_job,&QFutureWatcher<Result>::finished,this,[this] {
        auto future=m_job.future();
        auto result=future.takeResult();
        m_pending=false;
        if (result.ok && m_mode==Mode::Read) {
            QStringDecoder decoder(QStringDecoder::Utf8);
            QString text=decoder(result.secret);
            if (!decoder.hasError() && validSecret(text) && eligible(m_model,m_pane)
                && m_model->pasteDraft(m_pane,text)) {
                m_message=i18n("Credential sent to the reviewed private pane. No Enter was sent.");
            } else m_message=i18n("Credential not sent: target changed, is not private, or the value is unsupported.");
            text.fill(QChar::Null);
        } else if (result.ok && m_mode==Mode::DraftRead) {
            QStringDecoder decoder(QStringDecoder::Utf8);
            QString text=decoder(result.secret);
            if (!decoder.hasError() && validSecret(text) && eligible(m_model,m_pane)) {
                Q_EMIT draftSecretReady(m_parameter,text);
                m_message=i18n("Credential loaded into the masked template field. Review the exact command before pasting.");
            } else m_message=i18n("Credential not loaded: target changed, is not private, or the value is unsupported.");
            text.fill(QChar::Null);
        } else if (result.ok) {
            QSettings settings;
            auto names=labels();
            if (m_mode==Mode::Store && !names.contains(m_name)) names.append(m_name);
            if (m_mode==Mode::Remove) names.removeAll(m_name);
            names.sort(Qt::CaseInsensitive);
            settings.setValue(Index,names); settings.sync();
            m_message=settings.status()==QSettings::NoError
                ? (m_mode==Mode::Store?i18n("Saved in the system credential store."):i18n("Removed from the system credential store."))
                : i18n("System credential action succeeded, but the local label index could not be updated. Enter the same label manually.");
        } else if(m_mode==Mode::Remove && result.failure==Failure::Missing) {
            QSettings settings;
            auto names=labels();
            names.removeAll(m_name);
            settings.setValue(Index,names);
            settings.sync();
            m_message=settings.status()==QSettings::NoError
                ? i18n("Credential was already absent; its local label was removed.")
                : i18n("Credential was already absent, but its local label could not be updated.");
        } else m_message=failureMessage(result.failure);
        wipe(result.secret);
        m_model.clear(); m_pane.clear(); m_name.clear(); m_parameter.clear();
        Q_EMIT changed();
    });
}
QString CredentialVault::provider() const {
#ifdef Q_OS_WIN
    return i18n("Windows Credential Manager");
#elif defined(Q_OS_MACOS)
    return i18n("macOS Keychain");
#else
    return i18n("Secret Service (secret-tool)");
#endif
}
bool CredentialVault::available() const {
#if defined(Q_OS_WIN) || defined(Q_OS_MACOS)
    return true;
#else
    return !QStandardPaths::findExecutable(QStringLiteral("secret-tool")).isEmpty();
#endif
}
QStringList CredentialVault::labels() const {
    auto keys=QSettings().value(Index).toStringList();
    keys.removeIf([](const QString &name){return !validLabel(name);});
    keys.removeDuplicates();
    if(keys.size()>256) keys.resize(256);
    return keys;
}
bool CredentialVault::validLabel(const QString &name) {
    return WorkflowStore::validName(name) && name.size()<=80;
}
bool CredentialVault::validSecret(const QString &secret) {
    return !secret.isEmpty() && secret.toUtf8().size()<=MaxSecret && WorkflowStore::validText(secret)
        && !secret.contains(QLatin1Char('\n')) && !secret.contains(QLatin1Char('\t')) && !secret.contains(QLatin1Char('\r'));
}
QString CredentialVault::failureMessage(Failure failure)
{
    switch(failure) {
    case Failure::Missing: return i18n("Credential not found in the system store.");
    case Failure::Denied: return i18n("The system credential store denied access.");
    case Failure::Cancelled: return i18n("Authentication was cancelled. No value was loaded or changed.");
    case Failure::Locked: return i18n("The system credential store is locked or cannot open its authentication prompt.");
    case Failure::Unavailable: return i18n("The system credential provider is unavailable for this user session.");
    case Failure::ProviderRejected: return i18n("The Secret Service did not complete the request. It may be locked, unavailable, or have declined access.");
    case Failure::None: return i18n("Credential action completed.");
    case Failure::Failed: return i18n("The system credential action failed. Check provider permissions and try again.");
    }
    return i18n("The system credential action failed. Check provider permissions and try again.");
}
bool CredentialVault::eligible(TabModel *model,const QString &pane) {
    const auto *session=model?model->currentSession():nullptr;
    return session && !pane.isEmpty() && pane==model->currentPaneId() && session->privatePane()
        && session->state()==Session::State::Running && !session->isReadOnly() && !session->alternateScreen();
}
bool CredentialVault::begin(Mode mode,const QString &name,QByteArray secret) {
    if (busy() || !available() || !validLabel(name)) { wipe(secret); return false; }
    m_mode=mode; m_name=name; m_pending=true;
    m_message=i18n("Waiting for the system credential store…");
    m_job.setFuture(QtConcurrent::run([mode,name,secret=std::move(secret)]() mutable {return operate(mode,name,std::move(secret));}));
    Q_EMIT changed(); return true;
}
bool CredentialVault::store(const QString &name,const QString &secret,bool confirmed) {
    if(!confirmed || !validSecret(secret) || (!labels().contains(name)&&labels().size()>=256)) return false;
    return begin(Mode::Store,name,secret.toUtf8());
}
bool CredentialVault::remove(const QString &name,bool confirmed) {return confirmed && begin(Mode::Remove,name);}
bool CredentialVault::paste(const QString &name,TabModel *model,const QString &pane,bool confirmed) {
    if(!confirmed || busy() || !eligible(model,pane)) return false;
    m_model=model; m_pane=pane;
    if(begin(Mode::Read,name)) return true;
    discardPaste(); return false;
}
bool CredentialVault::loadForDraft(const QString &name,const QString &parameter,TabModel *model,const QString &pane,bool confirmed) {
    static const QRegularExpression parameterPattern(QStringLiteral(R"(\A[a-zA-Z_][a-zA-Z0-9_]{0,31}\z)"));
    if(!confirmed || busy() || !eligible(model,pane) || !validLabel(name) || !parameterPattern.match(parameter).hasMatch()) return false;
    m_model=model; m_pane=pane; m_parameter=parameter;
    if(begin(Mode::DraftRead,name)) return true;
    discardPaste(); return false;
}
void CredentialVault::discardPaste() {m_model.clear();m_pane.clear();m_parameter.clear();}
CredentialVault::Result CredentialVault::operate(Mode action,const QString &name,QByteArray secret)
{
    return operateScoped(action,Service,name,std::move(secret),MaxSecret);
}
CredentialVault::Result CredentialVault::operateScoped(Mode action,const QString &service,const QString &name,QByteArray secret,qsizetype maxBytes)
{
    Result result;
    if(secret.size()>maxBytes){wipe(secret);return result;}
#if defined(Q_OS_WIN) || defined(Q_OS_MACOS)
    auto bytes=secret.toStdString();
    const auto mode=action==Mode::Store?CredentialAction::Store:
        action==Mode::Remove?CredentialAction::Remove:CredentialAction::Read;
    CredentialStatus status=CredentialStatus::Failed;
    result.ok=nativeCredentialForService(mode,service.toUtf8().toStdString(),name.toUtf8().toStdString(),bytes,&status);
    switch(status) {
    case CredentialStatus::Success: result.failure=Failure::None; break;
    case CredentialStatus::NotFound: result.failure=Failure::Missing; break;
    case CredentialStatus::AccessDenied: result.failure=Failure::Denied; break;
    case CredentialStatus::Cancelled: result.failure=Failure::Cancelled; break;
    case CredentialStatus::Locked: result.failure=Failure::Locked; break;
    case CredentialStatus::Unavailable: result.failure=Failure::Unavailable; break;
    case CredentialStatus::Failed: result.failure=Failure::Failed; break;
    }
    const bool readAction=action==Mode::Read||action==Mode::DraftRead;
    if(result.ok&&readAction&&qsizetype(bytes.size())>maxBytes) {result.ok=false;result.failure=Failure::Failed;}
    if(result.ok&&readAction)result.secret=QByteArray(bytes.data(),qsizetype(bytes.size()));
    volatile char *clear=bytes.data();
    for(size_t i=0;i<bytes.size();++i)clear[i]=0;
#else
    const auto binary=QStandardPaths::findExecutable(QStringLiteral("secret-tool"));
    if(binary.isEmpty())result.failure=Failure::Unavailable;
    else {
        QProcess process;
        process.setStandardErrorFile(QProcess::nullDevice());
        QStringList args;
        if(action==Mode::Store) args={QStringLiteral("store"),QStringLiteral("--label=kwiNG: ")+name};
        else args={action==Mode::Remove?QStringLiteral("clear"):QStringLiteral("lookup")};
        args.append({QStringLiteral("application"),service,QStringLiteral("label"),name});
        process.start(binary,args);
        if(process.waitForStarted(3000)) {
            if(action==Mode::Store) process.write(secret);
            process.closeWriteChannel();
            if(process.waitForFinished(60000) && process.exitStatus()==QProcess::NormalExit && process.exitCode()==0) {
                result.ok=true;
                result.failure=Failure::None;
                if(action==Mode::Read||action==Mode::DraftRead) {
                    result.secret=process.readAllStandardOutput();
                    if(result.secret.endsWith('\n')) result.secret.chop(1);
                    if(result.secret.isEmpty()||result.secret.size()>maxBytes) {
                        wipe(result.secret);result.ok=false;result.failure=Failure::Failed;
                    }
                }
            } else {
                result.failure=Failure::ProviderRejected;
                if(process.state()!=QProcess::NotRunning) {process.kill();process.waitForFinished(1000);}
            }
        } else result.failure=Failure::Unavailable;
    }
#endif
    wipe(secret);
    return result;
}
}
