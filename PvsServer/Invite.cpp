#include "Invite.h"

#include <QHostAddress>
#include <QStringList>

namespace pvs::room {

namespace {

const QLatin1String kScheme("pvs://");

bool isLdhChar(QChar c)
{
	const ushort u = c.unicode();
	return (u >= 'a' && u <= 'z') || (u >= 'A' && u <= 'Z') || (u >= '0' && u <= '9') || u == '-';
}

bool isDnsName(const QString& host)
{
	if (host.isEmpty() || host.size() > 253)
		return false;
	const QStringList labels = host.split(QLatin1Char('.'));
	for (const QString& label : labels) {
		if (label.isEmpty() || label.size() > 63)
			return false;
		if (label.front() == QLatin1Char('-') || label.back() == QLatin1Char('-'))
			return false;
		for (QChar c : label) {
			if (!isLdhChar(c))
				return false;
		}
	}
	// A name ending in a number (all digits, or 0x and hex digits) is one the resolver may read
	// as an IPv4 address in another form (inet_aton takes "0x7f.1" and "2130706433"). No real
	// top-level domain looks like that; only a plain dotted quad may name an address.
	const QString& last = labels.back();
	bool digits = true;
	for (QChar c : last)
		digits = digits && c.unicode() >= '0' && c.unicode() <= '9';
	if (digits)
		return false;
	if (last.size() >= 2 && last[0] == QLatin1Char('0') && (last[1] == QLatin1Char('x') || last[1] == QLatin1Char('X'))) {
		bool hex = true;
		for (qsizetype i = 2; i < last.size(); ++i) {
			const ushort u = last[i].unicode();
			hex = hex && ((u >= '0' && u <= '9') || (u >= 'a' && u <= 'f') || (u >= 'A' && u <= 'F'));
		}
		if (hex)
			return false;
	}
	return true;
}

bool isDottedQuad(const QString& host)
{
	const QStringList parts = host.split(QLatin1Char('.'));
	if (parts.size() != 4)
		return false;
	for (const QString& part : parts) {
		if (part.isEmpty() || part.size() > 3 || (part.size() > 1 && part.front() == QLatin1Char('0')))
			return false;
		for (QChar c : part) {
			if (c.unicode() < '0' || c.unicode() > '9')
				return false;
		}
		if (part.toInt() > 255)
			return false;
	}
	return true;
}

std::optional<quint16> parsePort(const QString& text)
{
	if (text.isEmpty() || text.size() > 5 || text.front() == QLatin1Char('0'))
		return std::nullopt;
	int value = 0;
	for (QChar c : text) {
		if (c.unicode() < '0' || c.unicode() > '9')
			return std::nullopt;
		value = value * 10 + (c.unicode() - '0');
	}
	if (value < 1 || value > 65535)
		return std::nullopt;
	return static_cast<quint16>(value);
}

std::optional<QByteArray> parsePin(const QString& text)
{
	if (text.size() != 64)
		return std::nullopt;
	for (QChar c : text) {
		const ushort u = c.unicode();
		if (!((u >= '0' && u <= '9') || (u >= 'a' && u <= 'f') || (u >= 'A' && u <= 'F')))
			return std::nullopt;
	}
	const QByteArray pin = QByteArray::fromHex(text.toLatin1());
	if (pin.size() != 32)
		return std::nullopt;
	return pin;
}

}

bool looksLikeInvite(const QString& text)
{
	return text.trimmed().startsWith(kScheme, Qt::CaseInsensitive);
}

std::optional<Invite> parseInvite(const QString& input)
{
	const QString text = input.trimmed();
	if (text.size() > kMaxInviteLength || !text.startsWith(kScheme, Qt::CaseSensitive))
		return std::nullopt;
	for (QChar c : text) {
		if (c.unicode() <= 0x20 || c.unicode() >= 0x7F)
			return std::nullopt;
	}

	const qsizetype hash = text.indexOf(QLatin1Char('#'));
	if (hash < 0)
		return std::nullopt;
	QString authority = text.mid(kScheme.size(), hash - kScheme.size());
	const std::optional<QByteArray> pin = parsePin(text.mid(hash + 1));
	if (!pin)
		return std::nullopt;
	if (authority.endsWith(QLatin1Char('/')))
		authority.chop(1);
	if (authority.isEmpty() || authority.contains(QLatin1Char('/')) || authority.contains(QLatin1Char('@'))
	    || authority.contains(QLatin1Char('?')) || authority.contains(QLatin1Char('\\')))
		return std::nullopt;

	Invite invite;
	invite.pin = *pin;
	QString portText;
	if (authority.startsWith(QLatin1Char('['))) {
		const qsizetype close = authority.indexOf(QLatin1Char(']'));
		if (close < 0)
			return std::nullopt;
		const QString literal = authority.mid(1, close - 1);
		const QString rest = authority.mid(close + 1);
		if (literal.contains(QLatin1Char('%')))
			return std::nullopt; // no zone ids
		QHostAddress address;
		if (!address.setAddress(literal) || address.protocol() != QAbstractSocket::IPv6Protocol)
			return std::nullopt;
		invite.host = address.toString();
		if (!rest.isEmpty()) {
			if (!rest.startsWith(QLatin1Char(':')))
				return std::nullopt;
			portText = rest.mid(1);
			if (portText.isEmpty())
				return std::nullopt;
		}
	} else {
		const qsizetype colon = authority.indexOf(QLatin1Char(':'));
		QString host = authority;
		if (colon >= 0) {
			host = authority.left(colon);
			portText = authority.mid(colon + 1);
			if (portText.isEmpty())
				return std::nullopt;
		}
		if (isDottedQuad(host))
			invite.host = host;
		else if (isDnsName(host))
			invite.host = host.toLower();
		else
			return std::nullopt;
	}
	if (!portText.isEmpty()) {
		const std::optional<quint16> port = parsePort(portText);
		if (!port)
			return std::nullopt;
		invite.port = *port;
	}
	return invite;
}

QString formatInvite(const Invite& invite)
{
	QString host = invite.host;
	if (host.contains(QLatin1Char(':')))
		host = QLatin1Char('[') + host + QLatin1Char(']');
	QString text = kScheme + host;
	if (invite.port != kDefaultRoomPort)
		text += QLatin1Char(':') + QString::number(invite.port);
	text += QLatin1Char('#') + QString::fromLatin1(invite.pin.toHex());
	return text;
}

}
