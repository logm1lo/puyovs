#pragma once

#include <QString>

// Turns HTML sent by the server (MOTD) into safe rich text: all markup is dropped, the text is
// escaped, newlines become <br/>, and only http(s) URLs become links. Input is capped at 16 KiB.
QString sanitizeMotd(const QString& html);
