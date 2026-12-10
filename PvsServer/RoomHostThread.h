#pragma once

#include "TlsRoomHost.h"

#include <QObject>
#include <QString>

#include <memory>

class QThread;

// Runs a TlsRoomHost on a thread of its own, so TLS handshakes (and a flood of them) never run
// in the game's frame loop. The host is only touched on its thread: it is started there with a
// blocking call and deleted there when the thread ends. Log lines arrive on the owner's thread.

namespace pvs::room {

class RoomHostThread final : public QObject {
	Q_OBJECT

public:
	explicit RoomHostThread(QObject* parent = nullptr);
	~RoomHostThread() override;
	RoomHostThread(const RoomHostThread&) = delete;
	RoomHostThread& operator=(const RoomHostThread&) = delete;

	// Starts the room; on failure nothing keeps running and error says why. A running room is
	// stopped first.
	bool start(TlsHostConfig config, QString* error);
	// Closes every connection and ends the thread. Returns once the host is gone.
	void stop();
	bool isRunning() const { return m_thread != nullptr; }
	quint16 port() const { return m_port; }

signals:
	void logMessage(const QString& message);

private:
	std::unique_ptr<QThread> m_thread;
	TlsRoomHost* m_host = nullptr; // lives on m_thread
	quint16 m_port = 0;
};

}
