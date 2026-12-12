#include "global.h"
#include "NetMessage.h"
#include <cmath>

#include <cctype>
#include <stdio.h>

namespace ppvs
{

// TODO: Define more granular debugging modes
/* PUYOLIB DEBUGGING
 * Define this compile flag to enable Puyolib debugging. This flag will display debug logging,
 * debug status text and debug sprites. This might be augmented in the future.
 * Alternatively, just set this variable to 1.
 * */
#ifdef PUYOLIB_DEBUG
int debugMode = 1;
#else
int debugMode = 0;
#endif

// Strings
const std::string kFolderUserSounds = "User/Sounds";
const std::string kFolderUserMusic = "User/Music";
const std::string kFolderUserBackgrounds = "User/Backgrounds";
const std::string kFolderUserPuyo = "User/Puyo";
const std::string kFolderUserCharacter = "User/Characters";

// Sound
std::vector<std::string> voicePattern;
std::vector<int> voicePatternClassic;
std::vector<std::string> musicListFever;
std::vector<std::string> musicListNormal;

// Shader
bool useShaders = false;

// Tunnel shader colors
float tunnelShaderColor[6][3] = {
	{0.0f, 0.0f, 1.0f},
	{0.0f, 0.7f, 0.0f},
	{0.8f, 0.1f, 0.1f},
	{0.8f, 0.0f, 0.8f},
	{0.8f, 0.8f, 0.0f},
	{1.0f, 1.0f, 1.0f}
};

// Global randomizer
MersenneTwister gRng;

// Load ini file
UserSettings gUserSettings;

// Global functions
//================
int getRandom(int in)
{
	// Returns random number with random seed
	// genrand_real1() is in [0, 1], so 1.0 would give `in` itself: keep the result in [0, in).
	const int out = static_cast<int>(in * gRng.genrand_real1());
	return in > 0 && out >= in ? in - 1 : out;
}

void setBuffer(Sound& s, FeSound* sb)
{
	if (sb)
		s.setBuffer(sb);
	else
		s.unload();
}

// Change each element of the string to lower case
std::string Lower(std::string strToConvert)
{
	// tolower takes an unsigned char value (or EOF). A plain char above 0x7F is negative, which
	// is undefined behaviour; MSVC's CRT indexes a table with it. The text comes from packs
	// (the blend attribute in animation.xml).
	for (char& c : strToConvert)
		c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
	return strToConvert; // Return the converted string
}

// Returns +1 or -1, +1 for 0
int sign(int x)
{
	return (x > 0) ? 1 : ((x < 0) ? -1 : 1);
}

int toInt(const std::string& s)
{
	// Callers pass single digits from built-in patterns. 0 when it is not a number, as the
	// sscanf("%i") this replaced returned.
	int i = 0;
	if (!net::parseInt(s, i))
		return 0;
	return i;
}

// Input t must go from 0 to 1
double interpolate(std::string type, double s, double e, double t, double alpha, double beta)
{
	double out = 0;
	if (type == "linear")
		out = (e - s) * t + s;
	else if (type == "quadratic")
		out = (e - s) * t * t + s;
	else if (type == "squareroot")
		out = (e - s) * pow(t, 0.5) + s;
	else if (type == "cubic")
		out = (e - s) * t * t * t + s;
	else if (type == "cuberoot")
		out = (e - s) * pow(t, 1.0 / 3.0) + s;
	else if (type == "exponential")
		out = (e - s) / (exp(alpha) - 1) * exp(alpha * t) + s - (e - s) / (exp(alpha) - 1);
	else if (type == "elastic") // beta=wavenumber
		out = (e - s) / (exp(alpha) - 1) * cos(beta * t * 2 * kPiF) * exp(alpha * t) + s - (e - s) / (exp(alpha) - 1);
	else if (type == "sin")
		out = s + e * sin(alpha * t * 2 * kPiF); // s=offset, e=amplitude, alpha=wavenumber
	else if (type == "cos")
		out = s + e * cos(alpha * t * 2 * kPiF); // s=offset, e=amplitude, alpha=wavenumber
	return out;
}

void splitString(std::string& in, char delimiter, StringList& v)
{
	std::stringstream stream(in);
	std::string token;
	while (getline(stream, token, delimiter))
	{
		v.push_back(token);
	}
}

// This only needs to be called once
void initGlobal()
{
	static bool init = false;
	if (init)
		return;

	// Randomizer
	gRng.init_genrand(timeGetTime());

	// Fever chains
	initFeverChains();

	// Init voice pattern
	voicePattern.push_back("c1");
	voicePattern.push_back("c1e1");
	voicePattern.push_back("c1c2e1");
	voicePattern.push_back("c1c2c3e2");
	voicePattern.push_back("c1c2c3c4e2");
	voicePattern.push_back("c1c2c3c4c5e2");
	voicePattern.push_back("c1c2c3c4c5c5e3");
	voicePattern.push_back("c1c2c3c4c5c5c5e3");
	voicePattern.push_back("c1c2c3c4e1c5c5c5e3");
	voicePattern.push_back("c1c2c3c4e1c4c5c5c5e4");
	voicePattern.push_back("c1c2c3c4e1c3c4c5c5c5e4");
	voicePattern.push_back("c1c2c3c5e1c3c4c5e2c5c5e4");
	voicePattern.push_back("c1c2c3c5e1c3c4c5e2c5c5c5e5");
	voicePattern.push_back("c1c2c3c5e1c2c3c4c5e2c4c5c5e5");
	voicePattern.push_back("c1c2c3c5e1c2c3c4c5e2c3c4c5c5e5");
	voicePattern.push_back("c1c2c3c4c5e1c2c4c5e2c2c3c4c5c5e5");
	voicePattern.push_back("c1c2c3c4c5e1c2c4c5e2c2c3c4c5c5c5e5");
	voicePattern.push_back("c1c2c3c4c5e1c2c3c4c5e2c2c3c4c3c4c5e5");
	voicePattern.push_back("c1c2c3c4c5e1c2c3c4c5e2c2c3c4c3c4c5c5e5");
	voicePattern.push_back("c1c2c3c4c5e1c2c3c4c5e2c2c3c4c3c4c5c5c5e5");

	voicePattern.push_back("c1c2c3c4c5c5e1c2c3c4c5e2c2c3c4c3c4c5c5c5e4");
	voicePattern.push_back("c1c2c3c4c5c5e1c2c3c4c5c5e2c2c3c4c3c4c5c5c5e4");
	voicePattern.push_back("c1c2c3c4c5c5e1c2c3c4c5c5c5e2c2c3c4c3c4c5c5c5e4");
	voicePattern.push_back("c1c2c3c4c3c4c5e1c2c3c4c3c4c5e2c2c3c4c3c4c5c5c5e4");
	voicePattern.push_back("c1c2c3c4c3c4c5e1c2c3c4c3c4c5c5e2c2c3c4c3c4c5c5c5e4");
	voicePattern.push_back("c1c2c3c4c3c4c5c5e1c2c3c4c3c4c5c5e2c2c3c4c3c4c5c5c5e5");
	voicePattern.push_back("c1c2c3c4c3c4c5c5e1c2c3c4c3c4c5c5c5e2c2c3c4c3c4c5c5c5e5");
	voicePattern.push_back("c1c2c3c4c3c4c5c5c5e1c2c3c4c3c4c5c5c5e2c2c3c4c3c4c5c5c5e5");
	voicePattern.push_back("c1c2c3c4c3c4c5c5c5e1c2c3c4c3c4c5c5c5e2c2c3c4c3c4c3c4c5c5e5");
	voicePattern.push_back("c1c2c3c4c3c4c5c5c5e1c2c3c4c3c4c5c5c5e2c2c3c4c3c4c3c4c5c5c5e5");

	// Classic voice pattern
	voicePatternClassic.push_back(0);
	voicePatternClassic.push_back(5);
	voicePatternClassic.push_back(6);
	voicePatternClassic.push_back(4);
	voicePatternClassic.push_back(7);
	voicePatternClassic.push_back(8);
	voicePatternClassic.push_back(9);


	init = true;
}

std::string debugString;

}
