#include "jsonsafe.h"

#include <cstring>
#include <exception>
#include <memory>

namespace jsonsafe {

bool parseObject(QByteArray data, Json::Value& root, std::string* errors)
{
	if (data.size() > kMaxDocumentSize) {
		if (errors)
			*errors = "file too large";
		return false;
	}
	if (data.startsWith("\xEF\xBB\xBF"))
		data.remove(0, 3);

	Json::CharReaderBuilder builder;
	builder["stackLimit"] = kMaxDepth;
	builder["collectComments"] = false;
	std::unique_ptr<Json::CharReader> reader(builder.newCharReader());

	Json::Value parsed;
	std::string err;
	try {
		if (!reader->parse(data.constData(), data.constData() + data.size(), &parsed, &err)) {
			if (errors)
				*errors = err;
			return false;
		}
	} catch (const std::exception& e) {
		if (errors)
			*errors = e.what();
		return false;
	}
	if (!parsed.isObject()) {
		if (errors)
			*errors = "top level is not an object";
		return false;
	}
	root = std::move(parsed);
	return true;
}

const Json::Value* member(const Json::Value& parent, const char* key)
{
	if (!parent.isObject())
		return nullptr;
	return parent.find(key, key + strlen(key));
}

bool getString(const Json::Value& v, std::string& out)
{
	if (!v.isString())
		return false;
	out = v.asString();
	return true;
}

bool getBool(const Json::Value& v, bool& out)
{
	if (!v.isBool())
		return false;
	out = v.asBool();
	return true;
}

bool getInt64(const Json::Value& v, qint64& out)
{
	// isInt64() is also true for doubles with an integral value that fits.
	if (!v.isInt64())
		return false;
	out = v.asInt64();
	return true;
}

bool getDouble(const Json::Value& v, double& out)
{
	if (!v.isNumeric())
		return false;
	out = v.asDouble();
	return true;
}

Json::Value& objectMember(Json::Value& parent, const char* key)
{
	if (!parent.isObject())
		parent = Json::Value(Json::objectValue);
	Json::Value& child = parent[key];
	if (!child.isObject())
		child = Json::Value(Json::objectValue);
	return child;
}

}
