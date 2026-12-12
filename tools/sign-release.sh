#!/usr/bin/env bash
# Signs the update manifest of a draft release (docs/security/updater-design.md). Run it on
# your own computer after the release workflow made the draft and before you publish it:
#
#   tools/sign-release.sh 32.2.0 ~/keys/puyovs-update-primary.pem
#
# It downloads the draft's files into a new empty folder, checks them against SHA256SUMS and
# their build provenance (release.yml at the tag), writes update.json with the size and SHA-256
# of the Windows setup and the AppImage, signs it with your key, checks the signature, and uploads
# update.json and update.json.sig to the draft. Set PUYOVS_REPO for another repository.
set -euo pipefail

if [ $# -ne 2 ]; then
	echo "usage: $0 <version, e.g. 32.2.0> <private key>" >&2
	exit 2
fi
version=$1
key=$2
repo=${PUYOVS_REPO:-logm1lo/puyovs}
part='(0|[1-9][0-9]{0,5})'
if ! [[ $version =~ ^$part\.$part\.$part$ ]]; then
	echo "version must look like 32.2.0" >&2
	exit 2
fi
tag="v$version"
setup="PuyoVS-$version-windows-x64-setup.exe"
appimage="PuyoVS-$version-x86_64.AppImage"
here=$(cd "$(dirname -- "$0")/.." && pwd -P)

key=$(realpath -- "$key") # the script changes folder below

work=$(mktemp -d)
trap 'rm -rf -- "$work"' EXIT

# The key must be one the game trusts. (Asks for the key's passphrase.)
openssl pkey -in "$key" -pubout -out "$work/pub.pem"
pub=$(openssl pkey -pubin -in "$work/pub.pem" -outform DER | tail -c 32 | od -An -tx1 -v | tr -d ' \n')
if ! grep -q "$pub" "$here/Client/updatekeys.h"; then
	echo "this key's public key ($pub) is not in Client/updatekeys.h" >&2
	exit 1
fi
gh release download "$tag" --repo "$repo" --dir "$work" --pattern "$setup" --pattern "$appimage" --pattern SHA256SUMS
cd "$work"

for f in "$setup" "$appimage"; do
	if [ ! -f "$f" ] || [ -L "$f" ]; then
		echo "$f is missing from the release" >&2
		exit 1
	fi
	grep -E "^[0-9a-f]{64}  $(printf '%s' "$f" | sed 's/[.]/[.]/g')\$" SHA256SUMS | sha256sum --check --strict -
	gh attestation verify "$f" --repo "$repo" \
		--signer-workflow "$repo/.github/workflows/release.yml" --source-ref "refs/tags/$tag" \
		--deny-self-hosted-runners >/dev/null
	echo "$f: provenance OK"
done

entry() {
	local size sha
	size=$(stat -c %s -- "$1")
	sha=$(sha256sum -- "$1" | cut -c1-64)
	printf '{"name":"%s","size":%s,"sha256":"%s"}' "$1" "$size" "$sha"
}
expires=$(date -u -d '+180 days' +%F)
printf '{"format":1,"version":"%s","expires":"%s","files":{"windows-setup":%s,"appimage":%s}}' \
	"$version" "$expires" "$(entry "$setup")" "$(entry "$appimage")" > update.json

# Asks for the key's passphrase again.
openssl pkeyutl -sign -rawin -inkey "$key" -in update.json -out update.sig.bin
openssl pkeyutl -verify -rawin -pubin -inkey pub.pem -in update.json -sigfile update.sig.bin >/dev/null
base64 -w0 update.sig.bin > update.json.sig
echo >> update.json.sig

cat update.json; echo
gh release upload "$tag" update.json update.json.sig --repo "$repo"
echo "Signed and uploaded. Check the draft, then publish it."
