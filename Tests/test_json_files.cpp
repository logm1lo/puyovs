// Language packs and Settings.json are user files (packs are shared between players).
// jsoncpp throws std::exception subclasses on type mismatches (asInt64() on a string,
// isMember() on an array) and on deep nesting; uncaught, those ended the client at start.
// Every case below either loads with defaults or is refused, and nothing throws.

#include "check.h"

#include "../Client/jsonsafe.h"
#include "../Client/language.h"
#include "../Client/settings.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QTemporaryDir>
#include <cstdio>
#include <cstdlib>
#include <string>

static QString gDataDir;

// settings.cpp reads <data location>/Settings.json; point it at a temp dir.
QString getDataLocation()
{
	return gDataDir;
}

static void writeFile(const QString& path, const QByteArray& data)
{
	QFile f(path);
	if (!f.open(QFile::WriteOnly | QFile::Truncate) || f.write(data) != data.size())
		std::abort(); // a test that cannot write its input must not pass
}

static bool languageSurvives(const QString& path, const QByteArray& data)
{
	writeFile(path, data);
	try {
		Language lang(path);
		(void)lang.realName();
		(void)lang.translate("Main", "Title");
		(void)lang.translate("", "");
		(void)lang.errorString();
		return true;
	} catch (...) {
		return false;
	}
}

static bool settingsSurvive(const QByteArray& data)
{
	writeFile(gDataDir + "/Settings.json", data);
	try {
		Settings s;
		(void)s.integer("account", "defaultcharacter", 2);
		(void)s.boolean("launcher", "checkreleases", true);
		(void)s.string("account", "name", "x");
		(void)s.real("music", "volume", 1.0);
		(void)s.charMap();
		s.setInteger("account", "defaultcharacter", 3);
		s.setCharMap(QStringList() << "a");
		return s.integer("account", "defaultcharacter", 2) == 3;
	} catch (...) {
		return false;
	}
}

int main(int argc, char** argv)
{
	QCoreApplication app(argc, argv);
	QTemporaryDir tmp;
	CHECK(tmp.isValid());
	gDataDir = tmp.path();
	const QString lang = tmp.filePath("lang.json");

	// Language packs
	CHECK(languageSurvives(lang, R"({"LanguageNative": 5, "Main": {"Title": ["x"]}})"));
	CHECK(languageSurvives(lang, R"({"LanguageNative": "x", "Main": [1, 2, 3]})"));
	CHECK(languageSurvives(lang, R"({"Main": "not an object"})"));
	CHECK(languageSurvives(lang, R"(["top", "level", "array"])"));
	CHECK(languageSurvives(lang, R"("just a string")"));
	CHECK(languageSurvives(lang, QByteArray(100000, '[')));
	CHECK(languageSurvives(lang, "{\"a\":" + QByteArray(5000, '[')));
	{
		writeFile(lang, R"({"LanguageNative": "Français", "Main": {"Title": "Titre", "N": 3}})");
		Language l(lang);
		CHECK(l.error() == Language::Error::NoError);
		CHECK(l.realName() == QString::fromUtf8("Fran\xC3\xA7" "ais"));
		CHECK(l.translate("Main", "Title") == "Titre");
		CHECK(l.translate("Main", "N").isEmpty());
	}
	{
		writeFile(lang, R"([1])");
		Language l(lang);
		CHECK(l.error() == Language::Error::JsonError);
	}

	// Settings.json
	CHECK(settingsSurvive(R"({"settings": {"account": {"defaultcharacter": "abc"}}})"));
	CHECK(settingsSurvive(R"({"settings": {"account": {"defaultcharacter": {"x": 1}}}})"));
	CHECK(settingsSurvive(R"({"settings": {"account": [1, 2]}})"));
	CHECK(settingsSurvive(R"({"settings": []})"));
	CHECK(settingsSurvive(R"({"settings": {"characters": [1, {"a": 2}, null]}})"));
	CHECK(settingsSurvive(R"({"settings": {"launcher": {"checkreleases": "yes"}, "music": {"volume": "loud"}}})"));
	CHECK(settingsSurvive(R"([])"));
	CHECK(settingsSurvive(QByteArray(100000, '[')));
	{
		writeFile(gDataDir + "/Settings.json", R"({"settings": {"account": {"defaultcharacter": "abc"}}})");
		Settings s;
		CHECK(s.integer("account", "defaultcharacter", 7) == 7);
	}

	// Saving: Settings.json can hold the login hash. It must be written whole, readable by the user
	// only, and report success. The old code flagged every successful save as an error and never
	// emitted saved().
	{
		const QString path = gDataDir + "/Settings.json";
		writeFile(path, R"({"settings": {}})");
		CHECK(QFile::setPermissions(path, QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ReadGroup | QFileDevice::ReadOther));
		Settings s;
		int savedCount = 0;
		QObject::connect(&s, &Settings::saved, [&savedCount] { ++savedCount; });
		s.setString("account", "password", "0123abcd");
		s.save();
		CHECK(!s.error());
		CHECK(savedCount == 1);
		CHECK(s.exists());
#ifdef Q_OS_UNIX
		const QFileDevice::Permissions others = QFileDevice::ReadGroup | QFileDevice::WriteGroup | QFileDevice::ExeGroup
			| QFileDevice::ReadOther | QFileDevice::WriteOther | QFileDevice::ExeOther;
		CHECK((QFile::permissions(path) & others) == 0);
		CHECK(QFile::permissions(path).testFlags(QFileDevice::ReadOwner | QFileDevice::WriteOwner));
#endif
		Settings again;
		CHECK(!again.error());
		CHECK(again.string("account", "password", "") == "0123abcd");
		CHECK(QDir(gDataDir).entryList(QDir::Files | QDir::Hidden).filter("Settings").size() == 1); // no temp file left

		// A save that cannot happen says so, and leaves no signal behind.
		const QString saveDir = gDataDir;
		gDataDir = saveDir + "/missing";
		s.save();
		CHECK(s.error());
		CHECK(savedCount == 1);
		gDataDir = saveDir;
	}

	// Helpers
	{
		Json::Value root;
		std::string err;
		CHECK(!jsonsafe::parseObject(QByteArray(int(jsonsafe::kMaxDocumentSize) + 1, ' '), root, &err));
		CHECK(jsonsafe::parseObject("\xEF\xBB\xBF{\"a\": 1}", root, &err));
		qint64 v = 0;
		CHECK(jsonsafe::member(root, "a") && jsonsafe::getInt64(*jsonsafe::member(root, "a"), v) && v == 1);
		CHECK(!jsonsafe::member(root["a"], "b"));
	}

	// Every language pack the game ships must load. The parser follows the JSON spec, so a raw
	// tab or newline inside a string (Korean.json had one) makes the whole pack fail.
	{
		const QDir dir(QStringLiteral(PVS_LANGUAGE_DIR));
		const QStringList packs = dir.entryList({ QStringLiteral("*.json") }, QDir::Files);
		CHECK(!packs.isEmpty());
		for (const QString& name : packs) {
			Language pack(dir.filePath(name));
			if (pack.error() != Language::Error::NoError)
				std::fprintf(stderr, "shipped language pack fails to load: %s: %s\n", qPrintable(name), qPrintable(pack.errorString()));
			CHECK(pack.error() == Language::Error::NoError);
		}
	}
	TEST_MAIN_END();
}
