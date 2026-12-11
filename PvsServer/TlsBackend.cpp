#include "TlsBackend.h"

#include <QCryptographicHash>
#include <QSslCertificate>
#include <QSslSocket>

#include <openssl/crypto.h>

namespace pvs::room {

bool useOpenSslBackend()
{
	const QString openssl = QStringLiteral("openssl");
	if (QSslSocket::activeBackend() == openssl)
		return true;
	return QSslSocket::availableBackends().contains(openssl) && QSslSocket::setActiveBackend(openssl);
}

bool matchesPin(const QSslCertificate& certificate, const QByteArray& pin)
{
	if (certificate.isNull() || pin.size() != 32)
		return false;
	const QByteArray digest = certificate.digest(QCryptographicHash::Sha256);
	if (digest.size() != pin.size())
		return false;
	return CRYPTO_memcmp(digest.constData(), pin.constData(), static_cast<std::size_t>(pin.size())) == 0;
}

}
