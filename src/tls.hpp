#pragma once

#include <curl/curl.h>
#include <string>

// Un rapport par requête. Seul describe() produit du texte destiné à l'écran.
struct TlsReport {
    unsigned channel = 0;
    bool entered = false;
    unsigned loaded = 0, firstFailure = 0;
    int sslError = 0;
    char curlError[CURL_ERROR_SIZE]{};

    std::string describe(CURL *curl, CURLcode code, const std::string &method) const;
};

// Le rapport doit rester valide jusqu'à la destruction de la poignée libcurl.
std::string configureTls(CURL *curl, TlsReport &report);
