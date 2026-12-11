#include "RoomHostThread.h"

#include <QMetaObject>
#include <QThread>

#include <utility>

namespace pvs::room {

RoomHostThread::RoomHostThread(QObject* parent)
	: QObject(parent)
{
}

RoomHostThread::~RoomHostThread()
{
	stop();
}

bool RoomHostThread::start(TlsHostConfig config, QString* error)
{
	// Blocking calls into the room's thread would deadlock from that thread.
	Q_ASSERT(!m_thread || QThread::currentThread() != m_thread.get());
	stop();

	auto thread = std::make_unique<QThread>();
	thread->setObjectName(QStringLiteral("PuyoVS room"));
	auto* host = new TlsRoomHost(std::move(config));
	host->moveToThread(thread.get());
	// Deleted on its own thread: QThread runs pending deferred deletes when it finishes.
	connect(thread.get(), &QThread::finished, host, &QObject::deleteLater);
	connect(host, &TlsRoomHost::logMessage, this, &RoomHostThread::logMessage, Qt::QueuedConnection);
	thread->start();
	if (!thread->isRunning()) {
		delete host;
		if (error)
			*error = QStringLiteral("the room's thread could not be started");
		return false;
	}

	bool ok = false;
	QString message;
	quint16 port = 0;
	QMetaObject::invokeMethod(
		host, [&] {
			ok = host->start(&message);
			port = host->port();
		},
		Qt::BlockingQueuedConnection);

	m_thread = std::move(thread);
	m_host = host;
	if (!ok) {
		stop();
		if (error)
			*error = message;
		return false;
	}
	m_port = port;
	return true;
}

void RoomHostThread::stop()
{
	if (!m_thread)
		return;
	Q_ASSERT(QThread::currentThread() != m_thread.get());
	// stop() on the host's thread closes every connection before the host is deleted there.
	QMetaObject::invokeMethod(m_host, [host = m_host] { host->stop(); }, Qt::BlockingQueuedConnection);
	m_thread->quit();
	m_thread->wait();
	m_thread.reset();
	m_host = nullptr;
	m_port = 0;
}

}
