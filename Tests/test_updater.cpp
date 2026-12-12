// The checks behind self-updates (Client/updatecheck.h). Each case below guards one check: with
// the check removed, at least one CHECK fails.

#include "../Client/updatecheck.h"
#include "../Client/updatekeys.h"
#include "check.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QProcessEnvironment>
#include <QTemporaryDir>

#include <openssl/evp.h>

#include <memory>

namespace {

struct KeyPair {
	std::unique_ptr<EVP_PKEY, decltype(&EVP_PKEY_free)> key { nullptr, &EVP_PKEY_free };
	QByteArray publicKey; // 32 raw bytes
};

KeyPair makeKey()
{
	KeyPair pair;
	std::unique_ptr<EVP_PKEY_CTX, decltype(&EVP_PKEY_CTX_free)> ctx(EVP_PKEY_CTX_new_id(EVP_PKEY_ED25519, nullptr), &EVP_PKEY_CTX_free);
	EVP_PKEY* raw = nullptr;
	if (!ctx || EVP_PKEY_keygen_init(ctx.get()) != 1 || EVP_PKEY_keygen(ctx.get(), &raw) != 1)
		std::abort();
	pair.key.reset(raw);
	size_t length = 32;
	pair.publicKey.resize(32);
	if (EVP_PKEY_get_raw_public_key(raw, reinterpret_cast<unsigned char*>(pair.publicKey.data()), &length) != 1 || length != 32)
		std::abort();
	return pair;
}

QByteArray sign(const KeyPair& pair, const QByteArray& message)
{
	std::unique_ptr<EVP_MD_CTX, decltype(&EVP_MD_CTX_free)> ctx(EVP_MD_CTX_new(), &EVP_MD_CTX_free);
	QByteArray sig(64, '\0');
	size_t length = 64;
	if (!ctx || EVP_DigestSignInit(ctx.get(), nullptr, nullptr, nullptr, pair.key.get()) != 1
		|| EVP_DigestSign(ctx.get(), reinterpret_cast<unsigned char*>(sig.data()), &length,
			   reinterpret_cast<const unsigned char*>(message.constData()), size_t(message.size()))
			!= 1)
		std::abort();
	return sig.toBase64() + "\n";
}

void write(const QString& path, const QByteArray& data)
{
	QFile f(path);
	if (!f.open(QIODevice::WriteOnly) || f.write(data) != data.size())
		std::abort();
}

QByteArray read(const QString& path)
{
	QFile f(path);
	return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
}

const QByteArray kHashA = QByteArray(64, 'a');
const QByteArray kHashB = QByteArray(64, 'b');

QByteArray manifestJson(const QByteArray& version = "32.2.0", const QByteArray& expires = "2027-06-01",
	const QByteArray& setupName = {}, const QByteArray& size = "1000", const QByteArray& sha = kHashA,
	const QByteArray& extra = {})
{
	const QByteArray setup = setupName.isEmpty() ? "PuyoVS-" + version + "-windows-x64-setup.exe" : setupName;
	return "{\"format\":1,\"version\":\"" + version + "\",\"expires\":\"" + expires + "\"," + extra
		+ "\"files\":{\"windows-setup\":{\"name\":\"" + setup + "\",\"size\":" + size + ",\"sha256\":\"" + sha
		+ "\"},\"appimage\":{\"name\":\"PuyoVS-" + version + "-x86_64.AppImage\",\"size\":2000,\"sha256\":\"" + kHashB + "\"}}}";
}

}

