// Chat logs are saved under a folder named after the channel, and channel names come from the
// server: the log must always land in a folder directly under the logs folder.

#include "../Client/chatlogpath.h"
#include "../Puyolib/NetMessage.h"
#include "check.h"

static bool directlyUnder(const QString& logsDir, const QString& file)
{
	if (!file.startsWith(logsDir + "/") || file.contains(".."))
		return false;
	const QString rest = file.mid(logsDir.size() + 1); // <folder>/<date>.html
	return rest.count('/') == 1 && !rest.contains('\\') && !rest.contains(':');
}

int main()
{
	const QString logs = "/home/u/PuyoVS/User/Logs";
	const QDate day(2026, 12, 8);

	CHECK(chatLogFile(logs, "FreePlay", day) == logs + "/FreePlay/2026-12-8.html");
	CHECK(chatLogFile(logs, "Free Play", day) == logs + "/Free_Play/2026-12-8.html");
	CHECK(chatLogFile(logs, "", day) == logs + "/channel/2026-12-8.html");

	const char* const hostile[] = {
		"../../../.config/autostart", "..", "../..", "/etc", "C:\\Windows\\Start Menu",
		"\\\\host\\share", "//host/share", "a/../../b", "NUL", "x\ny"
	};
	for (const char* name : hostile)
		CHECK(directlyUnder(logs, chatLogFile(logs, QString::fromUtf8(name), day)));

	// The default fallback for player names is unchanged.
	CHECK(ppvs::net::sanitizeFileComponent("") == "player");
	TEST_MAIN_END();
}
