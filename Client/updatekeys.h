#pragma once

// Ed25519 public keys allowed to sign update.json, as 64 hex digits each, separated by spaces.
// tools/make-update-key.sh prints one; the maintainer keeps a primary and a backup key, both
// offline. Public keys are not secret.
//
// Empty: this build never installs an update and only shows the "new version" notice.
inline constexpr char kUpdatePublicKeys[] = "";
