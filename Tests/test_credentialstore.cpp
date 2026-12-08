// The legacy login hash works as the password, so a saved one must only go back to the server
// and user it was saved for.

#include "../Client/credentialstore.h"
#include "../Client/settings.h"
#include "check.h"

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

	// Settings.json without a keychain (the stub keeps values in memory).
	{
		Settings settings;
		CredentialStore store(settings);
		CHECK(store.save("bayoen.fr", "Arle", "0123abcd"));
		CHECK(store.load("bayoen.fr", "Arle") == "0123abcd");

		// MainWindow::closeEvent writes whatever is in the server box. Typing another server and
		// closing must not hand the hash to that server on the next start.
		settings.setString("account", "server", "evil.example");
		CHECK(store.load("evil.example", "Arle").isEmpty());

		settings.setString("account", "server", "bayoen.fr");
		CHECK(store.load("bayoen.fr", "Arle") == "0123abcd");

		store.forget("bayoen.fr", "Arle");
		CHECK(store.load("bayoen.fr", "Arle").isEmpty());
	}
	{
		// A hash from an older version has no record of its account and is dropped.
		Settings settings;
		settings.setString("account", "server", "evil.example");
		settings.setString("account", "name", "Arle");
		settings.setString("account", "password", "0123abcd");
		settings.setString("account", "password_for", "");
		CredentialStore store(settings);
		store.migrate();
		CHECK(store.load("evil.example", "Arle").isEmpty());
		CHECK(settings.string("account", "password", "").isEmpty());
	}
	{
		// The key the keychain build migrates a hash under: only the account it was saved for.
		Settings settings;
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
