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
	TEST_MAIN_END();
}
