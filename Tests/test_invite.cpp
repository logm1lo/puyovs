// Room invites: pvs://<host>[:<port>][/]#<64 hex digits>, parsed strictly.

#include "../PvsServer/Invite.h"
#include "check.h"

#include <QString>

#include <cstdio>

using pvs::room::formatInvite;
using pvs::room::Invite;
using pvs::room::kDefaultRoomPort;
using pvs::room::parseInvite;

namespace {

const QString kPin = QStringLiteral("00112233445566778899aabbccddeeff00112233445566778899aabbccddeeff");

std::optional<Invite> parse(const QString& s)
{
	return parseInvite(s);
}

void refused(const QString& s)
{
	if (parse(s)) {
		std::fprintf(stderr, "accepted: %s\n", qPrintable(s));
		g_failures++;
	}
}

}

int main()
{
	{
		const auto i = parse(QStringLiteral("pvs://room.example.org#") + kPin);
		CHECK(i.has_value());
		if (i) {
			CHECK(i->host == QStringLiteral("room.example.org"));
			CHECK(i->port == kDefaultRoomPort);
			CHECK(i->pin.size() == 32);
			CHECK(i->pin.toHex() == kPin.toLatin1());
			CHECK(formatInvite(*i) == QStringLiteral("pvs://room.example.org#") + kPin);
		}
	}
	{
		const auto i = parse(QStringLiteral("  pvs://100.101.102.103:5000/#") + kPin.toUpper() + QStringLiteral("\n"));
		CHECK(i.has_value());
		if (i) {
			CHECK(i->host == QStringLiteral("100.101.102.103"));
			CHECK(i->port == 5000);
			CHECK(i->pin.toHex() == kPin.toLatin1());
			CHECK(formatInvite(*i) == QStringLiteral("pvs://100.101.102.103:5000#") + kPin);
			CHECK(parse(formatInvite(*i))->host == i->host);
		}
	}
	{
		const auto i = parse(QStringLiteral("pvs://[FD7A:115C:A1E0::1]:24241#") + kPin);
		CHECK(i.has_value());
		if (i) {
			CHECK(i->host == QStringLiteral("fd7a:115c:a1e0::1"));
			CHECK(i->port == 24241);
			CHECK(formatInvite(*i) == QStringLiteral("pvs://[fd7a:115c:a1e0::1]:24241#") + kPin);
		}
	}
	{
		const auto i = parse(QStringLiteral("pvs://My-PC.Tail1234.ts.net:65535#") + kPin);
		CHECK(i.has_value());
		if (i) {
			CHECK(i->host == QStringLiteral("my-pc.tail1234.ts.net"));
			CHECK(i->port == 65535);
		}
		CHECK(parse(QStringLiteral("pvs://a:1#") + kPin).has_value());
		CHECK(parse(QStringLiteral("pvs://[::1]#") + kPin).has_value());
	}

	// Scheme, structure and characters.
	refused(QString());
	refused(QStringLiteral("pvs://"));
	refused(QStringLiteral("PVS://room.example.org#") + kPin);
	refused(QStringLiteral("https://room.example.org#") + kPin);
	refused(QStringLiteral("room.example.org#") + kPin);
	refused(QStringLiteral("pvs:/room.example.org#") + kPin);
	refused(QStringLiteral("pvs://#") + kPin);
	refused(QStringLiteral("pvs://user@room.example.org#") + kPin);
	refused(QStringLiteral("pvs://user:pass@room.example.org#") + kPin);
	refused(QStringLiteral("pvs://room.example.org/path#") + kPin);
	refused(QStringLiteral("pvs://room.example.org//#") + kPin);
	refused(QStringLiteral("pvs://room.example.org?x=1#") + kPin);
	refused(QStringLiteral("pvs://room.example.org\\#") + kPin);
	refused(QStringLiteral("pvs://room example.org#") + kPin);
	refused(QStringLiteral("pvs://room.example.org #") + kPin);
	refused(QStringLiteral("pvs://room\texample.org#") + kPin);
	refused(QStringLiteral("pvs://röom.example.org#") + kPin);
	refused(QStringLiteral("pvs://xn--rom-bma.example.org:0#") + kPin);

	// Host names.
	refused(QStringLiteral("pvs://-room.example.org#") + kPin);
	refused(QStringLiteral("pvs://room-.example.org#") + kPin);
	refused(QStringLiteral("pvs://room..example.org#") + kPin);
	refused(QStringLiteral("pvs://room.example.org.#") + kPin);
	refused(QStringLiteral("pvs://.example.org#") + kPin);
	refused(QStringLiteral("pvs://room_1.example.org#") + kPin);
	refused(QStringLiteral("pvs://") + QString(64, QLatin1Char('a')) + QStringLiteral(".org#") + kPin);
	{
		QString longName;
		for (int i = 0; i < 4; ++i)
			longName += QString(63, QLatin1Char('a')) + QLatin1Char('.');
		longName += QStringLiteral("org"); // 4 * 64 + 3 = 259 characters
		refused(QStringLiteral("pvs://") + longName + QLatin1Char('#') + kPin);
		QString okName = QString(63, QLatin1Char('a')) + QLatin1Char('.') + QString(63, QLatin1Char('b')) + QLatin1Char('.')
			+ QString(63, QLatin1Char('c')) + QLatin1Char('.') + QString(61, QLatin1Char('d')); // 253
		CHECK(okName.size() == 253);
		CHECK(parse(QStringLiteral("pvs://") + okName + QLatin1Char('#') + kPin).has_value());
	}

	// Numeric hosts are only plain dotted quads.
	refused(QStringLiteral("pvs://1.2.3#") + kPin);
	refused(QStringLiteral("pvs://1.2.3.4.5#") + kPin);
	refused(QStringLiteral("pvs://256.1.1.1#") + kPin);
	refused(QStringLiteral("pvs://01.2.3.4#") + kPin);
	refused(QStringLiteral("pvs://2130706433#") + kPin);
	refused(QStringLiteral("pvs://0x7f.0.0.1#") + kPin);
	refused(QStringLiteral("pvs://127.0.0.0x1#") + kPin);
	refused(QStringLiteral("pvs://room.example.0x#") + kPin);
	refused(QStringLiteral("pvs://room.123#") + kPin);
	CHECK(parse(QStringLiteral("pvs://0x7f.example.org#") + kPin).has_value());
	CHECK(parse(QStringLiteral("pvs://room.0xg#") + kPin).has_value());

	// IPv6 literals.
	refused(QStringLiteral("pvs://::1#") + kPin);
	refused(QStringLiteral("pvs://[::1#") + kPin);
	refused(QStringLiteral("pvs://[fe80::1%eth0]#") + kPin);
	refused(QStringLiteral("pvs://[fe80::1%25eth0]#") + kPin);
	refused(QStringLiteral("pvs://[1.2.3.4]#") + kPin);
	refused(QStringLiteral("pvs://[not:an:address]#") + kPin);
	refused(QStringLiteral("pvs://[::1]x#") + kPin);
	refused(QStringLiteral("pvs://[::1]:#") + kPin);

	// Ports.
	refused(QStringLiteral("pvs://room.example.org:#") + kPin);
	refused(QStringLiteral("pvs://room.example.org:0#") + kPin);
	refused(QStringLiteral("pvs://room.example.org:00080#") + kPin);
	refused(QStringLiteral("pvs://room.example.org:65536#") + kPin);
	refused(QStringLiteral("pvs://room.example.org:70000#") + kPin);
	refused(QStringLiteral("pvs://room.example.org:123456#") + kPin);
	refused(QStringLiteral("pvs://room.example.org:+80#") + kPin);
	refused(QStringLiteral("pvs://room.example.org:-1#") + kPin);
	refused(QStringLiteral("pvs://room.example.org:80:81#") + kPin);

	// The pin.
	refused(QStringLiteral("pvs://room.example.org"));
	refused(QStringLiteral("pvs://room.example.org#"));
	refused(QStringLiteral("pvs://room.example.org#") + kPin.left(63));
	refused(QStringLiteral("pvs://room.example.org#") + kPin + QLatin1Char('0'));
	refused(QStringLiteral("pvs://room.example.org#") + kPin.left(63) + QLatin1Char('g'));
	refused(QStringLiteral("pvs://room.example.org#") + kPin.left(32) + QLatin1Char(' ') + kPin.mid(33));
	refused(QStringLiteral("pvs://room.example.org##") + kPin);
	refused(QStringLiteral("pvs://room.example.org#sha256:") + kPin);

	// Length.
	refused(QStringLiteral("pvs://room.example.org#") + kPin + QString(600, QLatin1Char(' ')) + QLatin1Char('x'));

	TEST_MAIN_END();
}
