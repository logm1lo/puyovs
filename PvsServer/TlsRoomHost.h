#pragma once

#include "FrameCodec.h"
#include "HostIdentity.h"
#include "Invite.h"
#include "RoomServer.h"

#include <QElapsedTimer>
#include <QHostAddress>
#include <QList>
#include <QObject>
#include <QPointer>
#include <QSslConfiguration>

#include <map>
#include <memory>
#include <random>
#include <vector>

class QSslSocket;
class QTcpServer;
class QTimer;

// A private room on TLS 1.3 over TCP: one listener per address, a FrameDecoder per connection,
// and a RoomServer behind them. Limits apply before any TLS work is done: how many handshakes
// may run at once, in total and per address, and how long one may take. After the handshake,
// RoomServer's own login limits apply.

namespace pvs::room {

struct TlsHostConfig {
	QList<QHostAddress> addresses; // where to listen; see isAllowedBindAddress
	quint16 port = kDefaultRoomPort; // 0: any free port (the first listener's is reused for the others)
	bool allowPublic = false; // listen on addresses isAllowedBindAddress refuses
	RoomConfig room;
	HostIdentity identity;
	int maxHandshakes = 64;
	int maxHandshakesPerAddress = 4;
	int maxHandshakesPerGroup = 16; // an IPv4 /24 or IPv6 /48 (see groupKey)
	qint64 handshakeTimeoutMs = 10 * 1000;
	std::uint32_t evictionSeed = 0; // 0: seeded from std::random_device; tests fix it
	qint64 maxUnsentBytes = 1024 * 1024; // a connection that falls further behind is closed
	int tickMs = 1000;
	bool verbose = false; // log peer addresses
};

class TlsRoomHost final : public QObject, private RoomServer::Output {
	Q_OBJECT

public:
	explicit TlsRoomHost(TlsHostConfig config, QObject* parent = nullptr);
	~TlsRoomHost() override;
	TlsRoomHost(const TlsRoomHost&) = delete;
	TlsRoomHost& operator=(const TlsRoomHost&) = delete;

	// Opens every listener; on any failure none stays open and error says why.
	bool start(QString* error);
	void stop();
	bool isListening() const { return !m_listeners.empty(); }
	// The port in use (the same on every address).
	quint16 port() const { return m_port; }
	const RoomServer& room() const { return *m_room; }
	std::size_t connectionCount() const { return m_conns.size(); }

signals:
	void logMessage(const QString& message);

private:
	struct Connection {
		QPointer<QSslSocket> socket;
		QHostAddress peer;
		std::string addressKey;
		std::string groupKey;
		FrameDecoder decoder;
		qint64 openedMs = 0;
		bool encrypted = false;
		bool closing = false; // being torn down; RoomServer has forgotten it or will be told
	};

	// RoomServer::Output. Neither calls back into the room.
	void send(ConnId conn, const unsigned char* data, std::size_t size) override;
	void close(ConnId conn) override;

	void incoming(qintptr descriptor);
	void handshakeDone(ConnId id);
	void readable(ConnId id);
	// The connection went away or must go: tell the room (if it knew it) and tear it down.
	void lost(ConnId id);
	// Detaches and closes the socket; the entry goes on the next turn of the event loop.
	void teardown(ConnId id);
	void tick();
	void log(const QString& message);

	TlsHostConfig m_config;
	QSslConfiguration m_tls;
	std::unique_ptr<RoomServer> m_room;
	std::vector<std::unique_ptr<QTcpServer>> m_listeners;
	std::map<ConnId, Connection> m_conns;
	ConnId m_nextConn = 1;
	quint16 m_port = 0;
	QElapsedTimer m_clock;
	std::mt19937 m_rng;
	QTimer* m_ticker = nullptr;
};

}
