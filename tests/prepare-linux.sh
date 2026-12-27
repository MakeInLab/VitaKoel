#!/bin/sh
# Construit les versions Linux des deux bibliothèques réseau pour les tests.
# Aucun fichier n'est installé dans /usr ou dans le SDK de la console.
set -eu
prefix="${VK_TLS_PREFIX:?Choisis un dossier pour les bibliothèques de test}"
mkdir -p "$prefix"
prefix="$(cd "$prefix" && pwd)"
work="$(mktemp -d "$prefix/sources.XXXXXX")"
cd "$work"
curl -fLsS https://github.com/Mbed-TLS/mbedtls/releases/download/mbedtls-3.6.5/mbedtls-3.6.5.tar.bz2 -o mbed.tar.bz2
curl -fLsS https://github.com/curl/curl/releases/download/curl-8_24_0/curl-8.24.0.tar.xz -o curl.tar.xz
# Empreintes du dépôt vitasdk/packages, recettes mbedtls et curl-mbedtls.
echo "4a11f1777bb95bf4ad96721cac945a26e04bf19f57d905f241fe77ebeddf46d8  mbed.tar.bz2" | sha256sum -c -
echo "fc2186817a3966cc99567da5d7284bcd5ed0538d654a634f666ebeeeebe4b174  curl.tar.xz" | sha256sum -c -
tar xf mbed.tar.bz2
tar xf curl.tar.xz
cd mbedtls-3.6.5
python3 scripts/config.py set MBEDTLS_THREADING_C
python3 scripts/config.py set MBEDTLS_THREADING_PTHREAD
cmake -S . -B ../mb -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX="$prefix" \
    -DENABLE_PROGRAMS=OFF -DENABLE_TESTING=OFF -DMBEDTLS_FATAL_WARNINGS=OFF
cmake --build ../mb -j4 --target install
cd "$work"
cmake -S curl-8.24.0 -B cl -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_PREFIX_PATH="$prefix" -DCMAKE_INSTALL_PREFIX="$prefix" \
    -DBUILD_CURL_EXE=OFF -DBUILD_SHARED_LIBS=OFF -DBUILD_TESTING=OFF \
    -DENABLE_IPV6=OFF -DCURL_DISABLE_SOCKETPAIR=ON -DENABLE_THREADED_RESOLVER=OFF \
    -DBUILD_LIBCURL_DOCS=OFF -DBUILD_MISC_DOCS=OFF -DENABLE_CURL_MANUAL=OFF \
    -DCURL_USE_LIBPSL=OFF -DCURL_USE_MBEDTLS=ON -DCURL_USE_OPENSSL=OFF \
    -DUSE_NGHTTP2=OFF -DCURL_BROTLI=OFF -DUSE_LIBIDN2=OFF -DCURL_USE_LIBSSH2=OFF \
    -DCURL_DISABLE_LDAP=ON -DCURL_DISABLE_LDAPS=ON -DCURL_USE_GSSAPI=OFF
cmake --build cl -j4 --target install
