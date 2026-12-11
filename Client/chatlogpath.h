#pragma once

#include <QDate>
#include <QString>

// The file a chat room's log is appended to: logsDir/<channel>/<date>.txt. The log is the plain
// text players typed, so it is not saved as .html, where a browser would render it. The channel
// name comes from the server, so it goes through sanitizeFileComponent and the file always lands
// in a folder directly under logsDir.
QString chatLogFile(const QString& logsDir, const QString& channel, const QDate& date);
