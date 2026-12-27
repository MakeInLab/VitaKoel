"""Vérifie les certificats et prépare chaque racine DER pour Mbed TLS sur Vita."""
from pathlib import Path
import re
import ssl
import sys


source, dest = map(Path, sys.argv[1:])
pem = source.read_text(encoding="ascii")
certs = re.findall(r"-----BEGIN CERTIFICATE-----\n[A-Za-z0-9+/=\n]+-----END CERTIFICATE-----", pem)
if not certs or len(certs) != pem.count("-----BEGIN") or "PRIVATE KEY" in pem:
    raise SystemExit("Le fichier doit contenir uniquement des certificats PEM publics.")

# La Vita n'aura à interpréter ni le texte PEM ni les séparateurs entre certificats.
context = ssl.SSLContext(ssl.PROTOCOL_TLS_CLIENT)
roots = []
for cert in certs:
    der = ssl.PEM_cert_to_DER_cert(cert)
    context.load_verify_locations(cadata=der)
    if der not in roots:
        roots.append(der)
bundle = b"".join(roots)
dest.write_text(
    "#pragma once\nstatic constexpr unsigned char caDer[] = {\n"
    + "\n".join(",".join(map(str, bundle[i:i + 24])) + "," for i in range(0, len(bundle), 24))
    + "\n};\nstatic constexpr unsigned caSizes[] = {"
    + ", ".join(str(len(root)) for root in roots)
    + "};\n",
    encoding="ascii",
)
print(f"VitaKoel : {len(roots)} certificats DER intégrés ({len(bundle)} octets)")
