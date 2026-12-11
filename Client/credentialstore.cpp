#include "credentialstore.h"
#include "settings.h"

#include <QDebug>

#ifdef PVS_HAVE_KEYCHAIN
#include <QEventLoop>
#include QTKEYCHAIN_HEADER
#endif

namespace {

// Builds without QtKeychain have no keychain at all.
class NoBackend final : public CredentialBackend {
public:
	ReadResult read(const QString&, QString&) override { return ReadResult::Unavailable; }
	bool write(const QString&, const QString&) override { return false; }
	bool remove(const QString&) override { return false; }
	QString errorString() const override { return QStringLiteral("built without QtKeychain"); }
};

#ifdef PVS_HAVE_KEYCHAIN
const char* const kService = "PuyoVS";

class KeychainBackend final : public CredentialBackend {
public:
	ReadResult read(const QString& key, QString& value) override
	{
		QKeychain::ReadPasswordJob job(QString::fromLatin1(kService));
		job.setKey(key);
		run(job);
		if (job.error() == QKeychain::NoError) {
			value = job.textData();
			return ReadResult::Ok;
		}
		if (job.error() == QKeychain::EntryNotFound)
			return ReadResult::NotFound;
		return ReadResult::Unavailable;
	}

	bool write(const QString& key, const QString& value) override
	{
		QKeychain::WritePasswordJob job(QString::fromLatin1(kService));
		job.setKey(key);
		job.setTextData(value);
		return run(job);
	}

	bool remove(const QString& key) override
	{
		QKeychain::DeletePasswordJob job(QString::fromLatin1(kService));
		job.setKey(key);
		return run(job) || job.error() == QKeychain::EntryNotFound;
	}

	QString errorString() const override { return m_error; }

private:
	// QtKeychain jobs are asynchronous; the login flow needs the value right away, so wait for
	// the job in a local event loop. Keychain calls are rare (startup and login).
	template <typename Job>
	bool run(Job& job)
	{
		job.setAutoDelete(false);
		QEventLoop loop;
		QObject::connect(&job, &QKeychain::Job::finished, &loop, &QEventLoop::quit);
		job.start();
		loop.exec();
		m_error = job.error() == QKeychain::NoError ? QString() : job.errorString();
		return job.error() == QKeychain::NoError;
	}

	QString m_error;
};
#endif

std::unique_ptr<CredentialBackend> defaultBackend()
{
#ifdef PVS_HAVE_KEYCHAIN
	return std::make_unique<KeychainBackend>();
#else
	return std::make_unique<NoBackend>();
#endif
}

}

CredentialStore::CredentialStore(Settings& settings, std::unique_ptr<CredentialBackend> backend)
	: m_settings(settings)
	, m_backend(backend ? std::move(backend) : defaultBackend())
{
}

CredentialStore::~CredentialStore() = default;

bool CredentialStore::sameAccount(const QString& savedServer, const QString& savedUser, const QString& server, const QString& user)
{
	return !server.trimmed().isEmpty() && !user.isEmpty()
		&& savedServer.trimmed().compare(server.trimmed(), Qt::CaseInsensitive) == 0
		&& savedUser == user;
}

QString CredentialStore::keyFor(const QString& server, const QString& user)
{
	return server.trimmed().toLower() + QLatin1Char('/') + user;
}

QString CredentialStore::legacyHashKey(Settings& settings)
{
	if (settings.string("account", "password", "").isEmpty())
		return {};
	return settings.string("account", "password_for", "");
}

void CredentialStore::clearFile()
{
	m_settings.setString("account", "password", "");
	m_settings.setString("account", "password_for", "");
}

void CredentialStore::migrate()
{
	if (m_settings.string("account", "password", "").isEmpty())
		return;
	const QString key = legacyHashKey(m_settings);
	if (key.isEmpty()) {
		// A hash whose account is unknown is dropped; the user types the password once more.
		clearFile();
		m_settings.save();
		return;
	}
	// Without a working keychain the hash stays in Settings.json, which load() reads. The next
	// start tries again.
	if (!m_backend->write(key, m_settings.string("account", "password", "")))
		return;
	clearFile();
	m_settings.save();
}

QString CredentialStore::loadFromFile(const QString& server, const QString& user) const
{
	if (!sameAccount(m_settings.string("account", "server", ""), m_settings.string("account", "name", ""), server, user))
		return {};
	// account/server and account/name follow the login boxes (MainWindow::closeEvent), so they
	// alone do not prove the hash was saved for this server. password_for records that.
	if (m_settings.string("account", "password_for", "") != keyFor(server, user))
		return {};
	return m_settings.string("account", "password", "");
}

QString CredentialStore::load(const QString& server, const QString& user) const
{
	if (server.isEmpty() || user.isEmpty())
		return {};
	QString value;
	if (m_backend->read(keyFor(server, user), value) == CredentialBackend::ReadResult::Ok && !value.isEmpty())
		return value;
	// Saved while the keychain was not working, or there is none.
	return loadFromFile(server, user);
}

bool CredentialStore::save(const QString& server, const QString& user, const QString& hash)
{
	if (server.isEmpty() || user.isEmpty())
		return false;
	const QString key = keyFor(server, user);
	if (m_backend->write(key, hash)) {
		// An older copy of the same login in Settings.json is not needed any more.
		if (m_settings.string("account", "password_for", "") == key)
			clearFile();
		return true;
	}

	static bool warned = false;
	if (!warned) {
		warned = true;
		qWarning().noquote() << "The system keychain is not available (" + m_backend->errorString()
				+ "), so the login is kept in Settings.json. On Linux this needs a Secret Service, such as"
				  " KWallet with its Secret Service API turned on, or GNOME Keyring.";
	}
	m_settings.setString("account", "server", server);
	m_settings.setString("account", "name", user);
	m_settings.setString("account", "password", hash);
	m_settings.setString("account", "password_for", key);
	return true;
}

void CredentialStore::forget(const QString& server, const QString& user)
{
	if (!server.isEmpty() && !user.isEmpty())
		m_backend->remove(keyFor(server, user));
	clearFile();
}
