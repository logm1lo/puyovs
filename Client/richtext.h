#pragma once

#include <QString>

// Turns HTML sent by the server (MOTD) into safe rich text: all markup is dropped, the text is
// escaped, newlines become <br/>, and only http(s) URLs become links. Input is capped at 16 KiB.
QString sanitizeMotd(const QString& html);

// Tooltip text for a string from the server. Qt renders a tooltip as rich text when it looks
// like HTML, so the text is escaped and wrapped in a paragraph that keeps its line breaks.
// Capped at 1 KiB; empty input gives an empty tooltip.
QString plainTextToolTip(const QString& text);
