// SPDX-License-Identifier: BSD-2-Clause
#include "NativeCredential.h"
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <wincred.h>
namespace Kwi {
bool nativeCredential(CredentialAction action,const std::string &name,std::string &secret)
{
    if(name.empty()||name.size()>320||name.find('\0')!=std::string::npos||secret.size()>1024) return false;
    const std::string utf8="io.github.snapetech_org.kwing/"+name;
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
    const bool ok=entry->CredentialBlobSize>0&&entry->CredentialBlobSize<=1024;
    if(ok)secret.assign(reinterpret_cast<const char*>(entry->CredentialBlob),entry->CredentialBlobSize);
    if(entry->CredentialBlobSize)SecureZeroMemory(entry->CredentialBlob,entry->CredentialBlobSize);
    CredFree(entry);
    return ok;
}
}
