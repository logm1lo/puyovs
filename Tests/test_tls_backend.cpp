// Private rooms need Qt's OpenSSL TLS backend with TLS 1.3, and libcrypto 3.0 or newer for the
// host key. This fails on a build or install where either is missing, instead of rooms failing
// later at run time. It prints what it found, so CI logs show the OpenSSL each system uses.

#include "check.h"

#include <QCoreApplication>
#include <QSslSocket>

#include <openssl/crypto.h>
#include <openssl/opensslv.h>

#include <cstdio>

int main(int argc, char** argv)
{
	QCoreApplication app(argc, argv);

	const QStringList backends = QSslSocket::availableBackends();
	std::printf("TLS backends: %s\n", qPrintable(backends.join(QStringLiteral(", "))));
	CHECK(backends.contains(QStringLiteral("openssl")));
	CHECK(QSslSocket::setActiveBackend(QStringLiteral("openssl")));
	CHECK(QSslSocket::supportsSsl());
	CHECK(QSslSocket::isProtocolSupported(QSsl::TlsV1_3OrLater));
	std::printf("Qt TLS library: %s (built against %s)\n",
	    qPrintable(QSslSocket::sslLibraryVersionString()),
	    qPrintable(QSslSocket::sslLibraryBuildVersionString()));

	std::printf("libcrypto: %s\n", OpenSSL_version(OPENSSL_VERSION));
	CHECK(OPENSSL_VERSION_MAJOR >= 3);
	CHECK(OpenSSL_version_num() >= 0x30000000UL);
	// Qt loads its OpenSSL at run time (on Windows, the first libssl-3-x64.dll on PATH; CI
	// runners carry other copies). It must be the same library the room host links.
	CHECK(static_cast<unsigned long>(QSslSocket::sslLibraryVersionNumber()) == OpenSSL_version_num());

	TEST_MAIN_END();
}
