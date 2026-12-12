#include "updatecheck.h"
#include "updatekeys.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcessEnvironment>
#include <QRegularExpression>
#include <QSet>
#include <QStandardPaths>
#include <QVersionNumber>

#include <openssl/evp.h>

#include <memory>

#ifndef Q_OS_WIN
#include <cstdio>
#include <unistd.h>
#endif

namespace update {

namespace {

// A plain version: three dot-separated numbers without leading zeros, as tags are made.
bool isPlainVersion(const QString& version)
{
	static const QRegularExpression pattern(QStringLiteral("^(0|[1-9][0-9]{0,5})\\.(0|[1-9][0-9]{0,5})\\.(0|[1-9][0-9]{0,5})$"));
	return pattern.match(version).hasMatch();
}

bool isLowerHex(const QString& s, int length)
{
	if (s.size() != length)
		return false;
	for (QChar c : s) {
		if (!((c >= QLatin1Char('0') && c <= QLatin1Char('9')) || (c >= QLatin1Char('a') && c <= QLatin1Char('f'))))
			return false;
	}
	return true;
}

bool hasOnlyKeys(const QJsonObject& obj, const QSet<QString>& allowed)
{
	if (obj.size() != allowed.size())
		return false;
	for (auto it = obj.begin(); it != obj.end(); ++it) {
		if (!allowed.contains(it.key()))
			return false;
	}
	return true;
}

std::optional<ManifestFile> parseFile(const QJsonValue& value, const QString& expectedName)
{
	if (!value.isObject())
		return std::nullopt;
	const QJsonObject obj = value.toObject();
	if (!hasOnlyKeys(obj, { QStringLiteral("name"), QStringLiteral("size"), QStringLiteral("sha256") }))
		return std::nullopt;
	const QJsonValue name = obj.value(QStringLiteral("name"));
	const QJsonValue size = obj.value(QStringLiteral("size"));
	const QJsonValue sha = obj.value(QStringLiteral("sha256"));
	if (!name.isString() || name.toString() != expectedName || !size.isDouble() || !sha.isString())
		return std::nullopt;
	const double bytes = size.toDouble();
	if (bytes < 1 || bytes > double(kMaxFileSize) || bytes != double(qint64(bytes)))
		return std::nullopt;
	if (!isLowerHex(sha.toString(), 64))
		return std::nullopt;
	ManifestFile file;
	file.name = expectedName;
	file.size = qint64(bytes);
	file.sha256 = QByteArray::fromHex(sha.toString().toLatin1());
	return file;
}

}

QString windowsSetupName(const QString& version)
{
	return QStringLiteral("PuyoVS-%1-windows-x64-setup.exe").arg(version);
}

QString appImageName(const QString& version)
{
	return QStringLiteral("PuyoVS-%1-x86_64.AppImage").arg(version);
}

std::optional<Manifest> parseManifest(const QByteArray& json)
{
	if (json.isEmpty() || json.size() > kMaxManifestSize)
		return std::nullopt;
	QJsonParseError error {};
	const QJsonDocument doc = QJsonDocument::fromJson(json, &error);
	if (error.error != QJsonParseError::NoError || !doc.isObject())
		return std::nullopt;
	const QJsonObject obj = doc.object();
	if (!hasOnlyKeys(obj, { QStringLiteral("format"), QStringLiteral("version"), QStringLiteral("expires"), QStringLiteral("files") }))
		return std::nullopt;
	if (!obj.value(QStringLiteral("format")).isDouble() || obj.value(QStringLiteral("format")).toDouble() != 1)
		return std::nullopt;

	Manifest manifest;
	const QJsonValue version = obj.value(QStringLiteral("version"));
	if (!version.isString() || !isPlainVersion(version.toString()))
		return std::nullopt;
	manifest.version = version.toString();

	const QJsonValue expires = obj.value(QStringLiteral("expires"));
	if (!expires.isString() || expires.toString().size() != 10)
		return std::nullopt;
	manifest.expires = QDate::fromString(expires.toString(), Qt::ISODate);
	if (!manifest.expires.isValid())
		return std::nullopt;

	const QJsonValue files = obj.value(QStringLiteral("files"));
	if (!files.isObject() || !hasOnlyKeys(files.toObject(), { QStringLiteral("windows-setup"), QStringLiteral("appimage") }))
		return std::nullopt;
	const auto setup = parseFile(files.toObject().value(QStringLiteral("windows-setup")), windowsSetupName(manifest.version));
	const auto appImage = parseFile(files.toObject().value(QStringLiteral("appimage")), appImageName(manifest.version));
	if (!setup || !appImage)
		return std::nullopt;
	manifest.windowsSetup = *setup;
	manifest.appImage = *appImage;
	return manifest;
}

QList<QByteArray> parseKeys(const char* hexList)
{
	QList<QByteArray> keys;
	const QString list = QString::fromLatin1(hexList);
	for (const QString& part : list.split(QRegularExpression(QStringLiteral("[\\s,]+")), Qt::SkipEmptyParts)) {
		const QString hex = part.toLower();
		if (!isLowerHex(hex, 64))
			return {};
		keys.append(QByteArray::fromHex(hex.toLatin1()));
	}
	return keys;
}

QList<QByteArray> trustedKeys()
{
	return parseKeys(kUpdatePublicKeys);
}

bool verifySignature(const QByteArray& manifest, const QByteArray& sigBase64, const QList<QByteArray>& keys)
{
	if (sigBase64.size() > kMaxSignatureSize)
		return false;
	const auto decoded = QByteArray::fromBase64Encoding(sigBase64.trimmed(), QByteArray::AbortOnBase64DecodingErrors);
	if (!decoded || decoded.decoded.size() != 64)
		return false;
	const QByteArray& sig = decoded.decoded;

	for (const QByteArray& key : keys) {
		if (key.size() != 32)
			continue;
		std::unique_ptr<EVP_PKEY, decltype(&EVP_PKEY_free)> pkey(
			EVP_PKEY_new_raw_public_key(EVP_PKEY_ED25519, nullptr, reinterpret_cast<const unsigned char*>(key.constData()), 32),
			&EVP_PKEY_free);
		std::unique_ptr<EVP_MD_CTX, decltype(&EVP_MD_CTX_free)> ctx(EVP_MD_CTX_new(), &EVP_MD_CTX_free);
		if (!pkey || !ctx || EVP_DigestVerifyInit(ctx.get(), nullptr, nullptr, nullptr, pkey.get()) != 1)
			continue;
		if (EVP_DigestVerify(ctx.get(), reinterpret_cast<const unsigned char*>(sig.constData()), size_t(sig.size()),
				reinterpret_cast<const unsigned char*>(manifest.constData()), size_t(manifest.size()))
			== 1)
			return true;
	}
	return false;
}

bool acceptUpdate(const Manifest& manifest, const QString& releaseTag, const QString& current, const QString& highestSeen,
	const QDate& today)
{
	if (releaseTag != QLatin1Char('v') + manifest.version)
		return false;
	const QVersionNumber offered = QVersionNumber::fromString(manifest.version);
	if (QVersionNumber::compare(offered, QVersionNumber::fromString(current)) <= 0)
		return false;
	if (!highestSeen.isEmpty() && QVersionNumber::compare(offered, QVersionNumber::fromString(highestSeen)) < 0)
		return false;
	return today.isValid() && manifest.expires >= today;
}

std::optional<Manifest> checkManifest(const QByteArray& json, const QByteArray& sigBase64, const QList<QByteArray>& keys,
	const QString& releaseTag, const QString& current, const QString& highestSeen, const QDate& today)
{
	if (!verifySignature(json, sigBase64, keys))
		return std::nullopt;
	std::optional<Manifest> manifest = parseManifest(json);
	if (!manifest || !acceptUpdate(*manifest, releaseTag, current, highestSeen, today))
		return std::nullopt;
	return manifest;
}

QString raisedHighestSeen(const QString& highestSeen, const QString& accepted)
{
	if (highestSeen.isEmpty() || QVersionNumber::compare(QVersionNumber::fromString(accepted), QVersionNumber::fromString(highestSeen)) > 0)
		return accepted;
	return highestSeen;
}

bool verifyFile(const QString& path, qint64 size, const QByteArray& sha256)
{
	QFile file(path);
	if (!file.open(QIODevice::ReadOnly) || file.size() != size)
		return false;
	QCryptographicHash hash(QCryptographicHash::Sha256);
	qint64 read = 0;
	while (!file.atEnd()) {
		const QByteArray chunk = file.read(1 << 16);
		if (chunk.isEmpty())
			return false;
		read += chunk.size();
		if (read > size)
			return false;
		hash.addData(chunk);
	}
	return read == size && hash.result() == sha256;
}

InstallKind installKind(const InstallFacts& f)
{
	if (f.isFlatpak)
		return InstallKind::None;
	if (!f.isWindows && !f.appImage.isEmpty()) {
		// Only when this process runs from that AppImage's mount, so another launcher setting the
		// variable can't make us replace some other file.
		const QString dir = QDir::cleanPath(f.appDir);
		const bool fromMount = !dir.isEmpty() && (QDir::cleanPath(f.exeDir) + QLatin1Char('/')).startsWith(dir + QLatin1Char('/'));
		if (fromMount && f.appImageIsPlainFile && f.appImageWritable && f.appImage.endsWith(QLatin1String(".AppImage")))
			return InstallKind::AppImage;
		return InstallKind::None;
	}
	if (f.isWindows && f.hasUninstaller && !f.localPrograms.isEmpty()) {
		const QString programs = QDir::cleanPath(f.localPrograms).toLower() + QLatin1Char('/');
		if ((QDir::cleanPath(f.exeDir).toLower() + QLatin1Char('/')).startsWith(programs))
			return InstallKind::WindowsSetup;
	}
	return InstallKind::None;
}

InstallFacts currentInstallFacts()
{
	InstallFacts f;
	const QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
	f.exeDir = QCoreApplication::applicationDirPath();
#ifdef Q_OS_WIN
	f.isWindows = true;
	f.hasUninstaller = QFileInfo(f.exeDir + QStringLiteral("/unins000.exe")).isFile();
	const QString local = env.value(QStringLiteral("LOCALAPPDATA"));
	if (!local.isEmpty())
		f.localPrograms = QDir::fromNativeSeparators(local) + QStringLiteral("/Programs");
#else
	f.isFlatpak = QFileInfo::exists(QStringLiteral("/.flatpak-info"));
	f.appImage = env.value(QStringLiteral("APPIMAGE"));
	f.appDir = env.value(QStringLiteral("APPDIR"));
	if (!f.appImage.isEmpty()) {
		const QFileInfo info(f.appImage);
		f.appImageIsPlainFile = info.isFile() && !info.isSymLink();
		f.appImageWritable = info.isWritable() && QFileInfo(info.absolutePath()).isWritable();
	}
#endif
	return f;
}

bool swapAppImage(const QString& current, const QString& downloaded)
{
	const QString old = current + QStringLiteral(".old");
	QFile::remove(old);
#ifndef Q_OS_WIN
	// rename(2) replaces the target in one step; QFile::rename refuses an existing target.
	if (::link(QFile::encodeName(current).constData(), QFile::encodeName(old).constData()) != 0)
		return false;
	if (std::rename(QFile::encodeName(downloaded).constData(), QFile::encodeName(current).constData()) != 0) {
		QFile::remove(old);
		return false;
	}
	return true;
#else
	// AppImages are Linux only.
	Q_UNUSED(downloaded);
	return false;
#endif
}

void removeOldAppImage(const QString& current)
{
	if (!current.isEmpty())
		QFile::remove(current + QStringLiteral(".old"));
}

QProcessEnvironment restartEnvironment(const QProcessEnvironment& env, const QString& appDir)
{
	QProcessEnvironment out;
	const QString mount = QDir::cleanPath(appDir);
	const auto inside = [&mount](const QString& path) {
		const QString p = QDir::cleanPath(path);
		return !mount.isEmpty() && (p == mount || p.startsWith(mount + QLatin1Char('/')));
	};
	static const QStringList dropped { QStringLiteral("APPDIR"), QStringLiteral("APPIMAGE"), QStringLiteral("ARGV0"),
		QStringLiteral("OWD") };
	for (const QString& name : env.keys()) {
		if (dropped.contains(name))
			continue;
		// Every value is treated as a ':' list; a plain value is a list of one.
		const QString value = env.value(name);
		QStringList kept;
		for (const QString& part : value.split(QLatin1Char(':'))) {
			if (!inside(part))
				kept.append(part);
		}
		if (kept.isEmpty())
			continue;
		out.insert(name, kept.join(QLatin1Char(':')));
	}
	return out;
}

}
