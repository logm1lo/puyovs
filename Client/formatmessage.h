#pragma once

#include <QString>
#include <QStringList>

// Fills printf-style placeholders in a translated string without calling printf.
//
// Language files are plain JSON that users install and share, so their strings must never be
// used as a C format string: a "%s" too many or a "%n" would read or write memory. This walks the
// text and replaces %s, %i, %d and %u, in order, with the given arguments. "%%" becomes "%". Any
// other '%' sequence is copied as is, and placeholders beyond the argument list become empty.
QString formatMessage(const QString& format, const QStringList& args);
