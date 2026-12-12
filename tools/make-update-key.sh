#!/usr/bin/env bash
# Makes an Ed25519 key for signing updates (docs/security/updater-design.md) and prints its
# public key for Client/updatekeys.h.
#
#   tools/make-update-key.sh ~/keys/puyovs-update-primary.pem
#   tools/make-update-key.sh /media/usb/puyovs-update-backup.pem
#
# Keep the private key off GitHub and out of this repository. Make two: a primary you sign with,
# and a backup stored somewhere else, so a lost key does not end updates.
set -euo pipefail

if [ $# -ne 1 ]; then
	echo "usage: $0 <where to write the private key>" >&2
	exit 2
fi
key=$1
if [ -e "$key" ]; then
	echo "$key already exists; not overwriting it" >&2
	exit 1
fi
dir=$(cd "$(dirname -- "$key")" && pwd -P)
if top=$(git -C "$dir" rev-parse --show-toplevel 2>/dev/null); then
	echo "$key is inside the git checkout $top; put the private key somewhere else" >&2
	exit 1
fi

umask 077
# Encrypted with a passphrase you choose (asked twice), so a copied key file alone can't sign.
openssl genpkey -algorithm ed25519 -aes-256-cbc -out "$key"
# The last 32 bytes of the DER public key are the raw Ed25519 key (asks for the passphrase).
pub=$(openssl pkey -in "$key" -pubout -outform DER | tail -c 32 | od -An -tx1 -v | tr -d ' \n')
if [ ${#pub} -ne 64 ]; then
	echo "could not read the public key" >&2
	exit 1
fi
echo "Private key: $key (only you can read it; keep the passphrase somewhere else)"
echo "Public key, for Client/updatekeys.h:"
echo "$pub"
