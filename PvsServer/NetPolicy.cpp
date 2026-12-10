#include "NetPolicy.h"

#include <QNetworkInterface>

#include <cstdio>

namespace pvs::room {

namespace {

// IPv4-mapped IPv6 (::ffff:a.b.c.d) becomes plain IPv4; everything else is returned as is.
QHostAddress normalized(const QHostAddress& address)
{
	if (address.protocol() == QAbstractSocket::IPv6Protocol) {
		bool ok = false;
		const quint32 v4 = address.toIPv4Address(&ok);
		if (ok)
			return QHostAddress(v4);
	}
	return address;
}

bool inV4(quint32 a, quint32 net, int bits)
{
	const quint32 mask = bits == 0 ? 0 : ~quint32(0) << (32 - bits);
	return (a & mask) == (net & mask);
}

std::string hex(const Q_IPV6ADDR& a, int bytes)
{
	std::string s;
	char part[8];
	for (int i = 0; i < bytes; i += 2) {
		std::snprintf(part, sizeof part, "%02x%02x", a[i], a[i + 1]);
		if (!s.empty())
			s += ':';
		s += part;
	}
	return s;
}

}

bool isAllowedBindAddress(const QHostAddress& input)
{
	const QHostAddress address = normalized(input);
	if (address.isNull())
		return false;
	if (address.protocol() == QAbstractSocket::IPv4Protocol) {
		const quint32 a = address.toIPv4Address();
		return inV4(a, 0x7F000000u, 8) // 127.0.0.0/8
		    || inV4(a, 0x0A000000u, 8) // 10.0.0.0/8
		    || inV4(a, 0xAC100000u, 12) // 172.16.0.0/12
		    || inV4(a, 0xC0A80000u, 16) // 192.168.0.0/16
		    || inV4(a, 0x64400000u, 10); // 100.64.0.0/10
	}
	if (address.protocol() == QAbstractSocket::IPv6Protocol) {
		if (address == QHostAddress(QHostAddress::LocalHostIPv6))
			return true;
		const Q_IPV6ADDR a = address.toIPv6Address();
		if ((a[0] & 0xFE) == 0xFC) // fc00::/7
			return true;
		if (a[0] == 0xFE && (a[1] & 0xC0) == 0x80) // fe80::/10, only usable with its interface
			return !address.scopeId().isEmpty();
	}
	return false;
}

QList<QHostAddress> defaultBindAddresses()
{
	QList<QHostAddress> result;
	const auto interfaces = QNetworkInterface::allInterfaces();
	for (const QNetworkInterface& nic : interfaces) {
		const auto flags = nic.flags();
		if (!flags.testFlag(QNetworkInterface::IsUp) || !flags.testFlag(QNetworkInterface::IsRunning))
			continue;
		const auto entries = nic.addressEntries();
		for (const QNetworkAddressEntry& entry : entries) {
			const QHostAddress ip = entry.ip();
			if (isAllowedBindAddress(ip) && !result.contains(ip))
				result.append(ip);
		}
	}
	return result;
}

std::string addressKey(const QHostAddress& input)
{
	const QHostAddress address = normalized(input);
	if (address.protocol() == QAbstractSocket::IPv4Protocol)
		return address.toString().toStdString();
	if (address.protocol() == QAbstractSocket::IPv6Protocol)
		return hex(address.toIPv6Address(), 8) + "::/64";
	return {};
}

std::string groupKey(const QHostAddress& input)
{
	const QHostAddress address = normalized(input);
	if (address.protocol() == QAbstractSocket::IPv4Protocol) {
		const quint32 a = address.toIPv4Address();
		return QHostAddress(a & 0xFFFFFF00u).toString().toStdString() + "/24";
	}
	if (address.protocol() == QAbstractSocket::IPv6Protocol)
		return hex(address.toIPv6Address(), 6) + "::/48";
	return {};
}

}
