#include "language.hpp"
#include "vault.hpp"
#include <mbedtls/gcm.h>
#include <mbedtls/base64.h>
#include <mbedtls/hkdf.h>
#include <mbedtls/platform_util.h>
#include <jsoncpp/json/json.h>
#include <algorithm>
#include <array>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <memory>
#ifdef __vita__
#include <psp2/kernel/rng.h>
#include <psp2/kernel/openpsid.h>
#else
#include <sys/random.h>
#endif

namespace vault {
namespace {
// Le fichier ne contient ni clé AES, ni identifiant de la console, ni mot de passe.
// VK02 | emplacement du complément local | sel de 16 octets | nonce de 12 octets
// | contenu chiffré | tag de 16 octets. L'en-tête entier est authentifié.
constexpr size_t header = 33, tag = 16, maximum = 4096;
const char *invalid() { return tr("Connexion illisible sur cette Vita. Reconnecte-toi.","Cannot read this account on this Vita. Sign in again."); }
const char *failure() { return tr("Sauvegarde chiffrée impossible. Vérifie le stockage.","Cannot save encrypted settings. Check storage."); }
const char *unavailable() { return tr("Chiffrement local indisponible. Connexion non enregistrée.","Local encryption unavailable. Account not saved."); }
using Byte = unsigned char;
using Bytes = std::vector<Byte>;

bool randomBytes(Byte *data, size_t count) {
#ifdef __vita__
    return sceKernelGetRandomNumber(data, count) == 0;
#else
    return getrandom(data, count, 0) == static_cast<ssize_t>(count);
#endif
}

bool exists(const std::string &path) {
    return std::ifstream(path,std::ios::binary).good();
}

std::string readFile(const std::string &path, size_t limit) {
    std::ifstream file(path,std::ios::binary);
    if (!file) return {};
    std::string bytes(limit+1,'\0');
    file.read(bytes.data(),bytes.size());
    if (file.bad() || size_t(file.gcount())>limit) return {};
    bytes.resize(file.gcount());
    return bytes;
}

bool writeFile(const std::string &name, const std::string &bytes) {
    std::ofstream file(name,std::ios::binary|std::ios::trunc);
    if (!file) return false;
    file.write(bytes.data(),bytes.size());
    file.close();
    return file && readFile(name,bytes.size())==bytes;
}

bool consoleIdentity(Byte *dest) {
#ifdef __vita__
    SceKernelOpenPsId id{};
    if (sceKernelGetOpenPsId(&id) != 0) return false;
    std::memcpy(dest,id.id,16);
    mbedtls_platform_zeroize(&id,sizeof id);
    return std::any_of(dest,dest+16,[](Byte v) { return v!=0; });
#else
    return testDevice(dest,16);
#endif
}

// Le complément d’installation est indépendant de l’identifiant matériel.
// Préférer la sauvegarde de l’application. Certains environnements homebrew
// n’autorisent pas l’écriture ordinaire dans savedata0.
bool installation(const std::string &path, Byte &location, bool create, Byte *out) {
    for (Byte slot : {1,2}) {
        if (!create && location!=slot) continue;
#ifdef __vita__
        auto name = slot==1 ? std::string("savedata0:/vitakoel.install") : path+".install";
#else
        auto name = path+".install";
#endif
        std::string material = readFile(name,32);
        if (material.empty() && create && !exists(name)) {
            material.resize(32);
            if (!randomBytes(reinterpret_cast<Byte *>(material.data()),32) || !writeFile(name,material)) {
                wipe(material);
                continue;
            }
        }
        if (material.size()!=32) { wipe(material); continue; }
        std::memcpy(out,material.data(),32);
        wipe(material);
        location=slot;
        return true;
    }
    return false;
}

struct Cipher {
    mbedtls_gcm_context ctx;
    Cipher() { mbedtls_gcm_init(&ctx); }
    ~Cipher() { mbedtls_gcm_free(&ctx); }
    Cipher(const Cipher&) = delete;
    Cipher& operator=(const Cipher&) = delete;

