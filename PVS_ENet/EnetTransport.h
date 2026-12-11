#pragma once

#include "PVS_Transport.h"

struct _ENetHost;
struct _ENetPeer;

// The legacy transport: ENet over UDP, everything reliable on channel 0, unencrypted.
class EnetTransport final : public ClientTransport {
public:
	static constexpr std::uint16_t kDefaultPort = 2424;

	EnetTransport() = default;
	~EnetTransport() override;
	EnetTransport(const EnetTransport&) = delete;
	EnetTransport& operator=(const EnetTransport&) = delete;

	bool init() override;
	bool open(const std::string& host, std::uint16_t port) override;
	void close() override;
	void poll() override;
	bool send(const unsigned char* data, std::size_t size) override;
	std::uint16_t defaultPort() const override { return kDefaultPort; }

private:
	void lost();

	_ENetHost* m_host = nullptr;
	_ENetPeer* m_peer = nullptr; // set while connecting or connected
	bool m_up = false; // connected, transportConnected() reported
	bool m_enetInitialized = false;
};
