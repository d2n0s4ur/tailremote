#!/bin/bash
# Create the self-signed code signing certificate PeerSeat uses instead of an Apple Developer ID.
#
# macOS ties Screen Recording and Accessibility permissions to the signing certificate, so signing
# every build with the same one keeps those permissions across updates. Run this once, then keep the
# exported .p12 and its password safe: a lost certificate means granting the permissions again.
set -euo pipefail

name="PeerSeat Self-Signed"
p12=${1:-"$HOME/PeerSeat-signing.p12"}
keychain="$HOME/Library/Keychains/login.keychain-db"

if security find-certificate -c "$name" "$keychain" >/dev/null 2>&1; then
    echo "'$name' already exists in the login keychain; nothing to do."
    exit 0
fi
if [[ -e "$p12" ]]; then
    echo "$p12 already exists. To reuse it: security import \"$p12\" -k \"$keychain\" -T /usr/bin/codesign" >&2
    exit 1
fi

read -r -s -p "Password to protect $p12: " P12_PASSWORD; echo
read -r -s -p "Repeat password: " repeated; echo
[[ -n "$P12_PASSWORD" && "$P12_PASSWORD" == "$repeated" ]] || { echo "Passwords are empty or do not match." >&2; exit 1; }
export P12_PASSWORD

umask 077
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
cat > "$work/cert.cnf" <<EOF
[req]
distinguished_name = dn
x509_extensions = ext
prompt = no
[dn]
CN = $name
[ext]
basicConstraints = critical,CA:false
keyUsage = critical,digitalSignature
extendedKeyUsage = critical,codeSigning
EOF
# The system LibreSSL writes a .p12 that 'security import' can read; Homebrew's OpenSSL 3 may not.
/usr/bin/openssl req -x509 -newkey rsa:2048 -nodes -sha256 -days 7300 \
    -config "$work/cert.cnf" -keyout "$work/key.pem" -out "$work/cert.pem" 2>/dev/null
/usr/bin/openssl pkcs12 -export -name "$name" -inkey "$work/key.pem" -in "$work/cert.pem" \
    -out "$p12" -passout env:P12_PASSWORD

security import "$p12" -k "$keychain" -P "$P12_PASSWORD" -T /usr/bin/codesign
echo "macOS will now ask for your login password to trust the certificate for code signing only."
security add-trusted-cert -r trustRoot -p codeSign -k "$keychain" "$work/cert.pem"

cp /usr/bin/true "$work/probe"
codesign --force --sign "$name" --timestamp=none "$work/probe"
codesign --verify --strict "$work/probe"

echo "Created '$name'."
echo "Backup: $p12 (keep it and its password private; never commit them)."
echo "For GitHub releases, store 'base64 -i \"$p12\"' as the MACOS_CERT_P12 secret and the password as MACOS_CERT_PASSWORD."
