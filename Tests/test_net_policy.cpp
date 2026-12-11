// Where a private room may listen (never a public address by default), and the keys its
// connections are grouped by.

#include "../PvsServer/NetPolicy.h"
#include "check.h"

#include <QCoreApplication>
#include <QHostAddress>

#include <cstdio>

using pvs::room::addressKey;
using pvs::room::defaultBindAddresses;
using pvs::room::groupKey;
using pvs::room::isAllowedBindAddress;

namespace {

bool allowed(const char* text)
{
	const QHostAddress a { QString::fromLatin1(text) };
	if (a.isNull()) {
		std::fprintf(stderr, "not an address: %s\n", text);
		g_failures++;
		return false;
	}
	return isAllowedBindAddress(a);
}

void expect(const char* text, bool want)
{
	if (allowed(text) != want) {
		std::fprintf(stderr, "%s: expected %s\n", text, want ? "allowed" : "refused");
		g_failures++;
	}
}

}

int main(int argc, char** argv)
{
	QCoreApplication app(argc, argv);

	// Each allowed range, at both ends, and the addresses just outside.
	for (const char* a : { "127.0.0.1", "127.255.255.254", "10.0.0.0", "10.255.255.255", "172.16.0.1",
	         "172.31.255.255", "192.168.0.1", "192.168.255.254", "100.64.0.1", "100.127.255.255",
	         "::1", "fc00::1", "fd12:3456:789a::1", "fdff:ffff:ffff:ffff:ffff:ffff:ffff:ffff",
	         "fe80::1%1", "febf::1%1", "::ffff:192.168.1.10", "::ffff:127.0.0.1" })
		expect(a, true);
	for (const char* a : { "9.255.255.255", "11.0.0.0", "172.15.255.255", "172.32.0.0", "192.167.255.255",
	         "192.169.0.0", "100.63.255.255", "100.128.0.0", "128.0.0.1", "126.255.255.255",
	         "8.8.8.8", "1.1.1.1", "0.0.0.0", "255.255.255.255", "224.0.0.1", "169.254.1.1",
	         "::", "fbff::1", "fe00::1", "fe80::1", "fec0::1%1", "2001:db8::1", "2606:4700::1111", "ff02::1",
	         "::ffff:8.8.8.8", "::ffff:0.0.0.0" })
		expect(a, false);
	CHECK(!isAllowedBindAddress(QHostAddress()));
	CHECK(!isAllowedBindAddress(QHostAddress(QHostAddress::Any)));
	CHECK(!isAllowedBindAddress(QHostAddress(QHostAddress::AnyIPv6)));

	// Every default address is allowed; loopback is among them.
	const QList<QHostAddress> defaults = defaultBindAddresses();
	CHECK(!defaults.isEmpty());
	for (const QHostAddress& a : defaults)
		CHECK(isAllowedBindAddress(a));
	CHECK(defaults.contains(QHostAddress(QHostAddress::LocalHost)) || defaults.contains(QHostAddress(QHostAddress::LocalHostIPv6)));

	// Keys.
	const QHostAddress v4(QStringLiteral("203.0.113.77"));
	CHECK(addressKey(v4) == "203.0.113.77");
	CHECK(groupKey(v4) == "203.0.113.0/24");
	const QHostAddress mapped(QStringLiteral("::ffff:203.0.113.77"));
	CHECK(addressKey(mapped) == addressKey(v4));
	CHECK(groupKey(mapped) == groupKey(v4));
	const QHostAddress v6(QStringLiteral("2001:db8:aaaa:bbbb:cccc:dddd:eeee:ffff"));
	CHECK(addressKey(v6) == "2001:0db8:aaaa:bbbb::/64");
	CHECK(groupKey(v6) == "2001:0db8:aaaa::/48");
	// Two hosts in one /64 share the address key; two /64s in one /48 share the group only.
	CHECK(addressKey(QHostAddress(QStringLiteral("2001:db8:aaaa:bbbb::1"))) == addressKey(QHostAddress(QStringLiteral("2001:db8:aaaa:bbbb::2"))));
	CHECK(addressKey(QHostAddress(QStringLiteral("2001:db8:aaaa:1::1"))) != addressKey(QHostAddress(QStringLiteral("2001:db8:aaaa:2::1"))));
	CHECK(groupKey(QHostAddress(QStringLiteral("2001:db8:aaaa:1::1"))) == groupKey(QHostAddress(QStringLiteral("2001:db8:aaaa:2::1"))));
	// An IPv4 key can never equal an IPv6 one.
	CHECK(groupKey(QHostAddress(QStringLiteral("10.0.0.1"))) != groupKey(QHostAddress(QStringLiteral("a00::1"))));
	CHECK(addressKey(QHostAddress()).empty() && groupKey(QHostAddress()).empty());

	TEST_MAIN_END();
}
