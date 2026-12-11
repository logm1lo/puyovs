#include "AnimationScript.h"

#include <QByteArray>
#include <QFile>
#include <QFileInfo>
#include <QString>
#include <QXmlStreamReader>

#include <climits>
#include <cstring>
#include <locale>
#include <sstream>

namespace ppvs {

const std::string* ScriptElement::attribute(const char* key) const
{
	for (const auto& [k, v] : attributes) {
		if (k == key)
			return &v;
	}
	return nullptr;
}

bool ScriptElement::intAttribute(const char* key, int& out) const
{
	const std::string* v = attribute(key);
	if (!v)
		return false;
	std::istringstream ss(*v);
	ss.imbue(std::locale::classic());
	long long n = 0;
	if (!(ss >> n))
		n = 0;
	// +-2^24 converts to float and back exactly; Animation passes these through float setters.
	constexpr long long kLimit = 1LL << 24;
	out = static_cast<int>(n < -kLimit ? -kLimit : (n > kLimit ? kLimit : n));
	return true;
}

bool ScriptElement::doubleAttribute(const char* key, double& out) const
{
	const std::string* v = attribute(key);
	if (!v)
		return false;
	std::istringstream ss(*v);
	ss.imbue(std::locale::classic());
	double d = 0;
	if (!(ss >> d))
		d = 0;
	out = d;
	return true;
}

const ScriptElement* ScriptElement::firstChild(const char* childName) const
{
	for (const ScriptElement& c : children) {
		if (c.name == childName)
			return &c;
	}
	return nullptr;
}

namespace {

std::string trimmed(const QString& s)
{
	return s.trimmed().toStdString();
}

bool fail(std::string* error, const std::string& message)
{
	if (error)
		*error = message;
	return false;
}

template <typename Input>
bool parseWith(const Input& input, ScriptElement& root, std::string* error)
{
	QXmlStreamReader xml(input);
	xml.setNamespaceProcessing(false);

	ScriptElement doc;
	bool haveRoot = false;
	// Open elements, innermost last. Only the innermost element's children vector grows, so the
	// pointers to the outer elements stay valid.
	std::vector<ScriptElement*> open;
	std::vector<QString> pendingText;
	std::size_t elements = 0;

	while (!xml.atEnd()) {
		switch (xml.readNext()) {
		case QXmlStreamReader::DTD:
			// No DTDs: no custom entities, no external references.
			return fail(error, "DTD not allowed");
		case QXmlStreamReader::EntityReference:
			return fail(error, "entity reference not allowed");
		case QXmlStreamReader::StartElement: {
			if (static_cast<int>(open.size()) >= script::kMaxDepth)
				return fail(error, "nested too deeply");
			if (++elements > script::kMaxElements)
				return fail(error, "too many elements");
			const QXmlStreamAttributes attrs = xml.attributes();
			if (static_cast<std::size_t>(attrs.size()) > script::kMaxAttributes)
				return fail(error, "too many attributes");

			ScriptElement* el;
			if (open.empty()) {
				if (haveRoot)
					return fail(error, "more than one document element");
				haveRoot = true;
				el = &doc;
			} else {
				open.back()->children.emplace_back();
				el = &open.back()->children.back();
			}
			el->name = xml.name().toString().toStdString();
			el->attributes.reserve(static_cast<std::size_t>(attrs.size()));
			for (const QXmlStreamAttribute& a : attrs) {
				if (static_cast<std::size_t>(a.value().size()) > script::kMaxTextLength)
					return fail(error, "attribute value too long");
				el->attributes.emplace_back(a.name().toString().toStdString(), a.value().toString().toStdString());
			}
			open.push_back(el);
			pendingText.emplace_back();
			break;
		}
		case QXmlStreamReader::EndElement:
			if (!open.empty()) {
				open.back()->text = trimmed(pendingText.back());
				open.pop_back();
				pendingText.pop_back();
			}
			break;
		case QXmlStreamReader::Characters:
			// Indentation between child elements is not text; counting it would make a large
			// <init> block hit the text limit.
			if (!pendingText.empty() && !xml.isWhitespace()) {
				QString& t = pendingText.back();
				if (static_cast<std::size_t>(t.size()) + static_cast<std::size_t>(xml.text().size()) > script::kMaxTextLength)
					return fail(error, "text too long");
				t += xml.text();
			}
			break;
		default:
			break;
		}
	}
	if (xml.hasError())
		return fail(error, xml.errorString().toStdString() + " at line " + std::to_string(xml.lineNumber()));
	if (!haveRoot)
		return fail(error, "no document element");
	root = std::move(doc);
	return true;
}

}

bool parseAnimationScript(const char* data, std::size_t size, ScriptElement& root, std::string* error)
{
	if (!data || size == 0)
		return fail(error, "empty file");
	if (size > script::kMaxFileSize)
		return fail(error, "file too large");

	const QByteArray bytes(data, static_cast<int>(size));
	std::string firstError;
	if (parseWith(bytes, root, &firstError))
		return true;

	// Valid UTF-8 means the first error was real. Otherwise retry as Latin-1 (TinyXML passed
	// legacy bytes through, so packs with Shift-JIS or Latin-1 comments used to load).
	if (QString::fromUtf8(bytes).toUtf8() == bytes)
		return fail(error, firstError);
	QString latin1 = QString::fromLatin1(bytes);
	if (latin1.startsWith(QLatin1String("<?xml"))) {
		// The declaration may name an encoding; the text is already decoded, so drop it.
		const int end = latin1.indexOf(QLatin1String("?>"));
		if (end > 0)
			latin1.remove(0, end + 2);
	}
	if (parseWith(latin1, root, error))
		return true;
	return fail(error, firstError);
}

bool loadAnimationScript(const std::string& pathU8, ScriptElement& root, std::string* error)
{
	const QString path = QString::fromUtf8(pathU8.c_str());
	const QFileInfo info(path);
	if (!info.isFile())
		return fail(error, "not a file");
	QFile file(path);
	if (!file.open(QFile::ReadOnly))
		return fail(error, "cannot open");
	// Read one byte past the limit instead of trusting size(): the file can change underneath.
	const QByteArray data = file.read(static_cast<qint64>(script::kMaxFileSize) + 1);
	if (static_cast<std::size_t>(data.size()) > script::kMaxFileSize)
		return fail(error, "file too large");
	return parseAnimationScript(data.constData(), static_cast<std::size_t>(data.size()), root, error);
}

}
