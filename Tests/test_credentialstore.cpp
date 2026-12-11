// The legacy login hash works as the password, so a saved one must only go back to the server
// and user it was saved for. It goes in the keychain when that works, and in Settings.json when
// there is none or it fails.

#include "../Client/credentialstore.h"
#include "../Client/settings.h"
#include "check.h"

#include <QHash>

namespace {

// A keychain in memory. With working == false it behaves like QtKeychain without a Secret
// Service: every call fails.
class FakeBackend final : public CredentialBackend {
public:
	explicit FakeBackend(QHash<QString, QString>& entries, bool working)
		: m_entries(entries)
		, m_working(working)
	{
	}

	ReadResult read(const QString& key, QString& value) override
	{
		if (!m_working)
			return ReadResult::Unavailable;
		if (!m_entries.contains(key))
			return ReadResult::NotFound;
		value = m_entries.value(key);
		return ReadResult::Ok;
	}
	bool write(const QString& key, const QString& value) override
	{
		if (m_working)
			m_entries.insert(key, value);
		return m_working;
	}
	bool remove(const QString& key) override
	{
		if (m_working)
			m_entries.remove(key);
		return m_working;
	}
	QString errorString() const override { return QStringLiteral("The name is not activatable"); }

private:
	QHash<QString, QString>& m_entries;
	bool m_working;
};

CredentialStore makeStore(Settings& settings, QHash<QString, QString>& entries, bool working)
{
	return CredentialStore(settings, std::make_unique<FakeBackend>(entries, working));
}

// The settings stub shares its values between Settings objects, so each case starts clean.
void resetAccount(Settings& settings)
{
	for (const char* key : { "server", "name", "password", "password_for" })
		settings.setString("account", key, "");
}

}

