#!/bin/sh
set -eu
root="$(cd "$(dirname "$0")/.." && pwd)"
prefix="${VK_TLS_PREFIX:?Indique le préfixe Linux commun à curl-mbedtls et Mbed TLS}"
test -f "$prefix/lib/libcurl.a"
test -f "$prefix/lib/libmbedtls.a"
work="$(mktemp -d)"
cd "$work"
trap 'rm -f "$work/check" "$work/local.key" "$work/local.crt" "$work/issuer.key" "$work/issuer.crt" "$work/leaf.ext" "$work/leaf.csr" "$work/roots.pem" "$work/ca_bundle.hpp" "$work/"*.o; rmdir "$work"' EXIT
# Le client connaît uniquement l'autorité locale. Le serveur a son propre certificat.
openssl req -x509 -nodes -newkey rsa:2048 -keyout issuer.key -out issuer.crt \
    -days 1 -subj /CN=TestCA -addext basicConstraints=critical,CA:TRUE 2>/dev/null
openssl req -new -nodes -newkey rsa:2048 -keyout local.key -out leaf.csr \
    -subj /CN=localhost 2>/dev/null
printf '%s\n' 'subjectAltName=DNS:localhost' 'basicConstraints=CA:FALSE' 'extendedKeyUsage=serverAuth' > leaf.ext
openssl x509 -req -in leaf.csr -CA issuer.crt -CAkey issuer.key -set_serial 1 \
    -days 1 -extfile leaf.ext -out local.crt
cat /etc/ssl/certs/ca-certificates.crt issuer.crt > roots.pem
python3 "$root/tools/embed_ca.py" roots.pem ca_bundle.hpp
# Activer les contrôles d'accès mémoire et d'opérations indéfinies sur PC.
flags=""
if [ "${VK_SANITIZE:-0}" = "1" ]; then
    flags="-fsanitize=address,undefined -fno-omit-frame-pointer -fno-sanitize-recover=all -no-pie"
fi
g++ $flags -std=c++17 -Wall -Wextra -pthread -I"$prefix/include" -I"$root/src" -c \
    "$root/tests/check.cpp" "$root/src/koel.cpp" "$root/src/player.cpp" "$root/src/vault.cpp" "$root/src/input.cpp" "$root/src/cover.cpp" "$root/src/language.cpp"
test_bundle() {
    g++ $flags -std=c++17 -Wall -Wextra -pthread -I"$prefix/include" -I"$work" "$root/src/tls.cpp" \
        check.o koel.o player.o vault.o input.o cover.o language.o -o check -L"$prefix/lib" \
        -lcurl -lmbedtls -lmbedx509 -lmbedcrypto -lz -lzstd -ljsoncpp \
        -lavformat -lavcodec -lswresample -lavutil -lturbojpeg -lwebp -lpng -lavif
    VK_TEST_BUNDLE="$1" python3 "$root/tests/mock.py"
}
test_bundle normal
# Les modifications suivantes portent uniquement sur les données temporaires.
sed -i '3s/^[0-9]*/0/' ca_bundle.hpp
test_bundle partial
printf '%s\n' 'static constexpr unsigned char caDer[] = {0};' \
    'static constexpr unsigned caSizes[] = {1};' > ca_bundle.hpp
test_bundle broken
