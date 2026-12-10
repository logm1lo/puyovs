#include "HostIdentity.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>

#include <openssl/bio.h>
#include <openssl/bn.h>
#include <openssl/core_names.h>
#include <openssl/evp.h>
#include <openssl/pem.h>
#include <openssl/x509.h>
#include <openssl/x509v3.h>

#include <memory>

#ifndef _WIN32
#include <sys/stat.h>
#include <unistd.h>
#endif

namespace pvs::room {

namespace {

struct BioFree {
	void operator()(BIO* p) const { BIO_free(p); }
};
struct PkeyFree {
	void operator()(EVP_PKEY* p) const { EVP_PKEY_free(p); }
};
struct X509Free {
	void operator()(X509* p) const { X509_free(p); }
};
struct BnFree {
	void operator()(BIGNUM* p) const { BN_free(p); }
};
struct NameFree {
	void operator()(X509_NAME* p) const { X509_NAME_free(p); }
};
struct ExtFree {
	void operator()(X509_EXTENSION* p) const { X509_EXTENSION_free(p); }
};
using Bio = std::unique_ptr<BIO, BioFree>;
using Pkey = std::unique_ptr<EVP_PKEY, PkeyFree>;
using Cert = std::unique_ptr<X509, X509Free>;
using Bn = std::unique_ptr<BIGNUM, BnFree>;
using Ext = std::unique_ptr<X509_EXTENSION, ExtFree>;
using Name = std::unique_ptr<X509_NAME, NameFree>;

const QFile::Permissions kPrivateFile = QFile::ReadOwner | QFile::WriteOwner;
const QFile::Permissions kPrivateDir = QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner;

// Never ask for a passphrase: an encrypted key file is refused, not prompted for on a terminal.
int noPassphrase(char*, int, int, void*)
{
	return -1;
}

IdentityResult fail(const QString& message)
{
	IdentityResult r;
	r.error = message;
	return r;
}

#ifndef _WIN32
// The folder and the key must be ours and closed to everyone else. lstat: a symbolic link is
// refused rather than followed.
QString checkPrivate(const QString& path, bool directory)
{
	struct stat st {};
	if (::lstat(QFile::encodeName(path).constData(), &st) != 0)
		return QStringLiteral("cannot read the attributes of %1").arg(path);
	if (directory ? !S_ISDIR(st.st_mode) : !S_ISREG(st.st_mode))
		return QStringLiteral("%1 is not a plain %2").arg(path, directory ? QStringLiteral("folder") : QStringLiteral("file"));
	if (st.st_uid != ::getuid())
		return QStringLiteral("%1 belongs to another user").arg(path);
	if ((st.st_mode & 077) != 0)
		return QStringLiteral("%1 can be read by other users (mode %2); set it to %3")
		    .arg(path, QString::number(st.st_mode & 0777, 8), directory ? QStringLiteral("700") : QStringLiteral("600"));
	return {};
}
#else
QString checkPrivate(const QString& path, bool directory)
{
	// The folder is under the user's own profile, whose ACL already keeps other users out.
	const QFileInfo info(path);
	if (info.isSymLink() || info.isJunction())
		return QStringLiteral("%1 is a link").arg(path);
	if (directory ? !info.isDir() : !info.isFile())
		return QStringLiteral("%1 is not a plain %2").arg(path, directory ? QStringLiteral("folder") : QStringLiteral("file"));
	return {};
}
#endif

QByteArray bioBytes(BIO* bio)
{
	char* data = nullptr;
	const long size = BIO_get_mem_data(bio, &data);
	if (size <= 0 || data == nullptr)
		return {};
	return QByteArray(data, static_cast<qsizetype>(size));
}

QByteArray fingerprintOf(X509* cert)
{
	unsigned char md[EVP_MAX_MD_SIZE];
	unsigned int len = 0;
	if (X509_digest(cert, EVP_sha256(), md, &len) != 1 || len != 32)
		return {};
	return QByteArray(reinterpret_cast<const char*>(md), static_cast<qsizetype>(len));
}

bool isP256(EVP_PKEY* key)
{
	if (!EVP_PKEY_is_a(key, "EC"))
		return false;
	char group[64] = {};
	size_t len = 0;
	if (EVP_PKEY_get_utf8_string_param(key, OSSL_PKEY_PARAM_GROUP_NAME, group, sizeof group, &len) != 1)
		return false;
	return QByteArray(group, static_cast<qsizetype>(len)) == "prime256v1";
}

bool addExtension(X509* cert, int nid, const char* value)
{
	X509V3_CTX ctx;
	X509V3_set_ctx(&ctx, cert, cert, nullptr, nullptr, 0);
	Ext ext(X509V3_EXT_conf_nid(nullptr, &ctx, nid, value));
	return ext && X509_add_ext(cert, ext.get(), -1) == 1;
}

std::optional<HostIdentity> generate(QString& error)
{
	Pkey key(EVP_PKEY_Q_keygen(nullptr, nullptr, "EC", "P-256"));
	Cert cert(X509_new());
	if (!key || !cert) {
		error = QStringLiteral("could not make a key");
		return std::nullopt;
	}

	// A random 128-bit serial, positive.
	Bn serial(BN_new());
	if (!serial || BN_rand(serial.get(), 128, BN_RAND_TOP_ANY, BN_RAND_BOTTOM_ANY) != 1
	    || BN_to_ASN1_INTEGER(serial.get(), X509_get_serialNumber(cert.get())) == nullptr) {
		error = QStringLiteral("could not make a serial number");
		return std::nullopt;
	}

	// Built on its own and copied in: OpenSSL 4 returns the certificate's name as const.
	Name name(X509_NAME_new());
	const bool ok = name && X509_set_version(cert.get(), X509_VERSION_3) == 1
	    && X509_gmtime_adj(X509_getm_notBefore(cert.get()), -60 * 60) != nullptr
	    && X509_time_adj_ex(X509_getm_notAfter(cert.get()), HostIdentityStore::kValidityDays, 0, nullptr) != nullptr
	    && X509_NAME_add_entry_by_txt(name.get(), "CN", MBSTRING_UTF8, reinterpret_cast<const unsigned char*>("PuyoVS room"), -1, -1, 0) == 1
	    && X509_set_subject_name(cert.get(), name.get()) == 1
	    && X509_set_issuer_name(cert.get(), name.get()) == 1
	    && X509_set_pubkey(cert.get(), key.get()) == 1
	    && addExtension(cert.get(), NID_basic_constraints, "critical,CA:FALSE")
	    && addExtension(cert.get(), NID_key_usage, "critical,digitalSignature")
	    && addExtension(cert.get(), NID_ext_key_usage, "serverAuth")
	    && X509_sign(cert.get(), key.get(), EVP_sha256()) > 0;
	if (!ok) {
		error = QStringLiteral("could not make the certificate");
		return std::nullopt;
	}

	Bio certBio(BIO_new(BIO_s_mem()));
	Bio keyBio(BIO_new(BIO_s_mem()));
	if (!certBio || !keyBio || PEM_write_bio_X509(certBio.get(), cert.get()) != 1
	    || PEM_write_bio_PrivateKey(keyBio.get(), key.get(), nullptr, nullptr, 0, nullptr, nullptr) != 1) {
		error = QStringLiteral("could not encode the key");
		return std::nullopt;
	}

	HostIdentity id;
	id.certificatePem = bioBytes(certBio.get());
	id.privateKeyPem = bioBytes(keyBio.get());
	id.fingerprint = fingerprintOf(cert.get());
	if (id.certificatePem.isEmpty() || id.privateKeyPem.isEmpty() || id.fingerprint.isEmpty()) {
		error = QStringLiteral("could not encode the key");
		return std::nullopt;
	}
	return id;
}

// Created with O_EXCL and mode 0600 in one step: an existing file or link is never written
// through, and the key is never readable by others, not even briefly.
bool writeNew(const QString& path, const QByteArray& data)
{
	QFile file(path);
	if (!file.open(QIODevice::WriteOnly | QIODevice::NewOnly, kPrivateFile))
		return false;
	if (file.write(data) != data.size() || !file.flush()) {
		file.close();
		file.remove();
		return false;
	}
	file.close();
	return file.error() == QFileDevice::NoError;
}

std::optional<QByteArray> readSmall(const QString& path)
{
	QFile file(path);
	if (!file.open(QIODevice::ReadOnly) || file.size() > HostIdentityStore::kMaxFileBytes)
		return std::nullopt;
	QByteArray data = file.read(HostIdentityStore::kMaxFileBytes + 1);
	if (data.size() > HostIdentityStore::kMaxFileBytes)
		return std::nullopt;
	return data;
}

std::optional<HostIdentity> parse(const QByteArray& certPem, const QByteArray& keyPem, QString& error)
{
	Bio certBio(BIO_new_mem_buf(certPem.constData(), static_cast<int>(certPem.size())));
	Bio keyBio(BIO_new_mem_buf(keyPem.constData(), static_cast<int>(keyPem.size())));
	if (!certBio || !keyBio) {
		error = QStringLiteral("out of memory");
		return std::nullopt;
	}
	Cert cert(PEM_read_bio_X509(certBio.get(), nullptr, noPassphrase, nullptr));
	Pkey key(PEM_read_bio_PrivateKey(keyBio.get(), nullptr, noPassphrase, nullptr));
	if (!cert) {
		error = QStringLiteral("the certificate file is damaged");
		return std::nullopt;
	}
	if (!key) {
		error = QStringLiteral("the key file is damaged or protected by a passphrase");
		return std::nullopt;
	}
	if (!isP256(key.get())) {
		error = QStringLiteral("the key is not an ECDSA P-256 key");
		return std::nullopt;
	}
	if (X509_check_private_key(cert.get(), key.get()) != 1) {
		error = QStringLiteral("the key does not belong to the certificate");
		return std::nullopt;
	}
	if (X509_cmp_current_time(X509_get0_notAfter(cert.get())) <= 0) {
		error = QStringLiteral("the certificate has expired");
		return std::nullopt;
	}

	HostIdentity id;
	id.certificatePem = certPem;
	id.privateKeyPem = keyPem;
	id.fingerprint = fingerprintOf(cert.get());
	if (id.fingerprint.isEmpty()) {
		error = QStringLiteral("could not hash the certificate");
		return std::nullopt;
	}
	return id;
}

}

QString HostIdentity::fingerprintHex() const
{
	return QString::fromLatin1(fingerprint.toHex());
}

IdentityResult HostIdentityStore::loadOrCreate(const QString& dirPath)
{
	const QString dir = QDir::cleanPath(dirPath);
	const QFileInfo dirInfo(dir);
	if (!dirInfo.exists() && !dirInfo.isSymLink()) {
		if (!QDir().mkpath(dirInfo.path()) || !QDir().mkdir(dir, kPrivateDir))
			return fail(QStringLiteral("cannot create %1").arg(dir));
	}
	if (QString e = checkPrivate(dir, true); !e.isEmpty())
		return fail(e);

	const QString certPath = dir + QLatin1Char('/') + QLatin1String(kCertificateFile);
	const QString keyPath = dir + QLatin1Char('/') + QLatin1String(kKeyFile);
	const QFileInfo certInfo(certPath);
	const QFileInfo keyInfo(keyPath);
	const bool haveCert = certInfo.exists() || certInfo.isSymLink();
	const bool haveKey = keyInfo.exists() || keyInfo.isSymLink();

	if (!haveCert && !haveKey) {
		QString error;
		std::optional<HostIdentity> id = generate(error);
		if (!id)
			return fail(error);
		if (!writeNew(keyPath, id->privateKeyPem)) {
			QFile::remove(keyPath);
			return fail(QStringLiteral("cannot write %1").arg(keyPath));
		}
		if (!writeNew(certPath, id->certificatePem)) {
			QFile::remove(keyPath);
			QFile::remove(certPath);
			return fail(QStringLiteral("cannot write %1").arg(certPath));
		}
		IdentityResult r;
		r.identity = std::move(id);
		r.created = true;
		return r;
	}
	if (!haveCert || !haveKey) {
		return fail(QStringLiteral("only one of %1 and %2 exists in %3; restore the other, or remove both "
		                           "to make a new identity (existing invites stop working)")
		                .arg(QLatin1String(kCertificateFile), QLatin1String(kKeyFile), dir));
	}

	if (QString e = checkPrivate(keyPath, false); !e.isEmpty())
		return fail(e);
#ifndef _WIN32
	struct stat st {};
	if (::lstat(QFile::encodeName(certPath).constData(), &st) != 0 || !S_ISREG(st.st_mode) || st.st_uid != ::getuid())
		return fail(QStringLiteral("%1 is not a plain file of this user").arg(certPath));
#else
	if (QString e = checkPrivate(certPath, false); !e.isEmpty())
		return fail(e);
#endif

	const std::optional<QByteArray> certPem = readSmall(certPath);
	const std::optional<QByteArray> keyPem = readSmall(keyPath);
	if (!certPem || !keyPem)
		return fail(QStringLiteral("cannot read the identity in %1 (missing, unreadable or over %2 bytes)")
		                .arg(dir)
		                .arg(kMaxFileBytes));
	QString error;
	std::optional<HostIdentity> id = parse(*certPem, *keyPem, error);
	if (!id)
		return fail(QStringLiteral("%1 in %2").arg(error, dir));
	IdentityResult r;
	r.identity = std::move(id);
	return r;
}

}
