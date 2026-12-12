// Fuzzes the parser for update.json (signed self-updates) and the signature check on it.

#include "../Client/updatecheck.h"

#include <QByteArray>

#include <cstddef>
#include <cstdint>

extern "C" int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size)
{
	if (size > static_cast<size_t>(update::kMaxManifestSize) + 64)
		return 0;
	const QByteArray input(reinterpret_cast<const char*>(data), static_cast<int>(size));

	// A key whose private half was deleted right after it was made, so no input can carry a
	// valid signature for it (unlike the RFC 8032 test keys, whose signatures are public).
	static const QList<QByteArray> keys = update::parseKeys(
		"36918eaaf1742afe5cc65a5cb71356499c8ae5f55339757dc67a4cec5502b496");
	const qsizetype split = input.indexOf('\n');
	if (split >= 0 && update::verifySignature(input.left(split), input.mid(split + 1), keys))
		__builtin_trap();

	const auto manifest = update::parseManifest(input);
	if (!manifest)
		return 0;
	// Whatever parses names only this version's two release files, with sane sizes and hashes.
	if (manifest->windowsSetup.name != update::windowsSetupName(manifest->version)
		|| manifest->appImage.name != update::appImageName(manifest->version))
		__builtin_trap();
	for (const update::ManifestFile* f : { &manifest->windowsSetup, &manifest->appImage }) {
		if (f->size < 1 || f->size > update::kMaxFileSize || f->sha256.size() != 32)
			__builtin_trap();
		if (f->name.contains(QLatin1Char('/')) || f->name.contains(QLatin1Char('\\')) || f->name.contains(QLatin1String("..")))
			__builtin_trap();
	}
	if (!manifest->expires.isValid() || manifest->version.size() > 20)
		__builtin_trap();
	return 0;
}
