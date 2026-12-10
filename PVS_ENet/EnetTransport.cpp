#include "EnetTransport.h"
#include "PVS_Limits.h"

#include <enet/enet.h>

namespace {
// The legacy protocol opens 10 ENet channels and uses only channel 0.
constexpr size_t kEnetChannels = 10;
}

EnetTransport::~EnetTransport()
{
	if (m_peer)
		enet_peer_reset(m_peer);
	if (m_host)
		enet_host_destroy(m_host);
	if (m_enetInitialized)
		enet_deinitialize();
}

bool EnetTransport::init()
{
	if (m_host)
		return true;
	if (!m_enetInitialized) {
		if (!pvs::initializeEnet())
			return false;
		m_enetInitialized = true;
	}
	// A client host with one outgoing connection and no bandwidth limits.
	m_host = enet_host_create(nullptr, 1, kEnetChannels, 0, 0);
	if (!m_host)
		return false;
	pvs::applyHostLimits(m_host);
	return true;
}

bool EnetTransport::open(const std::string& host, std::uint16_t port)
{
	if (!m_host || m_peer)
		return false;
	ENetAddress address {};
	if (enet_address_set_host(&address, host.c_str()) != 0)
		return false;
	address.port = port;
	m_peer = enet_host_connect(m_host, &address, kEnetChannels, 0);
	return m_peer != nullptr;
}

// The connection ended or the attempt failed. Both are reported, as the game has always
// treated a failed connect as a disconnect.
void EnetTransport::lost()
{
	m_peer = nullptr;
	m_up = false;
	if (m_sink)
		m_sink->transportDisconnected();
}

void EnetTransport::close()
{
	if (!m_peer)
		return;
	if (!m_up) {
		// Still connecting: nothing to say goodbye to.
		enet_peer_reset(m_peer);
		m_peer = nullptr;
		return;
	}

	// Wait up to 3 seconds for the server to acknowledge, then drop the connection anyway.
	enet_peer_disconnect(m_peer, 0);
	ENetEvent event;
	while (enet_host_service(m_host, &event, 3000) > 0) {
		if (event.type == ENET_EVENT_TYPE_RECEIVE) {
			enet_packet_destroy(event.packet);
		} else if (event.type == ENET_EVENT_TYPE_DISCONNECT) {
			lost();
			return;
		}
	}
	enet_peer_reset(m_peer);
	lost();
}

void EnetTransport::poll()
{
	if (!m_host)
		return;
	ENetEvent event;
	while (enet_host_service(m_host, &event, 0) > 0) {
		switch (event.type) {
		case ENET_EVENT_TYPE_CONNECT:
			if (event.peer == m_peer && !m_up) {
				m_up = true;
				if (m_sink)
					m_sink->transportConnected();
			} else if (event.peer != m_peer) {
				// Someone connected to us: drop them so they do not hold the host's only slot.
				enet_peer_reset(event.peer);
			}
			break;
		case ENET_EVENT_TYPE_RECEIVE:
			if (event.peer == m_peer && m_up && m_sink)
				m_sink->transportReceived(event.packet->data, event.packet->dataLength);
			enet_packet_destroy(event.packet);
			break;
		case ENET_EVENT_TYPE_DISCONNECT:
			if (event.peer == m_peer)
				lost();
			break;
		default:
			break;
		}
	}
}

bool EnetTransport::send(const unsigned char* data, std::size_t size)
{
	if (!m_peer || !m_up)
		return false;
	ENetPacket* packet = enet_packet_create(data, size, ENET_PACKET_FLAG_RELIABLE);
	if (!packet)
		return false;
	// On failure ENet leaves the packet to the caller.
	if (enet_peer_send(m_peer, 0, packet) < 0) {
		enet_packet_destroy(packet);
		return false;
	}
	enet_host_flush(m_host);
	return true;
}
