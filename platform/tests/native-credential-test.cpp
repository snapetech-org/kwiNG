// SPDX-License-Identifier: BSD-2-Clause
#include "NativeCredential.h"
#include <chrono>
#include <iostream>
#include <random>
using Kwi::CredentialAction;
using Kwi::nativeCredential;
int main()
{
    const auto label="qualification-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count())+
        "-"+std::to_string(std::random_device{}());
    std::string value="test-only-secret-one";
    struct Cleanup {std::string label;~Cleanup(){std::string ignored;nativeCredential(CredentialAction::Remove,label,ignored);}} cleanup{label};
    std::cout<<"credential lifecycle: store"<<std::endl;
    if(!nativeCredential(CredentialAction::Store,label,value)){std::cerr<<"Native store failed\n";return 1;}
    value.clear();
    std::cout<<"credential lifecycle: read"<<std::endl;
    if(!nativeCredential(CredentialAction::Read,label,value)||value!="test-only-secret-one"){std::cerr<<"Native read failed\n";return 2;}
    value="test-only-replacement";
    std::cout<<"credential lifecycle: update"<<std::endl;
    if(!nativeCredential(CredentialAction::Store,label,value)){std::cerr<<"Native replacement failed\n";return 3;}
    value.clear();
    std::cout<<"credential lifecycle: verify update"<<std::endl;
    if(!nativeCredential(CredentialAction::Read,label,value)||value!="test-only-replacement"){std::cerr<<"Replacement read failed\n";return 4;}
    std::cout<<"credential lifecycle: delete"<<std::endl;
    if(!nativeCredential(CredentialAction::Remove,label,value)){std::cerr<<"Native deletion failed\n";return 5;}
    value.clear();
    std::cout<<"credential lifecycle: verify deletion"<<std::endl;
    if(nativeCredential(CredentialAction::Read,label,value)){std::cerr<<"Deleted credential still accessible\n";return 6;}
    const std::string scope="io.github.snapetech_org.kwing.account-sync";
    struct ScopedCleanup {std::string service,label;~ScopedCleanup(){std::string ignored;Kwi::nativeCredentialForService(CredentialAction::Remove,service,label,ignored);}} scoped{scope,label};
    value=std::string(1800,'a');
    std::cout<<"credential lifecycle: store scoped secret"<<std::endl;
    if(!Kwi::nativeCredentialForService(CredentialAction::Store,scope,label,value))return 7;
    value.clear();
    std::cout<<"credential lifecycle: check namespace isolation"<<std::endl;
    if(nativeCredential(CredentialAction::Read,label,value))return 8;
    std::cout<<"credential lifecycle: read scoped secret"<<std::endl;
    if(!Kwi::nativeCredentialForService(CredentialAction::Read,scope,label,value)||value!=std::string(1800,'a'))return 9;
    std::cout<<"credential lifecycle: delete scoped secret"<<std::endl;
    if(!Kwi::nativeCredentialForService(CredentialAction::Remove,scope,label,value))return 10;
    value.clear();
    std::cout<<"credential lifecycle: verify scoped deletion"<<std::endl;
    if(Kwi::nativeCredentialForService(CredentialAction::Read,scope,label,value))return 11;
    std::cout<<"Native keychain lifecycle and separate non-pasteable account namespace passed.\n";
}
