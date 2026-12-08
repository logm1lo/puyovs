// Minimal ppvs::Frontend for tests and fuzzing: images and sounds are dummies, every requested
// path is recorded, drawing only counts calls.
#pragma once

#include "../Puyolib/Frontend.h"

#include <memory>
#include <string>
#include <vector>

class StubImage final : public ppvs::FeImage {
public:
	int width() override { return 64; }
	int height() override { return 64; }
	ppvs::FePixel pixel(int, int) override { return { 0, 0, 0, 0 }; }
	bool error() override { return false; }
	void setFilter(ppvs::FilterType) override { }
};

class StubSound final : public ppvs::FeSound {
public:
	void play() override { ++plays; }
	void stop() override { }
	int plays = 0;
};

class StubFrontend final : public ppvs::Frontend {
public:
	ppvs::FeImage* loadImage(const char* nameU8) override { return loadImage(std::string(nameU8)); }
	ppvs::FeImage* loadImage(const std::string& nameU8) override
	{
		requested.push_back(nameU8);
		images.push_back(std::make_unique<StubImage>());
		return images.back().get();
	}
	ppvs::FeFont* loadFont(const char*, double) override { return nullptr; }
	void pushMatrix() override { }
	void popMatrix() override { }
	void identity() override { }
	void translate(float, float, float) override { }
	void rotate(float, float, float, float) override { }
	void scale(float, float, float) override { }
	ppvs::ViewportGeometry viewport() override { return { 640, 480 }; }
	bool hasShaders() override { return false; }
	ppvs::FeShader* loadShader(const char*) override { return nullptr; }
	void setBlendMode(ppvs::BlendingMode) override { }
	void setColor(int, int, int, int) override { }
	void unsetColor() override { }
	void setDepthFunction(ppvs::DepthFunction) override { }
	void clearDepth() override { }
	void enableAlphaTesting(float) override { }
	void disableAlphaTesting() override { }
	void drawRect(ppvs::FeImage*, double, double, double, double) override { ++draws; }
	void clear() override { }
	void swapBuffers() override { }

	ppvs::FeSound* loadSound(const char* nameU8) override { return loadSound(std::string(nameU8)); }
	ppvs::FeSound* loadSound(const std::string& nameU8) override
	{
		requested.push_back(nameU8);
		sounds.push_back(std::make_unique<StubSound>());
		return sounds.back().get();
	}
	void musicEvent(ppvs::FeMusicEvent) override { }
	void musicVolume(float, bool) override { }
	ppvs::FeInput inputState(int) override { return {}; }

	std::vector<std::string> requested;
	std::vector<std::unique_ptr<StubImage>> images;
	std::vector<std::unique_ptr<StubSound>> sounds;
	long long draws = 0;
};
