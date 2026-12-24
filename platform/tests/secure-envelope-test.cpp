// SPDX-FileCopyrightText: 2026 SnapeTech contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
#include "SecureEnvelope.h"
#include <iostream>
using namespace Kwi::Platform;
int main(){
    const std::string pass="long test passphrase not a real secret";
    const std::string text="reviewed profile payload";
    std::string one,two,out;
    if(!seal(text,pass,one)||!seal(text,pass,two)||one==two||one.find(text)!=one.npos)return 1;
    if(!unseal(one,pass,out)||out!=text)return 2;
    if(unseal(one,"incorrect test passphrase",out)||!out.empty())return 3;
    for(auto position:{std::size_t(0),std::size_t(8),std::size_t(25),std::size_t(40),one.size()-1}){
        auto copy=one;copy[position]^=1;
        if(unseal(copy,pass,out)||!out.empty())return 4;
    }
    if(unseal(one.substr(0,20),pass,out)||seal(text,"short",out)||!out.empty())return 5;
    std::cout<<"Authenticated encryption round trip, salt/nonce uniqueness, tamper and wrong-key rejection passed\n";
}
