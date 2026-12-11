#pragma once

#include <QHostAddress>
#include <QList>

#include <string>

// Where a private room may listen, and how its connections are grouped for the login limits.

namespace pvs::room {

// True for addresses that are not reachable from the internet at large: loopback, the RFC 1918
// private ranges, 100.64.0.0/10 (carrier-grade NAT, and the range Tailscale and NetBird hand
// out), IPv6 unique local fc00::/7, and IPv6 link-local fe80::/10 with a scope id. IPv4-mapped
// IPv6 addresses are judged as IPv4. The unspecified address (listen everywhere), multicast,
// broadcast and every other address are false.
bool isAllowedBindAddress(const QHostAddress& address);

// The addresses of this machine's interfaces that are up and running and allowed above,
// loopback included. A room listens on these unless told otherwise.
QList<QHostAddress> defaultBindAddresses();

// The keys RoomServer::opened() takes. addressKey: the IPv4 address, or the IPv6 /64 (one host
// usually holds a whole /64). groupKey: the IPv4 /24, or the IPv6 /48. IPv4-mapped peers count
// as IPv4.
std::string addressKey(const QHostAddress& peer);
std::string groupKey(const QHostAddress& peer);

}
