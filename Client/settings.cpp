#include "settings.h"
#include <QByteArray>
#include <QDir>
#include <QSaveFile>

#include "common.h"
#include "jsonsafe.h"

Settings::Settings(QObject* parent)
	: QObject(parent)
{
	mError = false;

	// Get a file handle.
	QString settingsFile = getDataLocation() + "/Settings.json";
	QFile file(settingsFile);

	// Open file.
	if (!file.open(QFile::ReadOnly)) {
		mExists = false;
		return;
	}
	mExists = true;

	// Read data.
	QByteArray data = file.readAll();
	file.close();

	// Handle empty file/file read error.
	if (data.isEmpty()) {
		mError = true;
		return;
	}

	// Parse JSON data (size and depth limited, object at the top, never throws).
	if (!jsonsafe::parseObject(data, mSettingsRoot)) {
		mSettingsRoot = Json::Value(Json::objectValue);
		mError = true;
		return;
	}
}

QStringList Settings::charMap()
{
	const Json::Value* settings = jsonsafe::member(mSettingsRoot, "settings");
	const Json::Value* value = settings ? jsonsafe::member(*settings, "characters") : nullptr;
	if (!value || !value->isArray())
		return QStringList();

	QStringList charList;
	const Json::ArrayIndex numElements = std::min<Json::ArrayIndex>(value->size(), 64);
	for (Json::ArrayIndex i = 0; i < numElements; ++i) {
		std::string name;
		charList.append(jsonsafe::getString((*value)[i], name) ? QString::fromStdString(name) : QString());
	}

	return charList;
}

void Settings::setCharMap(const QStringList& map)
{
	Json::Value value = Json::Value(Json::arrayValue);

	int mapSize = map.size();

	for (int i = 0; i < mapSize; ++i) {
		value.append(Json::Value(map.at(i).toStdString()));
	}

	jsonsafe::objectMember(mSettingsRoot, "settings")["characters"] = value;
}

bool Settings::getValue(const QString& section, const QString& key, Json::Value& out)
{
	std::string sectionstd = section.toStdString();
	std::string keystd = key.toStdString();

	const Json::Value* settings = jsonsafe::member(mSettingsRoot, "settings");
	const Json::Value* sectionValue = settings ? jsonsafe::member(*settings, sectionstd.c_str()) : nullptr;
	const Json::Value* value = sectionValue ? jsonsafe::member(*sectionValue, keystd.c_str()) : nullptr;
	if (!value)
		return false;

	out = *value;
	return true;
}

void Settings::setValue(const QString& section, const QString& key, Json::Value in)
{
	std::string sectionstd = section.toStdString();
	std::string keystd = key.toStdString();

	jsonsafe::objectMember(jsonsafe::objectMember(mSettingsRoot, "settings"), sectionstd.c_str())[keystd] = in;
}

QString Settings::string(const QString& section, const QString& key, const QString& defValue)
{
	Json::Value value = Json::Value(Json::nullValue);

	getValue(section, key, value);

	// A missing value, or one of the wrong type, is replaced by the default.
	std::string str;
	if (!jsonsafe::getString(value, str)) {
		setString(section, key, defValue);
		return defValue;
	}

	return QString::fromStdString(str);
}

void Settings::setString(const QString& section, const QString& key, const QString& value)
{
	std::string valuestd = value.toStdString();

	setValue(section, key, Json::Value(valuestd));
}

bool Settings::boolean(const QString& section, const QString& key, bool defValue)
{
	Json::Value value = Json::Value(Json::nullValue);

	getValue(section, key, value);

	bool b = defValue;
	if (!jsonsafe::getBool(value, b)) {
		setBoolean(section, key, defValue);
		return defValue;
	}

	return b;
}

void Settings::setBoolean(const QString& section, const QString& key, bool value)
{
	setValue(section, key, Json::Value(value));
}

qint64 Settings::integer(const QString& section, const QString& key, qint64 defValue)
{
	Json::Value value = Json::Value(Json::nullValue);

	getValue(section, key, value);

	qint64 i = defValue;
	if (!jsonsafe::getInt64(value, i)) {
		setInteger(section, key, defValue);
		return defValue;
	}

	return i;
}

void Settings::setInteger(const QString& section, const QString& key, qint64 value)
{
	setValue(section, key, Json::Value(Json::Int64(value)));
}

qreal Settings::real(const QString& section, const QString& key, qreal defValue)
{
	Json::Value value = Json::Value(Json::nullValue);

	getValue(section, key, value);

	double d = defValue;
	if (!jsonsafe::getDouble(value, d)) {
		setReal(section, key, defValue);
		return defValue;
	}

	return d;
}

void Settings::setReal(const QString& section, const QString& key, qreal value)
{
	setValue(section, key, Json::Value(value));
}

void Settings::save()
{
	// Settings.json can hold the login hash (see CredentialStore), so only the user may read it.
	// QSaveFile writes a temporary file and renames it over the old one, so a crash or a full disk
	// never leaves a cut-off file behind.
	QSaveFile file(getDataLocation() + "/Settings.json");

	mError = true;
	if (!file.open(QIODevice::WriteOnly)) {
		return;
	}
	// Before any data is written; also replaces the mode of an older, world-readable file.
	if (!file.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner)) {
		return;
	}

	Json::StyledWriter writer;
	const QByteArray data = QString::fromStdString(writer.write(mSettingsRoot)).toUtf8();
	if (file.write(data) != data.size() || !file.commit()) {
		return;
	}

	mError = false;
	mExists = true;
	emit saved();
}

bool Settings::exists() const
{
	return mExists;
}

bool Settings::error() const
{
	return mError;
}
