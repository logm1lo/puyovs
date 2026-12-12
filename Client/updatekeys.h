#pragma once

// Ed25519 public keys allowed to sign update.json, as 64 hex digits each, separated by spaces.
// tools/make-update-key.sh prints one; the maintainer keeps a primary and a backup key, both
// offline. Public keys are not secret.
//
// Empty: this build never installs an update and only shows the "new version" notice.
//
// Primary (signs releases), made 2026-12-12; backup (kept on separate storage), made 2026-12-12.
inline constexpr char kUpdatePublicKeys[] = "c3dd67afbec7e536daaa8d62d2413abb293b305a4a672025aea25270e744edd1 "
											"d7cdb9e24897778a8cbfea85cf35048be7799de20892208752a87fbfb2a16a4e";
