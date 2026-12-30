// SPDX-License-Identifier: BSD-2-Clause
#include "NativeCredential.h"
#include <chrono>
#include <iostream>
#include <random>
using Kwi::CredentialAction;
using Kwi::CredentialStatus;
using Kwi::nativeCredential;
int main()
{
    const auto label="qualification-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count())+
        "-"+std::to_string(std::random_device{}());
    const std::string service="io.github.snapetech_org.kwing";
    std::string value="test-only-secret-one";
    struct Cleanup {std::string label;~Cleanup(){std::string ignored;nativeCredential(CredentialAction::Remove,label,ignored);}} cleanup{label};
    CredentialStatus status=CredentialStatus::Failed;
    if(!Kwi::nativeCredentialForService(CredentialAction::Store,service,label,value,&status)||status!=CredentialStatus::Success){std::cerr<<"Native store failed\n";return 1;}
    value.clear();
    if(!nativeCredential(CredentialAction::Read,label,value)||value!="test-only-secret-one"){std::cerr<<"Native read failed\n";return 2;}
    value="test-only-replacement";
    if(!nativeCredential(CredentialAction::Store,label,value)){std::cerr<<"Native replacement failed\n";return 3;}
    value.clear();
    if(!nativeCredential(CredentialAction::Read,label,value)||value!="test-only-replacement"){std::cerr<<"Replacement read failed\n";return 4;}
    if(!Kwi::nativeCredentialForService(CredentialAction::Remove,service,label,value,&status)||status!=CredentialStatus::Success){std::cerr<<"Native deletion failed\n";return 5;}
    value.clear();
    if(Kwi::nativeCredentialForService(CredentialAction::Read,service,label,value,&status)||status!=CredentialStatus::NotFound){std::cerr<<"Deleted credential status was not reported as missing\n";return 6;}
    const std::string scope="io.github.snapetech_org.kwing.account-sync";
    struct ScopedCleanup {std::string service,label;~ScopedCleanup(){std::string ignored;Kwi::nativeCredentialForService(CredentialAction::Remove,service,label,ignored);}} scoped{scope,label};
    value=std::string(1800,'a');
    if(!Kwi::nativeCredentialForService(CredentialAction::Store,scope,label,value,&status)||status!=CredentialStatus::Success)return 7;
    value.clear();
    if(nativeCredential(CredentialAction::Read,label,value))return 8;
    if(!Kwi::nativeCredentialForService(CredentialAction::Read,scope,label,value,&status)||status!=CredentialStatus::Success||value!=std::string(1800,'a'))return 9;
    if(!Kwi::nativeCredentialForService(CredentialAction::Remove,scope,label,value,&status)||status!=CredentialStatus::Success)return 10;
    value.clear();
    if(Kwi::nativeCredentialForService(CredentialAction::Read,scope,label,value,&status)||status!=CredentialStatus::NotFound)return 11;
    std::cout<<"Native keychain lifecycle and separate non-pasteable account namespace passed.\n";
}
