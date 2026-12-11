#include "language.h"
#include <QApplication>
#include <QDebug>
#include <QDir>
#include <QFile>
#include <QFileSystemWatcher>
#include <QTranslator>
#include "jsonsafe.h"
#include <json/json.h>

// Language
struct LanguagePriv {
	LanguagePriv(QString fn)
		: currentError(Language::Error::NoError)
		, filename(std::move(fn))
	{
	}

	Json::Value langRoot;
	Language::Error currentError;
	QString filename;
	std::string parseErrors;
};

Language::Language(const QString& filename, QObject* parent)
	: QObject(parent)
	, d(new LanguagePriv(filename))
{
	// Get a file handle.
	QFile file(filename);

	// Open file.
	if (!file.open(QFile::ReadOnly)) {
		d->currentError = Error::FileError;
		return;
	}

	// Read data.
	QByteArray data = file.readAll();

	// Handle empty file/file read error.
	if (data.isEmpty()) {
		d->currentError = Error::ReadError;
		return;
	}

	// Parse JSON data. Language packs are shared between players: size and depth limited,
	// object at the top, never throws.
	if (!jsonsafe::parseObject(data, d->langRoot, &d->parseErrors)) {
		d->langRoot = Json::Value(Json::objectValue);
		d->currentError = Error::JsonError;
		return;
	}
}

Language::~Language()
{
	delete d;
}

Language::Error Language::error() const
{
	return d->currentError;
}

QString Language::errorString() const
{
	switch (d->currentError) {
	case Error::NoError:
		return QString("No error.");
	case Error::FileError:
		return QString("An error occured while trying to open the file for reading.");
	case Error::ReadError:
		return QString("An error occured while trying to read the file.");
	case Error::JsonError:
		return QString("An error occured while trying to parse the file.\n").append(QString::fromStdString(d->parseErrors));
	default:
		return QString("An unknown error occured.");
	}
}

QString Language::realName() const
{
	const Json::Value* value = jsonsafe::member(d->langRoot, "LanguageNative");
	std::string name;
	if (value && jsonsafe::getString(*value, name))
		return QString::fromStdString(name);
	return QString();
}

QString Language::fileName() const
{
	return d->filename;
}

QString Language::translate(const QString& section, const QString& key) const
{
	const QByteArray sectionu8 = section.toUtf8();
	const QByteArray keyu8 = key.toUtf8();

	// Wrong types (a section that is not an object, a value that is not a string) are
	// treated as missing: the untranslated text is shown.
	const Json::Value* langSection = jsonsafe::member(d->langRoot, sectionu8.constData());
	const Json::Value* langStr = langSection ? jsonsafe::member(*langSection, keyu8.constData()) : nullptr;
	std::string str;
	if (langStr && jsonsafe::getString(*langStr, str))
		return QString::fromStdString(str);
	return QString();
}

// Translator
class Translator : public QTranslator {
public:
	Translator(LanguageManager* manager)
		: QTranslator(manager)
		, mManager(manager)
	{
	}

	QString translatedmbg(const char* disambiguation) const
	{
		QString d = QString::fromUtf8(disambiguation);
		if (d.contains(':')) {
			QStringList dp = d.split(':');

			if (dp.count() != 2)
				return QString();
			return mManager->translate(dp.at(0), dp.at(1));
		}
		return mManager->translate("Launcher", QString(disambiguation));
	}

	QString translate(const char* /*context*/, const char* sourceText,
		const char* disambiguation = nullptr, [[maybe_unused]] int n = -1) const override
	{
		if (disambiguation != nullptr && strlen(disambiguation) != 0) {
			QString translation = translatedmbg(disambiguation);

			if (translation.isEmpty()) {
				return mManager->translate("Launcher", QString(sourceText));
			}
			return translation;
		}
		return mManager->translate("Launcher", QString(sourceText));
	}

private:
	LanguageManager* mManager;
};

// LanguageManager
LanguageManager::LanguageManager(QObject* parent)
	: QObject(parent)
{
	mFsWatcher = new QFileSystemWatcher(QStringList() << "./Language/", this);
	connect(mFsWatcher, &QFileSystemWatcher::directoryChanged, this, &LanguageManager::refreshLanguageList);
	connect(mFsWatcher, &QFileSystemWatcher::fileChanged, this, &LanguageManager::refreshLanguageList);
	mTranslator = new Translator(this);

	mCurrentLanguage = -1;

	refreshLanguageList();
}

bool LanguageManager::error() const
{
	return mError;
}

QString LanguageManager::errorString()
{
	return mErrorString;
}

