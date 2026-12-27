$ErrorActionPreference = 'Stop'
$out = Join-Path $PSScriptRoot 'build'
New-Item -ItemType Directory -Force -Path $out | Out-Null
# La variante de curl fournie par défaut dans l'image utilise OpenSSL.
# Mettre l'autre paquet en cache sans remplacer de bibliothèque du SDK.
$pkg = 'curl-mbedtls-8.24.0-1-vita.pkg.tar.xz'
if (-not (Test-Path -LiteralPath (Join-Path $out $pkg) -PathType Leaf)) {
    docker run --rm --mount "type=bind,source=$out,target=/out" `
        vitasdk/vitasdk:2026.08 sh -ec `
        'vdpm pacman -Sddw --noconfirm curl-mbedtls && cp "$VITASDK/var/cache/pacman/pkg/$1" /out/' sh $pkg
    if ($LASTEXITCODE -ne 0) { throw 'Téléchargement de curl-mbedtls impossible.' }
}
# Compilation hors ligne. CMake contrôle le paquet avant extraction.
docker run --rm --network none `
    --mount "type=bind,source=$PSScriptRoot,target=/workspace,readonly" `
    --mount "type=bind,source=$out,target=/out" `
    -w /workspace vitasdk/vitasdk:2026.08 `
    sh -ec 'cmake -S . -B /tmp/vk && cmake --build /tmp/vk -j 4 && cp /tmp/vk/VitaKoel.vpk /out/'
if ($LASTEXITCODE -ne 0) { throw 'Compilation impossible. Vérifie que Docker Desktop fonctionne en mode Linux et lis la première erreur ci-dessus.' }
Write-Host "VPK prêt dans $out\VitaKoel.vpk"
