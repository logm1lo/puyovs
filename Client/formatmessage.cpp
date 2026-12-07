#include "formatmessage.h"

QString formatMessage(const QString& format, const QStringList& args)
{
	QString out;
	out.reserve(format.size() + 32);
	int next = 0;
	for (int i = 0; i < format.size(); i++) {
		const QChar c = format.at(i);
		if (c != QLatin1Char('%') || i + 1 >= format.size()) {
			out += c;
			continue;
		}
		const QChar spec = format.at(i + 1);
		if (spec == QLatin1Char('%')) {
			out += QLatin1Char('%');
			i++;
		} else if (spec == QLatin1Char('s') || spec == QLatin1Char('i') || spec == QLatin1Char('d') || spec == QLatin1Char('u')) {
			if (next < args.size())
				out += args.at(next);
			next++;
			i++;
		} else {
			out += c;
		}
	}
	return out;
}
