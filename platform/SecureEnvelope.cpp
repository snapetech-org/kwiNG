// SPDX-FileCopyrightText: 2026 SnapeTech contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
#include "SecureEnvelope.h"
#include <openssl/crypto.h>
#include <openssl/evp.h>
#include <openssl/rand.h>
#include <array>
#include <memory>
namespace Kwi::Platform {
namespace {
constexpr std::string_view Magic="KWISYNC1";
constexpr int Salt=16,Nonce=12,Tag=16,Header=8+Salt+Nonce;
constexpr int Rounds=600000;
struct Key {
    std::array<unsigned char,32> bytes{};
    ~Key(){OPENSSL_cleanse(bytes.data(),bytes.size());}
};
using Context=std::unique_ptr<EVP_CIPHER_CTX,decltype(&EVP_CIPHER_CTX_free)>;
const unsigned char *data(std::string_view s){return reinterpret_cast<const unsigned char*>(s.data());}
unsigned char *data(std::string &s){return reinterpret_cast<unsigned char*>(s.data());}
bool derive(std::string_view pass,std::string_view salt,Key &key){
    return pass.size()>=12&&pass.size()<=1024&&salt.size()==Salt
        && PKCS5_PBKDF2_HMAC(pass.data(),static_cast<int>(pass.size()),data(salt),Salt,Rounds,EVP_sha256(),32,key.bytes.data())==1;
}
void wipe(std::string &s){if(!s.empty()) OPENSSL_cleanse(s.data(),s.size());s.clear();}
}
bool seal(std::string_view plain,std::string_view pass,std::string &out){
    wipe(out);
    if(plain.empty()||plain.size()>MaxEnvelopePlaintext||pass.size()<12||pass.size()>1024)return false;
    std::string header(Magic);header.resize(Header,'\0');
    if(RAND_bytes(data(header)+Magic.size(),Salt+Nonce)!=1)return false;
    Key key;
    if(!derive(pass,std::string_view(header).substr(8,Salt),key))return false;
    Context ctx(EVP_CIPHER_CTX_new(),EVP_CIPHER_CTX_free);
    if(!ctx)return false;
    std::string cipher(plain.size()+Tag,'\0');
    int count{},written{};
    if(EVP_EncryptInit_ex(ctx.get(),EVP_aes_256_gcm(),nullptr,key.bytes.data(),data(header)+8+Salt)!=1
        || EVP_EncryptUpdate(ctx.get(),nullptr,&count,data(header),Header)!=1
        || EVP_EncryptUpdate(ctx.get(),data(cipher),&written,data(plain),static_cast<int>(plain.size()))!=1
        || EVP_EncryptFinal_ex(ctx.get(),data(cipher)+written,&count)!=1
        || written+count!=static_cast<int>(plain.size())
        || EVP_CIPHER_CTX_ctrl(ctx.get(),EVP_CTRL_GCM_GET_TAG,Tag,data(cipher)+plain.size())!=1)return false;
    out=header+cipher;return true;
}
bool unseal(std::string_view encrypted,std::string_view pass,std::string &out){
    wipe(out);
    if(encrypted.size()<=EnvelopeOverhead||encrypted.size()>MaxEnvelopePlaintext+EnvelopeOverhead
        ||!encrypted.starts_with(Magic)||pass.size()<12||pass.size()>1024)return false;
    Key key;
    if(!derive(pass,encrypted.substr(8,Salt),key))return false;
    Context ctx(EVP_CIPHER_CTX_new(),EVP_CIPHER_CTX_free);
    if(!ctx)return false;
    const auto len=encrypted.size()-EnvelopeOverhead;
    std::string plain(len+Tag,'\0');
    int count{},written{};
    if(EVP_DecryptInit_ex(ctx.get(),EVP_aes_256_gcm(),nullptr,key.bytes.data(),data(encrypted)+8+Salt)!=1
        || EVP_DecryptUpdate(ctx.get(),nullptr,&count,data(encrypted),Header)!=1
        || EVP_DecryptUpdate(ctx.get(),data(plain),&written,data(encrypted)+Header,static_cast<int>(len))!=1
        || EVP_CIPHER_CTX_ctrl(ctx.get(),EVP_CTRL_GCM_SET_TAG,Tag,const_cast<unsigned char*>(data(encrypted)+Header+len))!=1
        || EVP_DecryptFinal_ex(ctx.get(),data(plain)+written,&count)!=1
        || written+count!=static_cast<int>(len)) {wipe(plain);return false;}
    plain.resize(len);out=std::move(plain);return true;
}
}
