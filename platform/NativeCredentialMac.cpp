// SPDX-License-Identifier: BSD-2-Clause
#include "NativeCredential.h"
#include <Security/Security.h>
namespace Kwi {
namespace {
CredentialStatus statusForError(OSStatus error)
{
    if(error==errSecSuccess)return CredentialStatus::Success;
    if(error==errSecItemNotFound)return CredentialStatus::NotFound;
    if(error==errSecAuthFailed)return CredentialStatus::AccessDenied;
    if(error==errSecUserCanceled)return CredentialStatus::Cancelled;
    if(error==errSecInteractionNotAllowed||error==errSecInteractionRequired)return CredentialStatus::Locked;
    if(error==errSecNotAvailable||error==errSecNoSuchKeychain)return CredentialStatus::Unavailable;
    return CredentialStatus::Failed;
}
void setStatus(CredentialStatus *status,CredentialStatus value)
{
    if(status)*status=value;
}
struct CFRef {
    CFTypeRef value{};
    explicit CFRef(CFTypeRef v):value(v){}
    ~CFRef(){ if(value) CFRelease(value); }
    CFRef(const CFRef&)=delete;
};

}
bool nativeCredential(CredentialAction action,const std::string &name,std::string &secret)
{
    if(secret.size()>1024)return false;
    if(action!=CredentialAction::Read)return nativeCredentialForService(action,"io.github.snapetech_org.kwing",name,secret);
    std::string buffer;
    const bool ok=nativeCredentialForService(action,"io.github.snapetech_org.kwing",name,buffer)&&buffer.size()<=1024;
    if(ok)secret=buffer;
    volatile char *clear=buffer.data();for(size_t i=0;i<buffer.size();++i)clear[i]=0;
    return ok;
}
bool nativeCredentialForService(CredentialAction action,const std::string &service,const std::string &name,
    std::string &secret,CredentialStatus *status)
{
    setStatus(status,CredentialStatus::Failed);
    if(service.empty()||service.size()>128||service.find('\0')!=std::string::npos)return false;
    if(name.empty()||name.size()>320||name.find('\0')!=std::string::npos||secret.size()>2400)return false;
    if(action==CredentialAction::Store&&secret.empty())return false;
    bool ok=false;
    const auto &label=name;
    CFRef account(CFStringCreateWithBytes(kCFAllocatorDefault,reinterpret_cast<const UInt8*>(label.data()),label.size(),kCFStringEncodingUTF8,false));
    CFRef serviceValue(CFStringCreateWithBytes(kCFAllocatorDefault,reinterpret_cast<const UInt8*>(service.data()),service.size(),kCFStringEncodingUTF8,false));
    CFRef query(CFDictionaryCreateMutable(kCFAllocatorDefault,0,&kCFTypeDictionaryKeyCallBacks,&kCFTypeDictionaryValueCallBacks));
    auto dictionary=(CFMutableDictionaryRef)query.value;
    if(account.value && serviceValue.value && dictionary) {
        CFDictionarySetValue(dictionary,kSecClass,kSecClassGenericPassword);
        CFDictionarySetValue(dictionary,kSecAttrService,serviceValue.value);
        CFDictionarySetValue(dictionary,kSecAttrAccount,account.value);
        if(action==CredentialAction::Remove) {
            const auto code=SecItemDelete(dictionary);
            ok=code==errSecSuccess;
            setStatus(status,statusForError(code));
        }
        else if(action==CredentialAction::Store) {
            CFRef data(CFDataCreate(kCFAllocatorDefault,reinterpret_cast<const UInt8*>(secret.data()),secret.size()));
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
                    ok=code==errSecSuccess;
                    setStatus(status,statusForError(code));
                }
            }
        } else {
            CFDictionarySetValue(dictionary,kSecReturnData,kCFBooleanTrue);
            CFDictionarySetValue(dictionary,kSecMatchLimit,kSecMatchLimitOne);
            CFTypeRef raw{};
            const auto code=SecItemCopyMatching(dictionary,&raw);
            setStatus(status,statusForError(code));
            if(code==errSecSuccess && raw) {
                CFRef data(raw);
                if(CFGetTypeID(raw)==CFDataGetTypeID()) {
                    auto bytes=(CFDataRef)raw;
                    const auto count=CFDataGetLength(bytes);
                    if(count>0&&count<=2400) {
                        secret.assign(reinterpret_cast<const char*>(CFDataGetBytePtr(bytes)),count);
                        ok=true;
                        setStatus(status,CredentialStatus::Success);
                    }
                }
                if(!ok)setStatus(status,CredentialStatus::Failed);
            } else if(code==errSecSuccess)setStatus(status,CredentialStatus::Failed);
        }
    }
    return ok;
}
}
