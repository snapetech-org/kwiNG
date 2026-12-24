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
    if(!nativeCredential(CredentialAction::Store,label,value)){std::cerr<<"Native store failed\n";return 1;}
    value.clear();
    if(!nativeCredential(CredentialAction::Read,label,value)||value!="test-only-secret-one"){std::cerr<<"Native read failed\n";return 2;}
    value="test-only-replacement";
    if(!nativeCredential(CredentialAction::Store,label,value)){std::cerr<<"Native replacement failed\n";return 3;}
    value.clear();
    if(!nativeCredential(CredentialAction::Read,label,value)||value!="test-only-replacement"){std::cerr<<"Replacement read failed\n";return 4;}
    if(!nativeCredential(CredentialAction::Remove,label,value)){std::cerr<<"Native deletion failed\n";return 5;}
    value.clear();
    if(nativeCredential(CredentialAction::Read,label,value)){std::cerr<<"Deleted credential still accessible\n";return 6;}
    std::cout<<"Native keychain create, read, replace, delete and absent lookup passed.\n";
}
