// SPDX-License-Identifier: BSD-2-Clause
#include "NativeCredential.h"
#include <Security/Security.h>
namespace Kwi {
namespace {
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
bool nativeCredentialForService(CredentialAction action,const std::string &service,const std::string &name,std::string &secret)
{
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
        if(action==CredentialAction::Remove) ok=SecItemDelete(dictionary)==errSecSuccess;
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
                    if(count>0&&count<=2400) {
                        secret.assign(reinterpret_cast<const char*>(CFDataGetBytePtr(bytes)),count);
                        ok=true;
                    }
                }
            }
        }
    }
    return ok;
}
}
