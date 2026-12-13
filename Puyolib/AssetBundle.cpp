// Copyright (c) 2024, LossRain
// SPDX-License-Identifier: GPLv3

#include "AssetBundle.h"
#include "GameSettings.h"
#include <filesystem>
#include "AssetPath.h"
#include <cstring>
#include <regex>
#include <system_error>
#include <utility>

namespace fs = std::filesystem;

namespace ppvs {

GameAssetSettings::GameAssetSettings(ppvs::GameSettings* gs)
{
	baseAssetDir = gs->baseAssetDir;
	language = gs->language;
	background = gs->background;
	puyo = gs->puyo;
	sfx = gs->sfx;
	characterSetup = gs->characterSetup;
}

TokenFnTranslator::TokenFnTranslator(ppvs::GameAssetSettings* aS)
	: gameSettings(aS)
{
	reload();
}

TokenFnTranslator::~TokenFnTranslator() = default;


// Folder names come from Settings.json; anything that is not a single plain folder name falls
// back to the default instead of being pasted into the path ("../../.." used to work).
static std::string folderOr(const std::string& name, const char* fallback)
{
	return isSafeFolderName(name) ? name : std::string(fallback);
}

void TokenFnTranslator::reload()
{
	specialTokens = {
		{ "%base%", gameSettings->baseAssetDir + "." }, // HACK: fix importing from GameSetttings
		{ "%lang", folderOr(gameSettings->language, "EN") },
		{ "%background%", kFolderUserBackgrounds + "/" + folderOr(gameSettings->background, "Forest") },
		{ "%puyo%", kFolderUserPuyo + "/" + folderOr(gameSettings->puyo, "Default") },
		{ "%sfx%", folderOr(gameSettings->sfx, "Default") },
		{ "%usersounds%", kFolderUserSounds},
		{ "%charsetup%", kFolderUserCharacter  }
		// { "%custom%", custom_value } // Specifier for menus, animations
	};
}
std::string TokenFnTranslator::token2fn(const SoundEffectToken token, const std::string& custom) {
	return token2fn(sndTokenToPseudoFn[token],custom);
}
std::string TokenFnTranslator::token2fn(const ImageToken token, const std::string& custom) {
	return token2fn(imgTokenToPseudoFn[token],custom);
}
std::string TokenFnTranslator::token2fn(const AnimationToken token, const std::string& custom) {
	return token2fn(animTokenToPseudoFn[token],custom);
}

std::string TokenFnTranslator::token2fn(const std::string& token, const std::string& custom)
{
	std::string result = token;

	for (const auto& entry : specialTokens) {
		size_t pos = result.find(entry.first); // First occurence
		while (pos != std::string::npos) {
			result.replace(pos, strlen(entry.first), entry.second);
			pos = result.find(entry.first, pos + entry.second.length()); // Next (if any) occurence
		}
	}
	// HACK: custom token (menus, animations)
	size_t pos = result.find("%custom%"); // First occurence
	while (pos != std::string::npos) {
		result.replace(pos, strlen("%custom%"), custom);
		pos = result.find("%custom%", pos + custom.length()); // Next (if any) occurence
	}

	return result;
}
// FIXME: duplicated code
std::string TokenFnTranslator::token2fn(const SoundEffectToken token, const  PuyoCharacter character) {
	return token2fn(sndTokenToPseudoFn[token],character);
}
std::string TokenFnTranslator::token2fn(const ImageToken token, const  PuyoCharacter character) {
	return token2fn(imgTokenToPseudoFn[token],character);
}
std::string TokenFnTranslator::token2fn(const AnimationToken token, const  PuyoCharacter character) {
	return token2fn(animTokenToPseudoFn[token],character);
}

std::string TokenFnTranslator::token2fn(const std::string& token, PuyoCharacter character)
{

	std::string result = token2fn(token, "");
	// Character-specific. An unsafe name acts like an empty slot (no files found, defaults used).
	const std::string& setup = gameSettings->characterSetup[sanitizeCharacter(character)];
	const std::string name = isSafeFolderName(setup) ? setup : std::string();
	size_t pos = result.find("%char%"); // First occurence
	while (pos != std::string::npos) {
		result.replace(pos, strlen("%char%"), name);
		pos = result.find("%char%", pos + name.length()); // Next (if any) occurence
	}

	return result;
}

FolderAssetBundle::FolderAssetBundle(Frontend* fe, ppvs::GameAssetSettings* folderLocations)
	: AssetBundle(fe)
	, m_settings(folderLocations)
{
	m_translator = std::make_unique<TokenFnTranslator>(folderLocations);
}

AssetBundle* FolderAssetBundle::clone()
{
	AssetBundle* new_bundle = new FolderAssetBundle(m_frontend, m_settings);
	return new_bundle;
}

bool FolderAssetBundle::init(ppvs::Frontend* fe)
{

	if (!m_frontend) {
		m_frontend = fe;
		return false;
	}
	return true; // invalid call
}

// Pack files keep whatever case their author used; see findIgnoringCase().
std::string FolderAssetBundle::locate(const std::string& fn) const
{
	return findIgnoringCase(m_settings ? m_settings->baseAssetDir : std::string(), fn);
}

// Loads the texture, returns whether the load was successful (for files, whether the file exists and loads)
FeImage* FolderAssetBundle::loadImage(ImageToken token, std::string custom = "")
{
	if (!m_frontend) // detached: the game that owned the frontend is gone
		return nullptr;
	return m_frontend->loadImage(locate(m_translator->token2fn(token, custom)));
}

// Loads the sound, returns whether the load was successful (for files, whether the file exists and loads)
FeSound* FolderAssetBundle::loadSound(SoundEffectToken token, std::string custom)
{
	if (!m_frontend) // detached: the game that owned the frontend is gone
		return nullptr;
	return m_frontend->loadSound(locate(m_translator->token2fn(token, custom)));
}

FeImage* FolderAssetBundle::loadCharImage(ImageToken token, PuyoCharacter character)
{
	if (!m_frontend) // detached: the game that owned the frontend is gone
		return nullptr;
	return m_frontend->loadImage(locate(m_translator->token2fn(token, character)));
}

FeSound* FolderAssetBundle::loadCharSound(SoundEffectToken token, PuyoCharacter character)
{
	if (!m_frontend) // detached: the game that owned the frontend is gone
		return nullptr;
	return m_frontend->loadSound(locate(m_translator->token2fn(token, character)));
}

bool isPossiblyAnimation(std::string fname, std::string script_name)
{
	const std::filesystem::path folder = pathFromUtf8(fname);
	const std::filesystem::path file = pathFromUtf8(fname + script_name);
	std::error_code ec;
	return std::filesystem::is_directory(folder, ec) && std::filesystem::exists(file, ec);
}

std::string FolderAssetBundle::locateAnimationFolder(const std::string& dir, const std::string& scriptName) const
{
	std::string found = locate(dir);
	if (!found.empty() && found.back() != '/' && found.back() != '\\')
		found += '/';
	// The script name inside a found folder may differ in case too.
	const std::string script = locate(found + scriptName);
	if (script.size() <= found.size() || !isPossiblyAnimation(found, script.substr(found.size())))
		return "";
	return found;
}

std::string FolderAssetBundle::getCharAnimationsFolder(ppvs::PuyoCharacter character)
{
	return locateAnimationFolder(m_translator->token2fn(AnimationToken::characterPack, character), "animation.xml");
}

std::string FolderAssetBundle::getAnimationFolder(AnimationToken token, std::string script_name)
{
	return locateAnimationFolder(m_translator->token2fn(token), script_name);
}

void FolderAssetBundle::reload(Frontend* fe)
{
	if (fe) {
		m_frontend = fe;
	}
	m_translator->reload();
}

void FolderAssetBundle::reload()
{
	m_translator->reload();
}

std::list<std::string> FolderAssetBundle::listPuyoSkins()
{
	// UTF-8 in and out: on Windows a narrow path is read in the ANSI code page, and
	// path::string() throws std::system_error for a name that code page can't represent.
	std::list<std::string> new_list;
	const std::string dir = m_translator->token2fn("%base%/") + kFolderUserPuyo;
	std::error_code ec;
	std::filesystem::directory_iterator it(pathFromUtf8(dir), ec);
	for (; !ec && it != std::filesystem::directory_iterator(); it.increment(ec)) {
		new_list.push_back(utf8FromPath(it->path().stem()));
	}
	if (ec)
		std::cerr << "Failed to locate bundles in " << dir << std::endl;
	return new_list;
}

std::list<std::string> FolderAssetBundle::listBackgrounds()
{
	std::list<std::string> new_list;
	const std::string dir = m_translator->token2fn("%base%/") + kFolderUserBackgrounds;
	std::error_code ec;
	std::filesystem::directory_iterator it(pathFromUtf8(dir), ec);
	for (; !ec && it != std::filesystem::directory_iterator(); it.increment(ec)) {
		std::error_code typeEc;
		if (!it->is_directory(typeEc))
			continue;
		new_list.push_back(utf8FromPath(it->path().filename()));
	}
	if (ec)
		std::cerr << "Failed to locate bundles in " << dir << std::endl;
	return new_list;
}

std::list<std::string> FolderAssetBundle::listSfx()
{
	std::list<std::string> new_list;
	const std::string dir = m_translator->token2fn("%base%/") + kFolderUserSounds;
	std::error_code ec;
	std::filesystem::directory_iterator it(pathFromUtf8(dir), ec);
	for (; !ec && it != std::filesystem::directory_iterator(); it.increment(ec)) {
		std::error_code typeEc;
		if (!it->is_directory(typeEc))
			continue;
		new_list.push_back(utf8FromPath(it->path().filename()));
	}
	if (ec)
		std::cerr << "Failed to locate bundles in " << dir << std::endl;
	return new_list;
}

std::list<std::string> FolderAssetBundle::listCharacterSkins()
{
	std::list<std::string> new_list;
	const std::string dir = m_translator->token2fn("%base%/") + kFolderUserCharacter;
	std::error_code ec;
	std::filesystem::directory_iterator it(pathFromUtf8(dir), ec);
	for (; !ec && it != std::filesystem::directory_iterator(); it.increment(ec)) {
		std::error_code typeEc;
		if (!it->is_directory(typeEc))
			continue;
		new_list.push_back(utf8FromPath(it->path().filename()));
	}
	if (ec)
		std::cerr << "Failed to locate bundles in " << dir << std::endl;
	return new_list;
}

} // ppvs
