// Fuzzes the parser for the GitHub "latest release" response (notify-only update check).

#include "../Client/releasecheck.h"

#include <QByteArray>
#include <QString>
#include <QUrl>

#include <cstddef>
#include <cstdint>

extern "C" int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size)
{
	if (size > static_cast<size_t>(ReleaseCheck::kMaxResponseSize))
		return 0;
	const QByteArray json(reinterpret_cast<const char*>(data), static_cast<int>(size));
	QString tag;
	QUrl url;
	if (!ReleaseCheck::parseLatestRelease(json, QStringLiteral("logm1lo/puyovs"), tag, url))
		return 0;

	// Only release pages of the configured repository, over https, with a short tag.
	if (url.scheme() != QLatin1String("https") || url.host() != QLatin1String("github.com"))
		__builtin_trap();
	if (!url.path().startsWith(QLatin1String("/logm1lo/puyovs/releases/")))
		__builtin_trap();
	if (!url.userInfo().isEmpty() || url.port() != -1)
		__builtin_trap();
	if (tag.isEmpty() || tag.size() > 64)
		__builtin_trap();
	(void)ReleaseCheck::isNewer(tag, QStringLiteral("32.0.0"));
	return 0;
}