int LanguageManager::languageCount() const
{
	return mLanguages.count();
}

Language* LanguageManager::language(int id) const
{
	return mLanguages.at(id);
}

Language* LanguageManager::currentLanguage() const
{
	if (mCurrentLanguage != -1)
		return mLanguages.at(mCurrentLanguage);
	return nullptr;
}

QString LanguageManager::currentLanguageRealName() const
{
	if (mCurrentLanguage != -1)
		return mLanguages.at(mCurrentLanguage)->realName();
	return QString();
}

QString LanguageManager::currentLanguageFileName() const
{
	if (mCurrentLanguage != -1)
		return mLanguages.at(mCurrentLanguage)->fileName();
	return QString();
}

int LanguageManager::currentLanguageIndex() const
{
	return mCurrentLanguage;
}

void LanguageManager::setCurrentLanguageIndex(int id)
{
	mLostLanguage = QString();
	mCurrentLanguage = qBound(-1, id, mLanguages.count() - 1);

	if (qApp) {
		qApp->removeTranslator(mTranslator);
		qApp->installTranslator(mTranslator);
	}

	emit languagesModified();
}

void LanguageManager::setLanguageFromFilename(const QString& filename)
{
	QString fn = filename;

	if (!fn.startsWith("Language/"))
		fn.prepend("Language/");

	for (int i = 0; i < mLanguages.size(); ++i) {
		if (mLanguages[i]->fileName() == fn)
			setCurrentLanguageIndex(i);
	}
}

QString LanguageManager::translate(const QString& section, const QString& key) const
{
	if (mCurrentLanguage != -1)
		return mLanguages.at(mCurrentLanguage)->translate(section, key);
	return QString();
}

void LanguageManager::refreshLanguageList(QString)
{
	qDebug() << "Reloading languages...";

	// Reset error flag.
	mError = false;
	mErrorString = QString();

	// Save current language realname
	QString languageName = currentLanguageRealName();

	// Did we lose the language before? Try to find it next time.
	if (languageName.isEmpty() && !mLostLanguage.isEmpty())
		languageName = mLostLanguage;

	// Delete currently loaded languages.
	foreach (Language* language, mLanguages)
		language->deleteLater();

	// Clear language list.
	mLanguages.clear();

	// Retrieve up-to-date language file list
	QString langDir = QString("Language/");
	QDir dir(langDir, "*.json", QDir::Name, QDir::Files | QDir::Readable);
	QStringList files = dir.entryList();

	// [Qt 4.7+] Reserve list space.
#if QT_VERSION >= 0x040700
	mLanguages.reserve(files.count());
#endif

	// Load languages.
	for (QString file : files) {
		// Add file to fswatch
		mFsWatcher->addPath(langDir + file);
		mLanguages.append(new Language(langDir + file, this));
	}

	// Determine if any loads failed.
	QList<Language*> loadFailures;
	for (Language* language : mLanguages) {
		if (language->error() != Language::Error::NoError) {
			loadFailures.append(language);
		}
	}

	bool lostLanguage = false;

	// Try to determine current language again.
	if (!languageName.isEmpty()) {
		mCurrentLanguage = -1;
		for (int i = 0; i < mLanguages.count(); ++i) {
			Language* language = mLanguages.at(i);

			if (language->realName() == languageName)
				mCurrentLanguage = i;
		}
		if (mCurrentLanguage == -1) {
			mLostLanguage = languageName;
			lostLanguage = true;
		}
	}

	// Ensure old id was in range.
	else
		mCurrentLanguage = qBound(-1, mCurrentLanguage, mLanguages.count() - 1);

	// Construct error message
	if (loadFailures.count() > 0) {
		mErrorString = QString("One or more language files failed to load:");

		foreach (Language* language, loadFailures) {
			mErrorString.append("\n\n").append(language->realName()).append(":\n");
			mErrorString.append(language->errorString());
		}

		if (lostLanguage) {
			mErrorString.append("\n\nAlso, the language you were using, ").append(languageName).append(", was lost.\n");
			mErrorString.append("It will be reloaded if found again.");
		}

		mError = true;
	} else if (lostLanguage) {
		mErrorString.append("The language you were using, ").append(languageName).append(", was lost.\n");
		mErrorString.append("It will be reloaded if found again.");

		mError = true;
	}

	if (!lostLanguage)
		mLostLanguage = QString();

	emit languagesModified();

	if (qApp) {
		qApp->removeTranslator(mTranslator);
		qApp->installTranslator(mTranslator);
	}
}