    bool init(const std::string &path, Bytes &data, bool create) {
        Byte source[48]{}, key[32]{};
        static constexpr Byte info[]="VitaKoel VKEL00001 config v2";
        const auto *md = mbedtls_md_info_from_type(MBEDTLS_MD_SHA256);
        bool ok = md && consoleIdentity(source) && installation(path,data[4],create,source+16)
            && !mbedtls_hkdf(md,data.data()+5,16,source,sizeof source,info,sizeof info-1,key,sizeof key)
            && !mbedtls_gcm_setkey(&ctx,MBEDTLS_CIPHER_ID_AES,key,256);
        mbedtls_platform_zeroize(source,sizeof source);
        mbedtls_platform_zeroize(key,sizeof key);
        return ok;
    }
};

std::string envelope(const Bytes &data) {
    std::string encoded(4*((data.size()+2)/3)+1,'\0');
    size_t n=0;
    if (mbedtls_base64_encode(reinterpret_cast<Byte *>(encoded.data()),encoded.size(),&n,data.data(),data.size()))
        return {};
    encoded.resize(n);
    return "{\"format\":\"VK02\",\"sealed\":\""+encoded+"\"}\n";
}

Bytes unpack(const std::string &text) {
    Json::Value obj;
    Json::CharReaderBuilder options;
    options["stackLimit"]=8;
    options["rejectDupKeys"]=true;
    options["failIfExtra"]=true;
    std::unique_ptr<Json::CharReader> parser(options.newCharReader());
    if (!parser->parse(text.data(),text.data()+text.size(),&obj,nullptr) ||
        !obj.isObject() || obj.size()!=2 || !obj["format"].isString() ||
        obj["format"].asString()!="VK02" || !obj["sealed"].isString()) return {};
    auto encoded=obj["sealed"].asString();
    Bytes data(maximum);
    size_t n=0;
    if (mbedtls_base64_decode(data.data(),data.size(),&n,
        reinterpret_cast<const Byte *>(encoded.data()),encoded.size()) || n<=header+tag ||
        std::memcmp(data.data(),"VK02",4)!=0) return {};
    data.resize(n);
    return data;
}

bool unseal(Cipher &cipher, const Bytes &data, Config &out) {
    const auto *p = data.data();
    const auto n = data.size()-header-tag;
    std::string plain(n,'\0');
    int rc=mbedtls_gcm_auth_decrypt(&cipher.ctx,n,p+21,12,p,header,p+header+n,tag,
                                   p+header,reinterpret_cast<Byte *>(plain.data()));
    const auto a=plain.find('\n');
    const auto b=a==std::string::npos ? a : plain.find('\n',a+1);
    if (rc || b==std::string::npos) { wipe(plain); return false; }
    Config account{plain.substr(0,a),plain.substr(a+1,b-a-1),plain.substr(b+1)};
    wipe(plain);
    if (!normalizeServer(account.server).empty() || account.apiKey.empty() ||
        account.apiKey.size()>1024 || account.token.size()>1024) return false;
    out=std::move(account);
    return true;
}

std::string cleanPrevious(const std::string &path) {
    for (const auto &file : {path+".bak",path+".tmp",path+".new"}) {
        if (exists(file) && std::remove(file.c_str())!=0)
            return tr("Ancienne copie présente. Vérifie le dossier VitaKoel.","Old copy found. Check the VitaKoel folder.");
    }
    return {};
}
} // namespace

void wipe(std::string &secret) {
    if (!secret.empty()) mbedtls_platform_zeroize(secret.data(),secret.size());
    secret.clear();
}

bool stored(const std::string &path) {
    return exists(path) || exists(path+".bak");
}

std::string seal(const std::string &path, const Config &account) {
    auto server=account.server;
    if (!normalizeServer(server).empty() || server!=account.server || account.apiKey.empty() ||
        account.apiKey.size()>1024 || account.token.size()>1024 ||
        account.apiKey.find('\n')!=std::string::npos || account.token.find('\n')!=std::string::npos) return failure();
    const auto n=server.size()+2+account.apiKey.size()+account.token.size();
    Bytes data(header+n+tag);
    Byte *p=data.data();
    std::memcpy(p,"VK02",4);
    Cipher cipher;
    if (!randomBytes(p+5,28) || !cipher.init(path,data,true)) return unavailable();
    std::string plain;
    plain.reserve(n);
    plain.append(server).append("\n").append(account.apiKey).append("\n").append(account.token);
    int rc=mbedtls_gcm_crypt_and_tag(&cipher.ctx,MBEDTLS_GCM_ENCRYPT,n,p+21,12,p,header,
            reinterpret_cast<const Byte *>(plain.data()),p+header,tag,p+header+n);
    wipe(plain);
    if (rc) return failure();

    const auto tmp=path+".new", bak=path+".bak";
    auto encoded=envelope(data);
    if (encoded.empty() || !writeFile(tmp,encoded)) return failure();
    auto saved=unpack(readFile(tmp,8192));
    Cipher checkCipher;
    Config check;
    if (saved!=data || !checkCipher.init(path,saved,false) || !unseal(checkCipher,saved,check) ||
        check.server!=server || check.apiKey!=account.apiKey || check.token!=account.token) {
        std::remove(tmp.c_str());
        return failure();
    }
    wipe(check.apiKey); wipe(check.token);
    // Vita peut refuser le renommage si le nom existe déjà.
    bool replacing=exists(path);
    if (replacing) {
        if (exists(bak) && std::remove(bak.c_str())!=0) return failure();
        if (std::rename(path.c_str(),bak.c_str())!=0) return failure();
    }
    if (std::rename(tmp.c_str(),path.c_str())!=0) {
        if (replacing) std::rename(bak.c_str(),path.c_str());
        return failure();
    }
    return cleanPrevious(path);
}

std::string open(const std::string &path, Config &out) {
    const bool backup=!exists(path);
    const auto source=backup ? path+".bak" : path;
    if (!exists(source)) return tr("Aucune connexion enregistrée.","No saved account.");
    auto text=readFile(source,8192);
    auto data=unpack(text);
    wipe(text);
    Config account;
    if (data.empty()) {
        // La 0.5 ne contient que server et apiKey. La 0.6 reste dans config.vkc.
        if (!readLegacyConfig(source.c_str(),account).empty()) return invalid();
        auto error=seal(path,account);
        if (!error.empty()) return tr("Migration impossible. L’ancien JSON reste en clair.","Migration failed. The old JSON file remains unencrypted.");
    } else {
        Cipher cipher;
        if (!cipher.init(path,data,false) || !unseal(cipher,data,account)) return invalid();
        if (backup && std::rename(source.c_str(),path.c_str())!=0) return failure();
        auto error=cleanPrevious(path);
        if (!error.empty()) return error;
    }
    out=std::move(account);
    return {};
}
} // namespace vault
