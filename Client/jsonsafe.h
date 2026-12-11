#pragma once

#include <QByteArray>
#include <QString>
#include <json/json.h>
#include <string>

// Helpers for JSON that users install or edit (language packs, Settings.json).
//
// jsoncpp throws on deep nesting and when a value has an unexpected type (for example asBool()
// on a string, or operator[] on an array). Uncaught, that ends the program, so a wrongly typed
// language pack crashed the client at start. These helpers never throw.
namespace jsonsafe {

constexpr qint64 kMaxDocumentSize = 4 * 1024 * 1024;
constexpr int kMaxDepth = 64;

// Parses data (a UTF-8 BOM is skipped). Fails for documents over kMaxDocumentSize, nesting
// deeper than kMaxDepth, syntax errors, or a root that is not an object.
bool parseObject(QByteArray data, Json::Value& root, std::string* errors = nullptr);

// Returns parent[key] when parent is an object that has key, otherwise nullptr.
const Json::Value* member(const Json::Value& parent, const char* key);

// Typed reads: return false (and leave out untouched) when the value has another type.
bool getString(const Json::Value& v, std::string& out);
bool getBool(const Json::Value& v, bool& out);
bool getInt64(const Json::Value& v, qint64& out);
bool getDouble(const Json::Value& v, double& out);

// Returns parent[key], first replacing parent and parent[key] with objects if they are not.
Json::Value& objectMember(Json::Value& parent, const char* key);

}
