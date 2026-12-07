// The legacy login hash works as the password, so a saved one must only go back to the server
// and user it was saved for.

#include "../Client/credentialstore.h"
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
	TEST_MAIN_END();
}
