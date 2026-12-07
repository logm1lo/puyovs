// Stand-in for Client/settings.cpp so small tests do not need the whole client.

#include "../Client/settings.h"

Settings::Settings(QObject* parent)
	: QObject(parent)
	, mExists(false)
	, mError(false)
{
}

QString Settings::string(const QString&, const QString&, const QString& defValue) { return defValue; }
void Settings::setString(const QString&, const QString&, const QString&) { }
void Settings::save() { }
