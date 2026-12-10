#pragma once

#include <QByteArray>

class QSslCertificate;

// What the room host and the room client share about TLS.

namespace pvs::room {

// Selects Qt's OpenSSL TLS backend (Windows defaults to Schannel). False if it is not there.
bool useOpenSslBackend();

// True when the certificate's SHA-256 digest equals the 32-byte pin. The comparison takes the
// same time wherever the first difference is.
bool matchesPin(const QSslCertificate& certificate, const QByteArray& pin);

}
