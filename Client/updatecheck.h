#pragma once

#include <QByteArray>
#include <QDate>
#include <QList>
#include <QProcessEnvironment>
#include <QString>

#include <optional>

// The checks behind self-updates (docs/security/updater-design.md). Kept free of networking and
// UI so each one is tested on its own (Tests/test_updater.cpp).
//
// A release that can update itself carries update.json and update.json.sig, made and signed by
// tools/sign-release.sh on the maintainer's computer: the key is never in CI. The client trusts
// a file only when the manifest's Ed25519 signature checks out against a key compiled into the
// game, the manifest is for a newer version that has not expired, and the downloaded file has
// the size and SHA-256 the manifest gives.
namespace update {

// Which file of the manifest this install uses, or none (notice only).
enum class InstallKind {
	None, // Windows zip, Flatpak, distro packages, anything we can't safely replace
	AppImage,
	WindowsSetup,
};

struct ManifestFile {
	QString name;
	qint64 size = 0;
	QByteArray sha256; // 32 raw bytes
};

struct Manifest {
	QString version; // "32.2.0"
	QDate expires;
	ManifestFile windowsSetup;
	ManifestFile appImage;
};

constexpr qint64 kMaxManifestSize = 16 * 1024;
constexpr qint64 kMaxSignatureSize = 1024;
constexpr qint64 kMaxFileSize = 512LL * 1024 * 1024;

// The file names a release uses for a version (release.yml).
QString windowsSetupName(const QString& version);
QString appImageName(const QString& version);

// Strict parse of update.json: format 1, a plain a.b.c version, an ISO expiry date, and both
// files with their expected names, a size of 1 byte to kMaxFileSize, and a 64-digit hex SHA-256.
// Anything else, extra fields included, is refused.
std::optional<Manifest> parseManifest(const QByteArray& json);

// The public keys compiled in (updatekeys.h), each 32 raw bytes. Empty means this build never
// installs updates.
QList<QByteArray> trustedKeys();

// Parses keys written as 64 hex digits, separated by spaces or commas. Returns an empty list if
// any of them is malformed.
QList<QByteArray> parseKeys(const char* hexList);

// True when sigBase64 (update.json.sig: base64 of the 64-byte Ed25519 signature, optionally
// followed by a newline) is a valid signature of exactly `manifest` by one of `keys`.
bool verifySignature(const QByteArray& manifest, const QByteArray& sigBase64, const QList<QByteArray>& keys);

// A signed manifest is installed only for the release that was announced, when it is newer than
// this build and not older than the newest version this install has seen signed (so an old
// signed manifest can't roll an install back), and while it has not expired.
bool acceptUpdate(const Manifest& manifest, const QString& releaseTag, const QString& current, const QString& highestSeen,
	const QDate& today);

// The whole decision on a fetched update.json, in the order the updater must apply it: the
// signature over the exact bytes first, then the strict parse, then acceptUpdate. Returns the
// manifest only when all three pass.
std::optional<Manifest> checkManifest(const QByteArray& json, const QByteArray& sigBase64, const QList<QByteArray>& keys,
	const QString& releaseTag, const QString& current, const QString& highestSeen, const QDate& today);

// The highest-seen version to store once a manifest for `accepted` passed checkManifest.
QString raisedHighestSeen(const QString& highestSeen, const QString& accepted);

// True when the file has exactly `size` bytes and that SHA-256.
bool verifyFile(const QString& path, qint64 size, const QByteArray& sha256);

// What the running copy is, from facts gathered by currentInstallFacts().
struct InstallFacts {
	bool isWindows = false;
	bool isFlatpak = false;
	// AppImage: $APPIMAGE and $APPDIR, and where the executable runs from.
	QString appImage;
	QString appDir;
	QString exeDir;
	bool appImageIsPlainFile = false; // a regular file, not a symlink
	bool appImageWritable = false; // the file and its folder are writable by this user
	// Windows installer: unins000.exe next to the exe, and the per-user Programs folder.
	bool hasUninstaller = false;
	QString localPrograms; // %LOCALAPPDATA%\Programs
};

InstallKind installKind(const InstallFacts& facts);
InstallFacts currentInstallFacts();

// Puts `downloaded` in the place of `current` (both in the same folder): current is kept as
// current + ".old" (a hard link) until the new version has started once (removeOldAppImage),
// then the download is renamed over current in one step, so a file is at `current` at every
// moment. Returns false when nothing changed.
bool swapAppImage(const QString& current, const QString& downloaded);
void removeOldAppImage(const QString& current);

// The environment for starting the new AppImage: the AppImage's own variables are dropped, and
// path lists lose the entries inside the old mount (appDir), which is gone once this copy quits
// and could then be created by another user.
QProcessEnvironment restartEnvironment(const QProcessEnvironment& env, const QString& appDir);

}
