// SPDX-License-Identifier: BSD-2-Clause
#include "NativeCredential.h"
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <wincred.h>
namespace Kwi {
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
    if(service.empty()||service.size()>128||service.find('\0')!=std::string::npos||service.find('/')!=std::string::npos)return false;
    if(name.empty()||name.size()>320||name.find('\0')!=std::string::npos||secret.size()>2400) return false;
    const std::string utf8=service+"/"+name;
    const int size=MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,utf8.data(),int(utf8.size()),nullptr,0);
    if(size<=0)return false;
    std::wstring target(size,L'\0');
    if(MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,utf8.data(),int(utf8.size()),target.data(),size)!=size)return false;
    if(action==CredentialAction::Store) {
        if(secret.empty())return false;
        CREDENTIALW entry{};
        entry.Type=CRED_TYPE_GENERIC;entry.TargetName=target.data();
        entry.CredentialBlobSize=static_cast<DWORD>(secret.size());
        entry.CredentialBlob=reinterpret_cast<LPBYTE>(secret.data());
        entry.Persist=CRED_PERSIST_LOCAL_MACHINE;
        return CredWriteW(&entry,0)!=FALSE;
    }
    if(action==CredentialAction::Remove)return CredDeleteW(target.c_str(),CRED_TYPE_GENERIC,0)!=FALSE;
    PCREDENTIALW entry{};
    if(!CredReadW(target.c_str(),CRED_TYPE_GENERIC,0,&entry))return false;
    const bool ok=entry->CredentialBlobSize>0&&entry->CredentialBlobSize<=2400;
    if(ok)secret.assign(reinterpret_cast<const char*>(entry->CredentialBlob),entry->CredentialBlobSize);
    if(entry->CredentialBlobSize)SecureZeroMemory(entry->CredentialBlob,entry->CredentialBlobSize);
    CredFree(entry);
    return ok;
}
}
