#pragma once

#include <cstddef>
#include <cstdint>
#include <string>

// What PVS_Client needs from a connection to a server: whole packets in, whole packets out,
// delivered reliably and in order. ENet (the legacy servers) and TLS over TCP (private rooms)
// both provide that.

// Receives what the transport reports. PVS_Client implements it.
class ClientTransportSink {
public:
	// The connection is up; packets can be sent.
	virtual void transportConnected() = 0;
	// The connection is gone (closed by either side), or an attempt started by open() failed.
	// Reported once per open().
	virtual void transportDisconnected() = 0;
	// One whole packet. The bytes are only valid during the call.
	virtual void transportReceived(const unsigned char* data, std::size_t size) = 0;

protected:
	~ClientTransportSink() = default;
};

class ClientTransport {
public:
	virtual ~ClientTransport() = default;

	void setSink(ClientTransportSink* sink) { m_sink = sink; }

	// Prepares the transport; false if it cannot be used at all.
	virtual bool init() = 0;
	// Starts connecting. Success is reported later through transportConnected(). False when the
	// attempt could not even start (bad address, no resources).
	virtual bool open(const std::string& host, std::uint16_t port) = 0;
	// Closes the connection, reporting transportDisconnected() if one was up. May wait briefly
	// for a graceful close.
	virtual void close() = 0;
	// Delivers pending events to the sink. Called from the client's loop.
	virtual void poll() = 0;
	// Queues one whole packet. False if it could not be queued.
	virtual bool send(const unsigned char* data, std::size_t size) = 0;
	// Port used when the address names none.
	virtual std::uint16_t defaultPort() const = 0;

protected:
	ClientTransportSink* m_sink = nullptr;
};
