// The room host's identity: made once, loaded the same afterwards, private on disk, and never
// replaced silently when something is wrong with the files.

#include "../PvsServer/HostIdentity.h"
#include "check.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QSslCertificate>
#include <QSslKey>
#include <QTemporaryDir>

#include <openssl/evp.h>
#include <openssl/pem.h>

#include <cstdio>
#include <memory>

#ifndef _WIN32
#include <sys/stat.h>
#endif

using pvs::room::HostIdentityStore;
using pvs::room::IdentityResult;

namespace {

QByteArray readAll(const QString& path)
{
	QFile f(path);
	return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
}

void writeAll(const QString& path, const QByteArray& data)
{
	QFile f(path);
	CHECK(f.open(QIODevice::WriteOnly | QIODevice::Truncate));
	f.write(data);
}

#ifndef _WIN32
unsigned modeOf(const QString& path)
{
	struct stat st {};
	if (::lstat(QFile::encodeName(path).constData(), &st) != 0)
		return 07777;
	return st.st_mode & 0777;
}
#endif

QString keyPath(const QString& dir)
{
	return dir + QStringLiteral("/host-key.pem");
}

QString certPath(const QString& dir)
{
	return dir + QStringLiteral("/host-cert.pem");
}

// A fresh identity in its own folder; returns the folder.
QString fresh(const QTemporaryDir& tmp, const char* name)
{
	const QString dir = tmp.path() + QLatin1Char('/') + QLatin1String(name);
	const IdentityResult r = HostIdentityStore::loadOrCreate(dir);
	CHECK(r.identity && r.created);
	return dir;
}

void expectRefused(const QString& dir, const char* what)
{
	const QByteArray key = readAll(keyPath(dir));
	const QByteArray cert = readAll(certPath(dir));
	const IdentityResult r = HostIdentityStore::loadOrCreate(dir);
	if (r.identity)
		std::fprintf(stderr, "accepted: %s\n", what);
	CHECK(!r.identity);
	CHECK(!r.created);
	CHECK(!r.error.isEmpty());
	// Nothing was replaced.
	CHECK(readAll(keyPath(dir)) == key);
	CHECK(readAll(certPath(dir)) == cert);
}

}

