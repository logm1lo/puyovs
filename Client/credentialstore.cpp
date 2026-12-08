#include "credentialstore.h"
#include "settings.h"

#include <QDebug>

#ifdef PVS_HAVE_KEYCHAIN
#include <QEventLoop>
#include QTKEYCHAIN_HEADER
#endif

namespace {

const char* const kService = "PuyoVS";

#ifdef PVS_HAVE_KEYCHAIN
// QtKeychain jobs are asynchronous; the login flow needs the value right away, so wait for the
// job in a local event loop. Keychain calls are rare (startup and login).
template <typename Job>
bool runJob(Job& job)
{
	job.setAutoDelete(false);
	QEventLoop loop;
	QObject::connect(&job, &QKeychain::Job::finished, &loop, &QEventLoop::quit);
	job.start();
	loop.exec();
	return job.error() == QKeychain::NoError;
}

QString keychainRead(const QString& key)
{
	QKeychain::ReadPasswordJob job(QString::fromLatin1(kService));
	job.setKey(key);
	if (!runJob(job))
		return {};
	return job.textData();
}

bool keychainWrite(const QString& key, const QString& value)
{
	QKeychain::WritePasswordJob job(QString::fromLatin1(kService));
	job.setKey(key);
	job.setTextData(value);
	if (!runJob(job)) {
		qWarning() << "Could not save the login in the system keychain:" << job.errorString();
		return false;
	}
	return true;
}

void keychainDelete(const QString& key)
{
	QKeychain::DeletePasswordJob job(QString::fromLatin1(kService));
	job.setKey(key);
	runJob(job);
}
#endif

}

CredentialStore::CredentialStore(Settings& settings)
	: m_settings(settings)
{
}

bool CredentialStore::usesKeychain()
{
#ifdef PVS_HAVE_KEYCHAIN
	return true;
#else
	return false;
#endif
}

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

void CredentialStore::migrate()
{
#ifdef PVS_HAVE_KEYCHAIN
	const QString old = m_settings.string("account", "password", "");
	if (old.isEmpty())
		return;
	const QString server = m_settings.string("account", "server", "");
	const QString user = m_settings.string("account", "name", "");
	if (server.isEmpty() || user.isEmpty())
		return;
	if (keychainWrite(keyFor(server, user), old)) {
		m_settings.setString("account", "password", "");
		m_settings.save();
	}
#else
	// Older versions did not record which account a hash belongs to, and the account fields
	// could already point at a different server (see load()). Drop such a hash; the user types
	// the password once more.
	if (!m_settings.string("account", "password", "").isEmpty()
		&& m_settings.string("account", "password_for", "").isEmpty()) {
		m_settings.setString("account", "password", "");
		m_settings.save();
	}
#endif
}

QString CredentialStore::load(const QString& server, const QString& user) const
{
	if (server.isEmpty() || user.isEmpty())
		return {};
#ifdef PVS_HAVE_KEYCHAIN
	return keychainRead(keyFor(server, user));
#else
	if (!sameAccount(m_settings.string("account", "server", ""), m_settings.string("account", "name", ""), server, user))
		return {};
	// account/server and account/name follow the login boxes (MainWindow::closeEvent), so they
	// alone do not prove the hash was saved for this server. password_for records that.
	if (m_settings.string("account", "password_for", "") != keyFor(server, user))
		return {};
	return m_settings.string("account", "password", "");
#endif
}

bool CredentialStore::save(const QString& server, const QString& user, const QString& hash)
{
	if (server.isEmpty() || user.isEmpty())
		return false;
#ifdef PVS_HAVE_KEYCHAIN
	return keychainWrite(keyFor(server, user), hash);
#else
	m_settings.setString("account", "server", server);
	m_settings.setString("account", "name", user);
	m_settings.setString("account", "password", hash);
	m_settings.setString("account", "password_for", keyFor(server, user));
	return true;
#endif
}

void CredentialStore::forget(const QString& server, const QString& user)
{
#ifdef PVS_HAVE_KEYCHAIN
	if (!server.isEmpty() && !user.isEmpty())
		keychainDelete(keyFor(server, user));
#else
	Q_UNUSED(server)
	Q_UNUSED(user)
#endif
	m_settings.setString("account", "password", "");
	m_settings.setString("account", "password_for", "");
}
