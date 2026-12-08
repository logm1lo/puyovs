#include "chatlogpath.h"
#include "../Puyolib/NetMessage.h"

QString chatLogFile(const QString& logsDir, const QString& channel, const QDate& date)
{
	const std::string folder = ppvs::net::sanitizeFileComponent(channel.toStdString(), "channel");
	return logsDir + QLatin1Char('/') + QString::fromStdString(folder) + QLatin1Char('/')
		+ date.toString(QStringLiteral("yyyy-M-d")) + QStringLiteral(".html");
}
