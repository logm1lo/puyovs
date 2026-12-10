#include "ReplayFile.h"
#include "AssetPath.h"
#include "NetMessage.h"

#include <cstring>
#include <fstream>
#include <zlib.h>

namespace ppvs {

void encode(const char* key, char* in, const int length)
{
	const size_t keyLength = strlen(key);
	if (keyLength == 0)
		return;
	for (int i = 0; i < length; i++) {
		in[i] = static_cast<char>(in[i] ^ key[static_cast<size_t>(i) % keyLength]);
	}
}

namespace {

// Copies a POD header out of the buffer. Enum members are copied as bytes here and validated
// as integers by the caller before anything reads them as enums.
template <typename T>
bool readAt(const unsigned char* data, std::size_t size, std::size_t offset, T& out)
{
	if (offset > size || size - offset < sizeof(T))
		return false;
	std::memcpy(&out, data + offset, sizeof(T));
	return true;
}

// Inflates exactly destSize bytes. The destination size is what we allocated, never a size
// read from the file.
bool inflateBlock(const unsigned char* src, std::size_t srcSize, void* dest, std::size_t destSize)
{
	if (destSize == 0)
		return true;
	if (srcSize == 0 || srcSize > static_cast<std::size_t>(kMaxReplayVectorSize))
		return false;
	std::vector<char> compressed(src, src + srcSize);
	encode("pvs2424", compressed.data(), static_cast<int>(srcSize));
	uLongf outLen = static_cast<uLongf>(destSize);
	if (uncompress(static_cast<Bytef*>(dest), &outLen, reinterpret_cast<const Bytef*>(compressed.data()), static_cast<uLong>(srcSize)) != Z_OK)
		return false;
	return outLen == destSize;
}

}

bool parseReplay(const unsigned char* data, const std::size_t size, ReplayData& out)
{
	if (!data || size == 0 || size > kMaxReplayFileSize)
		return false;

	ReplayData r;
	if (!readAt(data, size, 0, r.header))
		return false;
	if (std::memcmp(r.header.mw, "RPVS", 4) != 0)
		return false;
	if (r.header.versionNumber < 1 || r.header.versionNumber > kReplayVersion)
		return false;

	if (!readAt(data, size, sizeof(ReplayHeader), r.rules))
		return false;
	// Rules has a fixed int underlying type, so any value is a valid object; Game::setRules()
	// falls back to Endless for unknown ones.
	if (r.rules.numPlayers < 1 || r.rules.numPlayers > net::kMaxOnlinePlayers)
		return false;

	std::size_t offset = sizeof(ReplayHeader) + sizeof(ReplayRuleSetHeader);
	std::size_t decompressedTotal = 0;
	r.players.resize(static_cast<std::size_t>(r.rules.numPlayers));
	for (ReplayPlayerData& p : r.players) {
		ReplayPlayerHeader& h = p.header;
		if (!readAt(data, size, offset, h))
			return false;
		offset += sizeof(ReplayPlayerHeader);

		// PlayerType and PuyoCharacter are unsigned char enums: any byte is a valid object.
		if (h.playerType != HUMAN && h.playerType != ONLINE && h.playerType != CPU)
			return false;
		if (static_cast<int>(h.character) >= kNumCharacters)
			return false;
		h.name[sizeof(h.name) - 1] = '\0';
		h.colors = static_cast<char>(net::clampInt(h.colors, net::kMinColors, net::kMaxColors));

		if (h.vectorSizeMovement < 0 || h.vectorSizeMovement > kMaxReplayVectorSize
			|| h.vectorSizeMessage < 0 || h.vectorSizeMessage > kMaxReplayVectorSize
			|| h.vectorSizeCompressedMovement < 0 || h.vectorSizeCompressedMessage < 0)
			return false;
		decompressedTotal += static_cast<std::size_t>(h.vectorSizeMovement) + static_cast<std::size_t>(h.vectorSizeMessage);
		if (decompressedTotal > kMaxReplayDecompressedTotal)
			return false;
		const auto movComp = static_cast<std::size_t>(h.vectorSizeCompressedMovement);
		const auto mesComp = static_cast<std::size_t>(h.vectorSizeCompressedMessage);
		if (movComp > size - offset || mesComp > size - offset - movComp)
			return false;

		p.events.resize(static_cast<std::size_t>(h.vectorSizeMovement) / sizeof(ControllerEvent));
		p.messages.resize(static_cast<std::size_t>(h.vectorSizeMessage) / sizeof(MessageEvent));
		if (!inflateBlock(data + offset, movComp, p.events.data(), p.events.size() * sizeof(ControllerEvent)))
			return false;
		if (!inflateBlock(data + offset + movComp, mesComp, p.messages.data(), p.messages.size() * sizeof(MessageEvent)))
			return false;
		for (MessageEvent& me : p.messages)
			me.message[sizeof(me.message) - 1] = '\0';

		offset += movComp + mesComp;
	}

	out = std::move(r);
	return true;
}

bool readReplayFile(const std::string& pathU8, ReplayData& out)
{
	std::ifstream in(pathFromUtf8(pathU8), std::ios::binary | std::ios::ate);
	if (!in)
		return false;
	const std::streamoff reported = in.tellg();
	if (reported <= 0 || reported > static_cast<std::streamoff>(kMaxReplayFileSize))
		return false;
	in.seekg(0, std::ios::beg);
	std::vector<unsigned char> data(static_cast<std::size_t>(reported));
	in.read(reinterpret_cast<char*>(data.data()), static_cast<std::streamsize>(data.size()));
	// A file that shrank since tellg() is parsed as what was actually read.
	data.resize(static_cast<std::size_t>(in.gcount()));
	return parseReplay(data.data(), data.size(), out);
}

std::string replayFolderFor(const std::string& base, bool spectating, std::size_t numPlayers, const std::string& opponent, const std::string& date)
{
	std::string folder = base;
	if (!folder.empty() && folder.back() != '/' && folder.back() != '\\')
		folder += '/';
	if (spectating)
		folder += "Spectator/";
	else if (numPlayers > 2)
		folder += std::to_string(numPlayers) + "p/";
	else
		folder += net::sanitizeFileComponent(opponent) + "/";
	return folder + date + "/";
}

}
