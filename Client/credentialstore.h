#pragma once

#include <QString>

#include <memory>

class Settings;

// Where the login hash is kept when the system has a credential store. CredentialStore uses the
// QtKeychain one; the tests use fakes.
class CredentialBackend {
public:
	enum class ReadResult {
		Ok,
		NotFound,
		Unavailable, // no keychain, or it refused the request
	};

	virtual ~CredentialBackend() = default;
	virtual ReadResult read(const QString& key, QString& value) = 0;
	virtual bool write(const QString& key, const QString& value) = 0;
	virtual bool remove(const QString& key) = 0;
	// Why the last call failed, for the log. Never contains the stored value.
	virtual QString errorString() const = 0;
};

// Keeps the legacy login hash out of Settings.json where it can.
//
// The legacy server takes an unsalted MD5 of the password, so whoever has the stored hash can log
// in as the user. With QtKeychain (PVS_HAVE_KEYCHAIN) the hash lives in the OS credential store
// (Windows Credential Manager, Secret Service or KWallet) under a key made of server and user
// name, so it is only ever sent back to the server it was saved for.
//
// Without QtKeychain, or when the keychain does not work (on Linux, no Secret Service running),
// the hash goes in Settings.json, bound to the server and user name it was saved for
// (account/password_for). Settings.json is written readable by the user only.
class CredentialStore {
public:
	// backend: the keychain to use. Null means QtKeychain in keychain builds, and none otherwise.
	explicit CredentialStore(Settings& settings, std::unique_ptr<CredentialBackend> backend = nullptr);
	~CredentialStore();
	CredentialStore(const CredentialStore&) = delete;
	CredentialStore& operator=(const CredentialStore&) = delete;

	// Moves a hash left in Settings.json into the keychain. The Settings.json copy is deleted
	// only after the keychain accepted it; without a keychain it stays where it is.
	void migrate();

	// Returns the saved hash for this server and user, or an empty string.
	QString load(const QString& server, const QString& user) const;

	// Saves the hash for this server and user, in the keychain if it works and in Settings.json
	// otherwise. Returns false only when the server or user is empty.
	bool save(const QString& server, const QString& user, const QString& hash);

	// Forgets the hash for this server and user, in both places.
	void forget(const QString& server, const QString& user);

	static QString keyFor(const QString& server, const QString& user);

	// The account an existing Settings.json hash belongs to, as keyFor() gives it, or an empty
	// string when that is unknown. Older versions did not record it, and account/server follows
	// the login box (MainWindow::closeEvent), so it cannot stand in.
	static QString legacyHashKey(Settings& settings);

	// True when a hash saved for savedServer/savedUser may be sent for server/user.
	static bool sameAccount(const QString& savedServer, const QString& savedUser, const QString& server, const QString& user);

private:
	QString loadFromFile(const QString& server, const QString& user) const;
	void clearFile();

	Settings& m_settings;
	std::unique_ptr<CredentialBackend> m_backend;
};