int main()
{
	CHECK(CredentialStore::sameAccount("bayoen.fr", "Arle", "bayoen.fr", "Arle"));
	CHECK(CredentialStore::sameAccount("Bayoen.FR ", "Arle", "bayoen.fr", "Arle"));
	CHECK(!CredentialStore::sameAccount("bayoen.fr", "Arle", "evil.example", "Arle"));
	CHECK(!CredentialStore::sameAccount("bayoen.fr", "Arle", "bayoen.fr.evil.example", "Arle"));
	CHECK(!CredentialStore::sameAccount("bayoen.fr", "Arle", "bayoen.fr", "arle"));
	CHECK(!CredentialStore::sameAccount("", "", "", ""));
	CHECK(!CredentialStore::sameAccount("bayoen.fr", "", "bayoen.fr", ""));

	CHECK(CredentialStore::keyFor(" Bayoen.FR", "Arle") == "bayoen.fr/Arle");
	CHECK(CredentialStore::keyFor("bayoen.fr", "Arle") != CredentialStore::keyFor("ds-net.jp", "Arle"));

	// Without a keychain, or with one that fails (no Secret Service), the login is still
	// remembered, in Settings.json. The old keychain build did not save it at all.
	for (const bool builtIn : { true, false }) {
		Settings settings;
		resetAccount(settings);
		QHash<QString, QString> entries;
		CredentialStore store = builtIn ? CredentialStore(settings) : makeStore(settings, entries, false);
		CHECK(store.save("bayoen.fr", "Arle", "0123abcd"));
		CHECK(store.load("bayoen.fr", "Arle") == "0123abcd");
		CHECK(settings.string("account", "password_for", "") == "bayoen.fr/Arle");

		// MainWindow::closeEvent writes whatever is in the server box. Typing another server and
		// closing must not hand the hash to that server on the next start.
		settings.setString("account", "server", "evil.example");
		CHECK(store.load("evil.example", "Arle").isEmpty());

		settings.setString("account", "server", "bayoen.fr");
		CHECK(store.load("bayoen.fr", "Arle") == "0123abcd");

		// Starting again keeps it, since there is nowhere better to put it.
		store.migrate();
		CHECK(store.load("bayoen.fr", "Arle") == "0123abcd");

		store.forget("bayoen.fr", "Arle");
		CHECK(store.load("bayoen.fr", "Arle").isEmpty());
		CHECK(settings.string("account", "password", "").isEmpty());
	}
	{
		// A working keychain gets the hash, and Settings.json keeps none.
		Settings settings;
		resetAccount(settings);
		QHash<QString, QString> entries;
		CredentialStore store = makeStore(settings, entries, true);
		CHECK(store.save("bayoen.fr", "Arle", "0123abcd"));
		CHECK(entries.value("bayoen.fr/Arle") == "0123abcd");
		CHECK(settings.string("account", "password", "").isEmpty());
		CHECK(store.load("bayoen.fr", "Arle") == "0123abcd");
		CHECK(store.load("evil.example", "Arle").isEmpty());

		store.forget("bayoen.fr", "Arle");
		CHECK(entries.isEmpty());
		CHECK(store.load("bayoen.fr", "Arle").isEmpty());
	}
	{
		// Saved while the keychain was down, then the keychain works again: the next start moves
		// the hash there and clears Settings.json.
		Settings settings;
		resetAccount(settings);
		QHash<QString, QString> entries;
		{
			CredentialStore down = makeStore(settings, entries, false);
			CHECK(down.save("bayoen.fr", "Arle", "0123abcd"));
		}
		CHECK(entries.isEmpty());
		CredentialStore up = makeStore(settings, entries, true);
		CHECK(up.load("bayoen.fr", "Arle") == "0123abcd"); // read from the file before migrating
		up.migrate();
		CHECK(entries.value("bayoen.fr/Arle") == "0123abcd");
		CHECK(settings.string("account", "password", "").isEmpty());
		CHECK(settings.string("account", "password_for", "").isEmpty());
		CHECK(up.load("bayoen.fr", "Arle") == "0123abcd");
	}
	{
		// A keychain save also drops an older Settings.json copy of the same login, but not one
		// for another account.
		Settings settings;
		resetAccount(settings);
		QHash<QString, QString> entries;
		makeStore(settings, entries, false).save("ds-net.jp", "Arle", "feedf00d");
		CredentialStore up = makeStore(settings, entries, true);
		CHECK(up.save("bayoen.fr", "Arle", "0123abcd"));
		CHECK(settings.string("account", "password", "") == "feedf00d");
		CHECK(up.save("ds-net.jp", "Arle", "feedf00d"));
		CHECK(settings.string("account", "password", "").isEmpty());
		CHECK(up.load("ds-net.jp", "Arle") == "feedf00d");
	}
	for (const bool working : { true, false }) {
		// A hash from an older version has no record of its account and is dropped, whether or
		// not the keychain works.
		Settings settings;
		resetAccount(settings);
		settings.setString("account", "server", "evil.example");
		settings.setString("account", "name", "Arle");
		settings.setString("account", "password", "0123abcd");
		QHash<QString, QString> entries;
		CredentialStore store = makeStore(settings, entries, working);
		store.migrate();
		CHECK(store.load("evil.example", "Arle").isEmpty());
		CHECK(settings.string("account", "password", "").isEmpty());
		CHECK(entries.isEmpty());
	}
	{
		// The key a hash is migrated under: only the account it was saved for.
		Settings settings;
		resetAccount(settings);
		settings.setString("account", "server", "evil.example");
		settings.setString("account", "name", "Arle");
		settings.setString("account", "password", "0123abcd");
		CHECK(CredentialStore::legacyHashKey(settings).isEmpty());

		CredentialStore store(settings);
		CHECK(store.save("bayoen.fr", "Arle", "0123abcd"));
		settings.setString("account", "server", "evil.example"); // closeEvent, as above
		CHECK(CredentialStore::legacyHashKey(settings) == CredentialStore::keyFor("bayoen.fr", "Arle"));

		settings.setString("account", "password", "");
		CHECK(CredentialStore::legacyHashKey(settings).isEmpty());
	}
	TEST_MAIN_END();
}
