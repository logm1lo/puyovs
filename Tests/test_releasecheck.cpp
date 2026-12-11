// Tests for the notify-only release check: the JSON comes from the network, so only a release
// page of our own repository may ever be offered to the user.

#include "../Client/releasecheck.h"
#include "check.h"

static const QString kRepo = QStringLiteral("logm1lo/puyovs");

static QByteArray release(const char* tag, const char* url, const char* extra = "")
{
	return QByteArray("{\"tag_name\":\"") + tag + "\",\"html_url\":\"" + url + "\"" + extra + "}";
}

static void testParse()
{
	QString tag;
	QUrl url;
	CHECK(ReleaseCheck::parseLatestRelease(release("v32.1.0", "https://github.com/logm1lo/puyovs/releases/tag/v32.1.0"), kRepo, tag, url));
	CHECK(tag == QLatin1String("v32.1.0"));
	CHECK(url.toString() == QLatin1String("https://github.com/logm1lo/puyovs/releases/tag/v32.1.0"));

	// Anything that is not a release page of this repository is refused.
	CHECK(!ReleaseCheck::parseLatestRelease(release("v99", "http://github.com/logm1lo/puyovs/releases/tag/v99"), kRepo, tag, url));
	CHECK(!ReleaseCheck::parseLatestRelease(release("v99", "https://evil.example/logm1lo/puyovs/releases/x"), kRepo, tag, url));
	CHECK(!ReleaseCheck::parseLatestRelease(release("v99", "https://github.com.evil.example/logm1lo/puyovs/releases/x"), kRepo, tag, url));
	CHECK(!ReleaseCheck::parseLatestRelease(release("v99", "https://user@github.com/logm1lo/puyovs/releases/x"), kRepo, tag, url));
	CHECK(!ReleaseCheck::parseLatestRelease(release("v99", "https://github.com:8443/logm1lo/puyovs/releases/x"), kRepo, tag, url));
	CHECK(!ReleaseCheck::parseLatestRelease(release("v99", "https://github.com/someone/else/releases/x"), kRepo, tag, url));
	CHECK(!ReleaseCheck::parseLatestRelease(release("v99", "file:///etc/passwd"), kRepo, tag, url));
	CHECK(!ReleaseCheck::parseLatestRelease(release("v99", "javascript:alert(1)"), kRepo, tag, url));
	// The prefix check alone let a path climb back out of the repository: a browser opens
	// /logm1lo/puyovs/releases/../../evil/x/... as /evil/x/....
	CHECK(!ReleaseCheck::parseLatestRelease(release("v99", "https://github.com/logm1lo/puyovs/releases/../../evil/x/releases/tag/v99"), kRepo, tag, url));
	CHECK(!ReleaseCheck::parseLatestRelease(release("v99", "https://github.com/logm1lo/puyovs/releases/%2e%2e/%2e%2e/evil/x/releases/tag/v99"), kRepo, tag, url));
	CHECK(!ReleaseCheck::parseLatestRelease(release("v99", "https://github.com/logm1lo/puyovs/releases/%2E%2E/%2E%2E/evil/x"), kRepo, tag, url));
	CHECK(!ReleaseCheck::parseLatestRelease(release("v99", "https://github.com/logm1lo/puyovs/releases/./tag/v99"), kRepo, tag, url));
	CHECK(!ReleaseCheck::parseLatestRelease(release("v99", "https://github.com/logm1lo/puyovs/releases/..%5c..%5cevil"), kRepo, tag, url));

	// Drafts, prereleases, junk.
	CHECK(!ReleaseCheck::parseLatestRelease(release("v99", "https://github.com/logm1lo/puyovs/releases/tag/v99", ",\"prerelease\":true"), kRepo, tag, url));
	CHECK(!ReleaseCheck::parseLatestRelease(release("v99", "https://github.com/logm1lo/puyovs/releases/tag/v99", ",\"draft\":true"), kRepo, tag, url));
	CHECK(!ReleaseCheck::parseLatestRelease("[]", kRepo, tag, url));
	CHECK(!ReleaseCheck::parseLatestRelease("{not json", kRepo, tag, url));
	CHECK(!ReleaseCheck::parseLatestRelease(QByteArray(ReleaseCheck::kMaxResponseSize + 1, ' '), kRepo, tag, url));
	CHECK(!ReleaseCheck::parseLatestRelease(release("", "https://github.com/logm1lo/puyovs/releases/tag/x"), kRepo, tag, url));
}

static void testNewer()
{
	CHECK(ReleaseCheck::isNewer("v32.1.0", "32.0.0"));
	CHECK(ReleaseCheck::isNewer("33", "32.0.0"));
	CHECK(!ReleaseCheck::isNewer("v32.0.0", "32.0.0"));
	CHECK(!ReleaseCheck::isNewer("v31.9", "32.0.0"));
	CHECK(!ReleaseCheck::isNewer("v33-rc1", "32.0.0"));
	CHECK(!ReleaseCheck::isNewer("latest", "32.0.0"));
	CHECK(!ReleaseCheck::isNewer("", "32.0.0"));
}

int main()
{
	testParse();
	testNewer();
	TEST_MAIN_END();
}
