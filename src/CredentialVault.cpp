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
#ifdef Q_OS_WIN
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <wincred.h>
#elif defined(Q_OS_MACOS)
#include <Security/Security.h>
#endif

namespace Kwi
{
namespace {
const QString Service=QStringLiteral("io.github.snapetech_org.kwing");
const QString Index=QStringLiteral("credentialVault/labels");
constexpr qsizetype MaxSecret=1024;
void wipe(QByteArray &value) { value.fill('\0'); value.clear(); }
#ifdef Q_OS_MACOS
struct CFRef {
    CFTypeRef value{};
    explicit CFRef(CFTypeRef v):value(v){}
    ~CFRef(){ if(value) CFRelease(value); }
    CFRef(const CFRef&)=delete;
};
#endif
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
        } else m_message=i18n("The credential store rejected the request, the item was missing, or authentication was cancelled.");
        wipe(result.secret);
        m_model.clear(); m_pane.clear(); m_name.clear();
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
void CredentialVault::discardPaste() {m_model.clear();m_pane.clear();}
CredentialVault::Result CredentialVault::operate(Mode action,const QString &name,QByteArray secret)
{
    Result result;
#ifdef Q_OS_WIN
    const auto target= (Service+QLatin1Char('/')+name).toStdWString();
    if(action==Mode::Store) {
        CREDENTIALW entry{};
        entry.Type=CRED_TYPE_GENERIC;
        entry.TargetName=const_cast<LPWSTR>(target.c_str());
        entry.CredentialBlobSize=static_cast<DWORD>(secret.size());
        entry.CredentialBlob=reinterpret_cast<LPBYTE>(secret.data());
        entry.Persist=CRED_PERSIST_LOCAL_MACHINE;
        result.ok=CredWriteW(&entry,0);
    } else if(action==Mode::Remove) result.ok=CredDeleteW(target.c_str(),CRED_TYPE_GENERIC,0);
    else {
        PCREDENTIALW entry{};
        if(CredReadW(target.c_str(),CRED_TYPE_GENERIC,0,&entry)) {
            if(entry->CredentialBlobSize>0 && entry->CredentialBlobSize<=MaxSecret) {
                result.secret=QByteArray(reinterpret_cast<char*>(entry->CredentialBlob),entry->CredentialBlobSize);
                result.ok=true;
            }
            SecureZeroMemory(entry->CredentialBlob,entry->CredentialBlobSize);
            CredFree(entry);
        }
    }
#elif defined(Q_OS_MACOS)
    const auto label=name.toUtf8();
    CFRef account(CFStringCreateWithBytes(kCFAllocatorDefault,reinterpret_cast<const UInt8*>(label.constData()),label.size(),kCFStringEncodingUTF8,false));
    CFRef query(CFDictionaryCreateMutable(kCFAllocatorDefault,0,&kCFTypeDictionaryKeyCallBacks,&kCFTypeDictionaryValueCallBacks));
    auto dictionary=(CFMutableDictionaryRef)query.value;
    if(account.value && dictionary) {
        CFDictionarySetValue(dictionary,kSecClass,kSecClassGenericPassword);
        CFDictionarySetValue(dictionary,kSecAttrService,CFSTR("io.github.snapetech_org.kwing"));
        CFDictionarySetValue(dictionary,kSecAttrAccount,account.value);
        if(action==Mode::Remove) result.ok=SecItemDelete(dictionary)==errSecSuccess;
        else if(action==Mode::Store) {
            CFRef data(CFDataCreate(kCFAllocatorDefault,reinterpret_cast<const UInt8*>(secret.constData()),secret.size()));
            if(data.value) {
                CFRef update(CFDictionaryCreateMutable(kCFAllocatorDefault,0,&kCFTypeDictionaryKeyCallBacks,&kCFTypeDictionaryValueCallBacks));
                auto values=(CFMutableDictionaryRef)update.value;
                if(values) {
                    CFDictionarySetValue(values,kSecValueData,data.value);
                    auto code=SecItemUpdate(dictionary,values);
                    if(code==errSecItemNotFound) {
                        CFDictionarySetValue(dictionary,kSecValueData,data.value);
                        // Do not opt into iCloud/synchronizable secrets.
                        code=SecItemAdd(dictionary,nullptr);
                    }
                    result.ok=code==errSecSuccess;
                }
            }
        } else {
            CFDictionarySetValue(dictionary,kSecReturnData,kCFBooleanTrue);
            CFDictionarySetValue(dictionary,kSecMatchLimit,kSecMatchLimitOne);
            CFTypeRef raw{};
            if(SecItemCopyMatching(dictionary,&raw)==errSecSuccess && raw) {
                CFRef data(raw);
                if(CFGetTypeID(raw)==CFDataGetTypeID()) {
                    auto bytes=(CFDataRef)raw;
                    const auto count=CFDataGetLength(bytes);
                    if(count>0&&count<=MaxSecret) {
                        result.secret=QByteArray(reinterpret_cast<const char*>(CFDataGetBytePtr(bytes)),count);
                        result.ok=true;
                    }
                }
            }
        }
    }
#else
    const auto binary=QStandardPaths::findExecutable(QStringLiteral("secret-tool"));
    if(!binary.isEmpty()) {
        QProcess process;
        process.setStandardErrorFile(QProcess::nullDevice());
        QStringList args;
        if(action==Mode::Store) args={QStringLiteral("store"),QStringLiteral("--label=kwiNG: ")+name};
        else args={action==Mode::Remove?QStringLiteral("clear"):QStringLiteral("lookup")};
        args.append({QStringLiteral("application"),Service,QStringLiteral("label"),name});
        process.start(binary,args);
        if(process.waitForStarted(3000)) {
            if(action==Mode::Store) process.write(secret);
            process.closeWriteChannel();
            if(process.waitForFinished(60000) && process.exitStatus()==QProcess::NormalExit && process.exitCode()==0) {
                result.ok=true;
                if(action==Mode::Read) {
                    result.secret=process.readAllStandardOutput();
                    if(result.secret.endsWith('\n')) result.secret.chop(1);
                    if(result.secret.isEmpty()||result.secret.size()>MaxSecret) {wipe(result.secret);result.ok=false;}
                }
            } else if(process.state()!=QProcess::NotRunning) {process.kill();process.waitForFinished(1000);}
        }
    }
#endif
    wipe(secret);
    return result;
}
}
