#pragma once

#include "FrameCodec.h"
#include "PVS_Transport.h"

#include <QByteArray>
#include <QList>
#include <QPointer>
#include <QSslError>

#include <cstdint>

class QSslSocket;

// The client side of a private room: TLS 1.3 over TCP, framed packets, and the room's
// certificate pinned by the SHA-256 digest from the invite. No certificate authority is
// trusted; a certificate that does not match the pin is never accepted.
//
// Qt's event loop drives the socket (the game loop runs it every few milliseconds), so poll()
// has nothing to do. Every open() that returns true ends with exactly one
// transportDisconnected(), from the peer closing, an error, a refused certificate, or close().
// The transport must not be destroyed from inside one of its own sink callbacks.

namespace pvs::room {

class TlsClientTransport final : public ClientTransport {
public:
	// More than this queued and not yet sent closes the connection.
	static constexpr qint64 kMaxUnsentBytes = 1024 * 1024;

	explicit TlsClientTransport(QByteArray pin);
	~TlsClientTransport() override;
	TlsClientTransport(const TlsClientTransport&) = delete;
	TlsClientTransport& operator=(const TlsClientTransport&) = delete;

	bool init() override;
	bool open(const std::string& host, std::uint16_t port) override;
	void close() override;
	void poll() override { }
	bool send(const unsigned char* data, std::size_t size) override;
	std::uint16_t defaultPort() const override;

	// How long the TCP connect and TLS handshake together may take.
	void setHandshakeTimeout(int ms) { m_handshakeTimeoutMs = ms; }
	bool isOpen() const { return !m_socket.isNull(); }
	bool isUp() const { return m_up; }

	// Which certificate errors are expected from a self-signed room certificate, and so may be
	// set aside when the certificate matches the pin. Public for the tests.
	static bool acceptable(const QList<QSslError>& errors, const QSslCertificate& peer, const QByteArray& pin);

private:
	void sslErrors(std::uint64_t attempt, const QList<QSslError>& errors);
	void encrypted(std::uint64_t attempt);
	void readable(std::uint64_t attempt);
	void lost(std::uint64_t attempt);
	// Detaches and drops the socket, then reports the disconnect.
	void end();

	QByteArray m_pin;
	QPointer<QSslSocket> m_socket;
	FrameDecoder m_decoder;
	std::uint64_t m_attempt = 0; // which open() the socket belongs to
	int m_handshakeTimeoutMs = 10 * 1000;
	bool m_up = false;
	bool m_initialized = false;
};

}