int main(int argc, char** argv)
{
	QCoreApplication app(argc, argv);
	QTemporaryDir tmp;
	CHECK(tmp.isValid());

	{
		// Made once, in a new nested folder; loaded the same afterwards.
		const QString dir = tmp.path() + QStringLiteral("/a/Server");
		const IdentityResult made = HostIdentityStore::loadOrCreate(dir);
		CHECK(made.identity && made.created && made.error.isEmpty());
		if (!made.identity)
			TEST_MAIN_END();
		CHECK(made.identity->fingerprint.size() == 32);
		const QString hex = made.identity->fingerprintHex();
		CHECK(hex.size() == 64 && hex == hex.toLower());

		const IdentityResult again = HostIdentityStore::loadOrCreate(dir);
		CHECK(again.identity && !again.created);
		CHECK(again.identity && again.identity->fingerprint == made.identity->fingerprint);
		CHECK(again.identity && again.identity->privateKeyPem == made.identity->privateKeyPem);

		// Qt reads the same certificate and key, and agrees on the fingerprint.
		const QSslCertificate cert(made.identity->certificatePem, QSsl::Pem);
		CHECK(!cert.isNull());
		CHECK(cert.digest(QCryptographicHash::Sha256) == made.identity->fingerprint);
		CHECK(cert.subjectInfo(QSslCertificate::CommonName) == QStringList { QStringLiteral("PuyoVS room") });
		CHECK(cert.expiryDate() > cert.effectiveDate().addYears(9));
		const QSslKey key(made.identity->privateKeyPem, QSsl::Ec, QSsl::Pem, QSsl::PrivateKey);
		CHECK(!key.isNull() && key.length() == 256);

		// A second identity is a different one.
		const QString other = fresh(tmp, "other");
		CHECK(readAll(certPath(other)) != made.identity->certificatePem);

#ifndef _WIN32
		CHECK(modeOf(dir) == 0700);
		CHECK(modeOf(keyPath(dir)) == 0600);
		CHECK(modeOf(certPath(dir)) == 0600);

		// A key others can read is refused, and left alone.
		CHECK(QFile::setPermissions(keyPath(dir), QFile::ReadOwner | QFile::WriteOwner | QFile::ReadOther));
		expectRefused(dir, "key readable by others");
		CHECK(QFile::setPermissions(keyPath(dir), QFile::ReadOwner | QFile::WriteOwner));
		// So is a folder others can enter.
		CHECK(QFile::setPermissions(dir, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner | QFile::ExeGroup));
		expectRefused(dir, "folder open to the group");
		CHECK(QFile::setPermissions(dir, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner));
		CHECK(HostIdentityStore::loadOrCreate(dir).identity.has_value());

		// A symbolic link in place of the folder or the key is refused.
		const QString linkedDir = tmp.path() + QStringLiteral("/linked");
		CHECK(QFile::link(dir, linkedDir));
		CHECK(!HostIdentityStore::loadOrCreate(linkedDir).identity);
		const QString linkKey = fresh(tmp, "linkkey");
		CHECK(QFile::remove(keyPath(linkKey)));
		CHECK(QFile::link(keyPath(dir), keyPath(linkKey)));
		CHECK(!HostIdentityStore::loadOrCreate(linkKey).identity);
		CHECK(QFile::remove(keyPath(linkKey)));

		// A dangling link where the key would be made is not written through.
		const QString dangling = tmp.path() + QStringLiteral("/dangling");
		CHECK(QDir().mkdir(dangling, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner));
		const QString target = tmp.path() + QStringLiteral("/stolen-key.pem");
		CHECK(QFile::link(target, keyPath(dangling)));
		CHECK(!HostIdentityStore::loadOrCreate(dangling).identity);
		CHECK(!QFile::exists(target));
#endif
	}
	{
		// Only one of the two files: refused, the other is not made.
		const QString dir = fresh(tmp, "half");
		CHECK(QFile::remove(certPath(dir)));
		expectRefused(dir, "key without certificate");
		CHECK(!QFile::exists(certPath(dir)));
	}
	{
		// A damaged key.
		const QString dir = fresh(tmp, "damaged");
		writeAll(keyPath(dir), "-----BEGIN PRIVATE KEY-----\nnot base64\n-----END PRIVATE KEY-----\n");
		expectRefused(dir, "damaged key");
	}
	{
		// A damaged certificate.
		const QString dir = fresh(tmp, "badcert");
		writeAll(certPath(dir), "garbage");
		expectRefused(dir, "damaged certificate");
	}
	{
		// The key of another identity.
		const QString dir = fresh(tmp, "mismatch");
		const QString other = fresh(tmp, "mismatch-other");
		writeAll(keyPath(dir), readAll(keyPath(other)));
		expectRefused(dir, "mismatched key");
	}
	{
		// A file over the size limit.
		const QString dir = fresh(tmp, "huge");
		writeAll(certPath(dir), readAll(certPath(dir)) + QByteArray(HostIdentityStore::kMaxFileBytes, '\n'));
		expectRefused(dir, "oversized certificate");
	}
	{
		// A key protected by a passphrase is refused without asking for it, and a key that is
		// not P-256 is refused.
		const QString dir = fresh(tmp, "encrypted");
		QByteArray pem = readAll(keyPath(dir));
		std::unique_ptr<BIO, decltype(&BIO_free)> src(BIO_new_mem_buf(pem.constData(), static_cast<int>(pem.size())), &BIO_free);
		std::unique_ptr<EVP_PKEY, decltype(&EVP_PKEY_free)> pkey(PEM_read_bio_PrivateKey(src.get(), nullptr, nullptr, nullptr), &EVP_PKEY_free);
		CHECK(pkey != nullptr);
		std::unique_ptr<BIO, decltype(&BIO_free)> out(BIO_new(BIO_s_mem()), &BIO_free);
		static const char pass[] = "secret"; // gitleaks:allow (test passphrase)
		CHECK(PEM_write_bio_PKCS8PrivateKey(out.get(), pkey.get(), EVP_aes_256_cbc(), pass, static_cast<int>(sizeof pass - 1), nullptr, nullptr) == 1);
		char* data = nullptr;
		const long n = BIO_get_mem_data(out.get(), &data);
		writeAll(keyPath(dir), QByteArray(data, static_cast<qsizetype>(n)));
		expectRefused(dir, "encrypted key");

		const QString rsa = fresh(tmp, "rsa");
		std::unique_ptr<EVP_PKEY, decltype(&EVP_PKEY_free)> rsaKey(EVP_PKEY_Q_keygen(nullptr, nullptr, "RSA", static_cast<size_t>(2048)), &EVP_PKEY_free);
		std::unique_ptr<BIO, decltype(&BIO_free)> rsaOut(BIO_new(BIO_s_mem()), &BIO_free);
		CHECK(rsaKey && PEM_write_bio_PrivateKey(rsaOut.get(), rsaKey.get(), nullptr, nullptr, 0, nullptr, nullptr) == 1);
		const long rn = BIO_get_mem_data(rsaOut.get(), &data);
		writeAll(keyPath(rsa), QByteArray(data, static_cast<qsizetype>(rn)));
		expectRefused(rsa, "RSA key");
	}

	TEST_MAIN_END();
}
