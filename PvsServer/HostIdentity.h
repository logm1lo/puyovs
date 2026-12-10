#pragma once

#include <QByteArray>
#include <QString>

#include <optional>

// The room host's TLS identity: an ECDSA P-256 key and a self-signed certificate, made once and
// kept in a folder of its own. Guests pin the certificate's SHA-256 (it is part of the invite),
// so the identity must never change silently: a missing, damaged, mismatched or exposed file
// is an error for the user to look at, never a reason to make a new identity over it.

namespace pvs::room {

struct HostIdentity {
	QByteArray certificatePem;
	QByteArray privateKeyPem;
	QByteArray fingerprint; // SHA-256 of the DER certificate, 32 bytes

	// 64 lower-case hex digits, as used in invites.
	QString fingerprintHex() const;
};

struct IdentityResult {
	std::optional<HostIdentity> identity;
	bool created = false; // made on this call
	QString error; // set when identity is empty
};

class HostIdentityStore {
public:
	static constexpr const char* kCertificateFile = "host-cert.pem";
	static constexpr const char* kKeyFile = "host-key.pem";
	static constexpr qint64 kMaxFileBytes = 64 * 1024;
	static constexpr int kValidityDays = 10 * 365;

	// Loads the identity from dir, or makes one when the folder holds neither file. The folder
	// is created readable by the user only (0700) and the files 0600. On Unix a folder or key
	// file that others can read, or that belongs to someone else, is refused, as is a symbolic
	// link in place of either.
	static IdentityResult loadOrCreate(const QString& dir);
};

}
