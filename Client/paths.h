#pragma once

#include <QString>

// Where the client reads game data and where it keeps user data.
//
// assets: the shipped game data (Data/, Language/, the default background, puyo skin and
//         sounds). Read only. It is the current directory while the game runs.
// data:   Settings.json and the user's own content under User/ (characters, backgrounds, puyo
//         skins, sounds, music and playlists, replays, chat logs). Every write goes here.
struct AppPaths {
	QString assets;
	QString data;
	bool portable = false;
};

struct PathInputs {
	QString appDir; // folder of the executable
	bool confExists = false; // a puyovs.conf next to the executable
	QString confAssets; // its paths/assets, possibly relative to appDir; empty when unset
	bool confPortable = true; // its paths/portable
	QString standardDataDir; // the per-user data folder (AppLocalDataLocation)
	QString defaultAssets; // installed game data: <prefix>/share/puyovs, or appDir on Windows
};

// A puyovs.conf next to the executable means portable: user data lives in that folder, as it
// always has. paths/portable=false keeps the conf's asset path but uses the per-user folder.
// Without a conf, user data goes in the per-user folder and game data comes from defaultAssets.
AppPaths resolvePaths(const PathInputs& in);

// Reads the inputs for this run. Needs the application object (applicationDirPath).
PathInputs currentPathInputs();

// Creates the data folder and its User/ subfolders. A folder this creates is readable by the
// user only (0700). With tighten, an existing folder is set to 0700 too: the per-user folder is
// ours, while a portable folder belongs to the user and keeps its mode.
bool ensureDataRoot(const QString& path, bool tighten);

// A path inside the data folder, for example userPath("User/Replays").
QString userPath(const QString& relative);

// The folders for this run, set once at startup by PVSApplication.
void setAppPaths(const AppPaths& paths);
const AppPaths& appPaths();