int main(int argc, char** argv)
{
	QCoreApplication app(argc, argv);
	using namespace update;

	// Manifest parsing.
	{
		const auto m = parseManifest(manifestJson());
		CHECK(m.has_value());
		if (m) {
			CHECK(m->version == "32.2.0");
			CHECK(m->expires == QDate(2027, 6, 1));
			CHECK(m->windowsSetup.name == "PuyoVS-32.2.0-windows-x64-setup.exe");
			CHECK(m->windowsSetup.size == 1000);
			CHECK(m->windowsSetup.sha256 == QByteArray::fromHex(kHashA));
			CHECK(m->appImage.size == 2000);
		}
		CHECK(!parseManifest(manifestJson("32.2")));
		CHECK(!parseManifest(manifestJson("32.02.0")));
		CHECK(!parseManifest(manifestJson("32.2.0-rc1")));
		CHECK(!parseManifest(manifestJson("32.2.0", "2027-6-1")));
		CHECK(!parseManifest(manifestJson("32.2.0", "2027-02-30")));
		// File names must be the ones this version's release uses: no path, no other file.
		CHECK(!parseManifest(manifestJson("32.2.0", "2027-06-01", "../PuyoVS-32.2.0-windows-x64-setup.exe")));
		CHECK(!parseManifest(manifestJson("32.2.0", "2027-06-01", "PuyoVS-32.1.0-windows-x64-setup.exe")));
		CHECK(!parseManifest(manifestJson("32.2.0", "2027-06-01", "evil.exe")));
		CHECK(!parseManifest(manifestJson("32.2.0", "2027-06-01", {}, "0")));
		CHECK(!parseManifest(manifestJson("32.2.0", "2027-06-01", {}, "-5")));
		CHECK(!parseManifest(manifestJson("32.2.0", "2027-06-01", {}, "1.5")));
		CHECK(!parseManifest(manifestJson("32.2.0", "2027-06-01", {}, "999999999999")));
		CHECK(!parseManifest(manifestJson("32.2.0", "2027-06-01", {}, "\"1000\"")));
		CHECK(!parseManifest(manifestJson("32.2.0", "2027-06-01", {}, "1000", QByteArray(63, 'a'))));
		CHECK(!parseManifest(manifestJson("32.2.0", "2027-06-01", {}, "1000", QByteArray(64, 'A'))));
		CHECK(!parseManifest(manifestJson("32.2.0", "2027-06-01", {}, "1000", QByteArray(64, 'g'))));
		CHECK(!parseManifest(manifestJson("32.2.0", "2027-06-01", {}, "1000", kHashA, "\"url\":\"https://x\",")));
		QByteArray format2 = manifestJson();
		format2.replace("\"format\":1", "\"format\":2");
		CHECK(!parseManifest(format2));
		CHECK(!parseManifest("[]"));
		CHECK(!parseManifest(""));
		CHECK(!parseManifest(manifestJson() + QByteArray(kMaxManifestSize, ' ')));
	}

	// Keys.
	{
		CHECK(parseKeys("").isEmpty());
		CHECK(parseKeys(QByteArray(64, 'a').constData()).size() == 1);
		CHECK(parseKeys((QByteArray(64, 'a') + " , " + QByteArray(64, 'B')).constData()).size() == 2);
		CHECK(parseKeys(QByteArray(63, 'a').constData()).isEmpty());
		CHECK(parseKeys((QByteArray(64, 'a') + " zz").constData()).isEmpty());
		// The committed key list must parse (an empty one means updates are off in this build).
		const QList<QByteArray> compiled = trustedKeys();
		for (const QByteArray& key : compiled)
			CHECK(key.size() == 32);
		// A typo in updatekeys.h would turn updates off silently: a non-empty list must parse.
		CHECK(compiled.isEmpty() == QByteArray(kUpdatePublicKeys).trimmed().isEmpty());
		CHECK(compiled.size() == QByteArray(kUpdatePublicKeys).simplified().count(' ') + (compiled.isEmpty() ? 0 : 1));
	}

	// Signatures.
	{
		const KeyPair primary = makeKey();
		const KeyPair backup = makeKey();
		const KeyPair stranger = makeKey();
		const QByteArray manifest = manifestJson();
		const QByteArray sig = sign(primary, manifest);
		CHECK(verifySignature(manifest, sig, { primary.publicKey }));
		CHECK(verifySignature(manifest, sig, { backup.publicKey, primary.publicKey }));
		CHECK(verifySignature(manifest, sign(backup, manifest), { primary.publicKey, backup.publicKey }));
		CHECK(!verifySignature(manifest, sig, { backup.publicKey }));
		CHECK(!verifySignature(manifest, sign(stranger, manifest), { primary.publicKey, backup.publicKey }));
		CHECK(!verifySignature(manifest, sig, {}));
		QByteArray changed = manifest;
		changed[changed.size() / 2] = changed[changed.size() / 2] == 'x' ? 'y' : 'x';
		CHECK(!verifySignature(changed, sig, { primary.publicKey }));
		CHECK(!verifySignature(manifest + " ", sig, { primary.publicKey }));
		CHECK(!verifySignature(manifest, "not base64!!", { primary.publicKey }));
		CHECK(!verifySignature(manifest, QByteArray(64, 'A'), { primary.publicKey }));
		CHECK(!verifySignature(manifest, QByteArray(kMaxSignatureSize + 1, 'A'), { primary.publicKey }));
		CHECK(!verifySignature(manifest, sig, { QByteArray(31, 'k') }));
	}

	// Which updates are accepted.
	{
		const Manifest m = *parseManifest(manifestJson());
		const QDate today(2026, 12, 12);
		CHECK(acceptUpdate(m, "v32.2.0", "32.1.1", {}, today));
		CHECK(acceptUpdate(m, "v32.2.0", "32.1.1", "32.2.0", today));
		CHECK(!acceptUpdate(m, "v32.3.0", "32.1.1", {}, today)); // not the release announced
		CHECK(!acceptUpdate(m, "32.2.0", "32.1.1", {}, today));
		CHECK(!acceptUpdate(m, "v32.2.0", "32.2.0", {}, today)); // not newer
		CHECK(!acceptUpdate(m, "v32.2.0", "33.0.0", {}, today));
		CHECK(!acceptUpdate(m, "v32.2.0", "32.1.1", "32.5.0", today)); // rollback below the newest seen
		CHECK(acceptUpdate(m, "v32.2.0", "32.1.1", {}, QDate(2027, 6, 1)));
		CHECK(!acceptUpdate(m, "v32.2.0", "32.1.1", {}, QDate(2027, 6, 2))); // expired
		CHECK(!acceptUpdate(m, "v32.2.0", "32.1.1", {}, QDate()));
	}

	// The whole decision, in order: signature, parse, version rules.
	{
		const KeyPair key = makeKey();
		const KeyPair other = makeKey();
		const QDate today(2026, 12, 12);
		const QByteArray good = manifestJson();
		CHECK(checkManifest(good, sign(key, good), { key.publicKey }, "v32.2.0", "32.1.1", {}, today).has_value());
		// A manifest that would pass every other rule is refused without a valid signature.
		CHECK(!checkManifest(good, sign(other, good), { key.publicKey }, "v32.2.0", "32.1.1", {}, today));
		CHECK(!checkManifest(good, {}, { key.publicKey }, "v32.2.0", "32.1.1", {}, today));
		// Signed, but not acceptable.
		CHECK(!checkManifest(good, sign(key, good), { key.publicKey }, "v32.3.0", "32.1.1", {}, today));
		CHECK(!checkManifest(good, sign(key, good), { key.publicKey }, "v32.2.0", "32.1.1", "32.4.0", today));
		CHECK(!checkManifest(good, sign(key, good), { key.publicKey }, "v32.2.0", "32.1.1", {}, QDate(2028, 1, 1)));
		// Signed, but not a valid manifest.
		const QByteArray bad = manifestJson("32.2.0", "2027-06-01", "evil.exe");
		CHECK(!checkManifest(bad, sign(key, bad), { key.publicKey }, "v32.2.0", "32.1.1", {}, today));

		CHECK(raisedHighestSeen({}, "32.2.0") == "32.2.0");
		CHECK(raisedHighestSeen("32.1.0", "32.2.0") == "32.2.0");
		CHECK(raisedHighestSeen("32.3.0", "32.2.0") == "32.3.0");
		CHECK(raisedHighestSeen("32.2.0", "32.2.0") == "32.2.0");
	}

	// The restarted AppImage gets no paths into the old mount.
	{
		QProcessEnvironment env;
		env.insert("APPDIR", "/tmp/.mount_PuyoVSab12");
		env.insert("APPIMAGE", "/home/u/PuyoVS.AppImage");
		env.insert("ARGV0", "PuyoVS");
		env.insert("OWD", "/home/u");
		env.insert("LD_LIBRARY_PATH", "/tmp/.mount_PuyoVSab12/usr/lib:/opt/lib");
		env.insert("QT_PLUGIN_PATH", "/tmp/.mount_PuyoVSab12/usr/plugins");
		env.insert("XDG_DATA_DIRS", "/tmp/.mount_PuyoVSab12/usr/share:/usr/local/share:/usr/share");
		env.insert("PATH", "/tmp/.mount_PuyoVSab12x/bin:/usr/bin"); // a sibling folder stays
		env.insert("HOME", "/home/u");
		const QProcessEnvironment out = restartEnvironment(env, "/tmp/.mount_PuyoVSab12/");
		CHECK(!out.contains("APPDIR") && !out.contains("APPIMAGE") && !out.contains("ARGV0") && !out.contains("OWD"));
		CHECK(out.value("LD_LIBRARY_PATH") == "/opt/lib");
		CHECK(!out.contains("QT_PLUGIN_PATH"));
		CHECK(out.value("XDG_DATA_DIRS") == "/usr/local/share:/usr/share");
		CHECK(out.value("PATH") == "/tmp/.mount_PuyoVSab12x/bin:/usr/bin");
		CHECK(out.value("HOME") == "/home/u");
	}

	QTemporaryDir tmp;
	CHECK(tmp.isValid());

	// Downloaded files.
	{
		const QString path = tmp.filePath("download.bin");
		const QByteArray data("the new version");
		write(path, data);
		const QByteArray sha = QCryptographicHash::hash(data, QCryptographicHash::Sha256);
		CHECK(verifyFile(path, data.size(), sha));
		CHECK(!verifyFile(path, data.size() + 1, sha));
		CHECK(!verifyFile(path, data.size() - 1, sha));
		CHECK(!verifyFile(path, data.size(), QCryptographicHash::hash("other", QCryptographicHash::Sha256)));
		CHECK(!verifyFile(tmp.filePath("missing"), data.size(), sha));
	}

	// Install kinds.
	{
		InstallFacts appImage;
		appImage.appImage = "/home/u/Apps/PuyoVS-32.1.1-x86_64.AppImage";
		appImage.appDir = "/tmp/.mount_PuyoVSab12";
		appImage.exeDir = "/tmp/.mount_PuyoVSab12/usr/bin";
		appImage.appImageIsPlainFile = true;
		appImage.appImageWritable = true;
		CHECK(installKind(appImage) == InstallKind::AppImage);
		InstallFacts f = appImage;
		f.isFlatpak = true;
		CHECK(installKind(f) == InstallKind::None);
		f = appImage;
		f.exeDir = "/usr/bin"; // APPIMAGE set by something else
		CHECK(installKind(f) == InstallKind::None);
		f = appImage;
		f.exeDir = "/tmp/.mount_PuyoVSab12x/usr/bin"; // a sibling folder, not inside the mount
		CHECK(installKind(f) == InstallKind::None);
		f = appImage;
		f.appImageIsPlainFile = false; // a symlink
		CHECK(installKind(f) == InstallKind::None);
		f = appImage;
		f.appImageWritable = false; // installed by root
		CHECK(installKind(f) == InstallKind::None);
		f = appImage;
		f.appImage = "/home/u/.bashrc";
		CHECK(installKind(f) == InstallKind::None);
		CHECK(installKind(InstallFacts()) == InstallKind::None);

		InstallFacts setup;
		setup.isWindows = true;
		setup.hasUninstaller = true;
		setup.localPrograms = "C:/Users/u/AppData/Local/Programs";
		setup.exeDir = "C:/Users/u/AppData/Local/Programs/PuyoVS";
		CHECK(installKind(setup) == InstallKind::WindowsSetup);
		f = setup;
		f.exeDir = "c:/users/u/appdata/local/programs/PuyoVS";
		CHECK(installKind(f) == InstallKind::WindowsSetup);
		f = setup;
		f.hasUninstaller = false; // the zip
		CHECK(installKind(f) == InstallKind::None);
		f = setup;
		f.exeDir = "C:/Games/PuyoVS"; // installed somewhere else
		CHECK(installKind(f) == InstallKind::None);
		f = setup;
		f.exeDir = "C:/Users/u/AppData/Local/ProgramsX/PuyoVS";
		CHECK(installKind(f) == InstallKind::None);
		f = setup;
		f.localPrograms.clear();
		CHECK(installKind(f) == InstallKind::None);
	}

	// Swapping the AppImage (Linux only; on Windows it refuses and changes nothing).
	{
		const QString current = tmp.filePath("PuyoVS.AppImage");
		const QString downloaded = tmp.filePath(".PuyoVS.AppImage.part");
		write(current, "old");
		write(downloaded, "new");
#ifdef _WIN32
		CHECK(!swapAppImage(current, downloaded));
		CHECK(read(current) == "old");
		CHECK(!QFile::exists(current + ".old"));
#else
		CHECK(swapAppImage(current, downloaded));
		CHECK(read(current) == "new");
		CHECK(read(current + ".old") == "old");
		CHECK(!QFile::exists(downloaded));
		removeOldAppImage(current);
		CHECK(!QFile::exists(current + ".old"));
		// A download that is gone leaves the old file in place, and no .old behind.
		CHECK(!swapAppImage(current, tmp.filePath("missing.part")));
		CHECK(read(current) == "new");
		CHECK(!QFile::exists(current + ".old"));
#endif
	}

	TEST_MAIN_END();
}
