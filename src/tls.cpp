#include "language.hpp"
#include "tls.hpp"
#include "ca_bundle.hpp"

#include <mbedtls/ssl.h>
#include <mbedtls/x509_crt.h>
#ifdef __vita__
#include <malloc.h>
#endif
#include <cstdio>
#include <cstring>
#include <iterator>

namespace {
constexpr unsigned count = std::size(caSizes);
constexpr size_t totalBytes() {
    size_t n = 0;
    for (unsigned size : caSizes) n += size;
    return n;
}
static_assert(count && totalBytes() == sizeof(caDer));

// Les octets de caDer résident dans l'exécutable jusqu'à la fin du programme.
// Partager leur analyse entre ping, liste et lecture. Aucun certificat du
// serveur n'est ajouté au magasin. Chaque tâche réseau dispose de ses propres racines.
struct TrustStore {
    mbedtls_x509_crt roots;
    unsigned loaded = 0, firstFailure = 0;
    int error = 0;

    TrustStore() {
        mbedtls_x509_crt_init(&roots);
        const unsigned char *start = caDer;
        for (unsigned i = 0; i < count; ++i) {
            int rc = mbedtls_x509_crt_parse_der_nocopy(&roots, start, caSizes[i]);
            if (rc == 0) ++loaded;
            else if (!firstFailure) {
                firstFailure = i + 1;
                error = rc;
            }
            start += caSizes[i];
        }
    }
    ~TrustStore() { mbedtls_x509_crt_free(&roots); }
    TrustStore(const TrustStore &) = delete;
    TrustStore &operator=(const TrustStore &) = delete;
};

CURLcode installRoots(CURL *, void *context, void *data) {
    auto &report = *static_cast<TlsReport *>(data);
    report.entered = true;
    // Le réseau des pages, des vignettes, du lecteur et de la reprise peut travailler en parallèle.
    static TrustStore stores[4];
    TrustStore &store=stores[report.channel];
    report.loaded = store.loaded;
    report.firstFailure = store.firstFailure;
    report.sslError = store.error;
    if (!context || !store.loaded) return CURLE_SSL_CACERT_BADFILE;
    mbedtls_ssl_conf_ca_chain(static_cast<mbedtls_ssl_config *>(context), &store.roots, nullptr);
    return CURLE_OK;
}
} // namespace

std::string configureTls(CURL *curl, TlsReport &report) {
    const auto *info = curl_version_info(CURLVERSION_NOW);
    if (!info || !info->ssl_version || std::strncmp(info->ssl_version, "mbedTLS/", 8))
        return tr("TLS incompatible. Cette version requiert curl-mbedtls.","Incompatible TLS. This version requires curl-mbedtls.");
    // Chaque transfert utilise une nouvelle connexion et son propre contexte.
    // Ne jamais réutiliser un magasin modifié par le callback.
    std::string error;
    auto set = [&](CURLoption option, auto value) {
        if (!error.empty()) return;
        CURLcode code = curl_easy_setopt(curl, option, value);
        if (code != CURLE_OK)
            error = "TLS option " + std::to_string(option) + " | curl " + std::to_string(code);
    };
    set(CURLOPT_ERRORBUFFER, report.curlError);
    set(CURLOPT_SSL_VERIFYPEER, 1L);
    set(CURLOPT_SSL_VERIFYHOST, 2L);
    set(CURLOPT_FRESH_CONNECT, 1L);
    set(CURLOPT_FORBID_REUSE, 1L);
    set(CURLOPT_SSL_SESSIONID_CACHE, 0L);
    set(CURLOPT_CAINFO, static_cast<char *>(nullptr));
    set(CURLOPT_CAPATH, static_cast<char *>(nullptr));
    set(CURLOPT_SSL_CTX_DATA, &report);
    set(CURLOPT_SSL_CTX_FUNCTION, installRoots);
    return error;
}

std::string TlsReport::describe(CURL *curl, CURLcode code, const std::string &method) const {
    std::string text = "TLS " + std::to_string(code);
    if (code == CURLE_PEER_FAILED_VERIFICATION) text = tr("Certificat refusé (60)","Certificate rejected (60)");
    if (code == CURLE_OUT_OF_MEMORY) text = tr("Allocation (27)","Out of memory (27)");
    text += " " + method + " | CA " + std::to_string(loaded) + "/" + std::to_string(count);
    // Garder uniquement le code hexadécimal. Un message curl brut peut
    // contenir un nom d'hôte ou d'autres informations personnelles.
    const char *reason = std::strstr(curlError, "-0x");
    if (reason && std::strspn(reason + 3, "0123456789ABCDEFabcdef") == 4)
        text += " | SSL " + std::string(reason + 3, 4);
    if (code == CURLE_OUT_OF_MEMORY) {
        curl_off_t handshake = 0;
        if (curl) curl_easy_getinfo(curl, CURLINFO_APPCONNECT_TIME_T, &handshake);
        text += !entered ? tr(" | avant CA"," | before CA") : handshake > 0 ? " | HTTP" : tr(" | connexion TLS"," | TLS connection");
#ifdef __vita__
        text += tr(" | tas "," | heap ") + std::to_string(mallinfo().uordblks / 1024) + tr(" Kio"," KiB");
#endif
        return text;
    }
    if (!entered) return text + tr(" | avant import"," | before import");
    if (firstFailure)
        text += " | DER #" + std::to_string(firstFailure) + " err " + std::to_string(sslError);
    if (loaded && curl) {
        long result = -1;
        curl_easy_getinfo(curl, CURLINFO_SSL_VERIFYRESULT, &result);
        if (result > 0) text += " | X509 " + std::to_string(result);
        else if (code == CURLE_PEER_FAILED_VERIFICATION) text += tr(" | vérifier date et domaine"," | check date and domain");
        else text += tr(" | connexion"," | connection");
    }
    return text;
}
