#pragma once

#include <QString>

class Settings;

// Keeps the legacy login hash out of Settings.json.
//
// The legacy server takes an unsalted MD5 of the password, so whoever has the stored hash can log
// in as the user. With QtKeychain (PVS_HAVE_KEYCHAIN) the hash lives in the OS credential store
// (Windows Credential Manager, Secret Service or KWallet) under a key made of server and user
// name, so it is only ever sent back to the server it was saved for. Without QtKeychain the old
// Settings.json entry is used, bound to the saved server and user name.
class CredentialStore {
public:
	explicit CredentialStore(Settings& settings);

	// True when the OS keychain is used.
	static bool usesKeychain();

	// Moves a hash left in Settings.json by older versions into the keychain. The Settings.json
	// copy is deleted only after the keychain accepted it.
	void migrate();

	// Returns the saved hash for this server and user, or an empty string.
	QString load(const QString& server, const QString& user) const;

	// Saves the hash for this server and user. Returns false when it could not be saved.
	bool save(const QString& server, const QString& user, const QString& hash);

	// Forgets the hash for this server and user.
	void forget(const QString& server, const QString& user);

	static QString keyFor(const QString& server, const QString& user);

	// The account an existing Settings.json hash belongs to, as keyFor() gives it, or an empty
	// string when that is unknown. Older versions did not record it, and account/server follows
	// the login box (MainWindow::closeEvent), so it cannot stand in.
	static QString legacyHashKey(Settings& settings);

	// True when a hash saved for savedServer/savedUser may be sent for server/user.
	static bool sameAccount(const QString& savedServer, const QString& savedUser, const QString& server, const QString& user);

private:
	Settings& m_settings;
};
