// Stand-in for Client/settings.cpp so small tests do not need the whole client.

#include "../Client/settings.h"

#include <QHash>

// Values live in memory for the life of the test, shared by every Settings object.
static QHash<QString, QString>& stubValues()
{
	static QHash<QString, QString> values;
	return values;
}

Settings::Settings(QObject* parent)
	: QObject(parent)
	, mExists(false)
	, mError(false)
{
}

QString Settings::string(const QString& group, const QString& key, const QString& defValue)
{
	return stubValues().value(group + QLatin1Char('/') + key, defValue);
}
void Settings::setString(const QString& group, const QString& key, const QString& value)
{
	stubValues().insert(group + QLatin1Char('/') + key, value);
}
void Settings::save() { }
