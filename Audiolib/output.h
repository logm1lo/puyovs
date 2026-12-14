#pragma once

#include <memory>

namespace alib {

// Fills `out` with `frames` interleaved float frames. Runs on the system's audio thread.
using RenderCallback = void (*)(void* user, float* out, int frames);

// The platform's sound output (SDL on desktop, AAudio on Android). It pulls samples through the
// callback. Destroying it stops the stream, and no callback runs after the destructor returns.
class Output {
public:
	virtual ~Output() = default;
	Output() = default;
	Output(const Output&) = delete;
	Output& operator=(const Output&) = delete;

	// The format the system gave us. Fixed for the life of the output.
	virtual int sampleRate() const = 0;
	virtual int channels() const = 0;

	// Starts pulling samples. The output is opened stopped so the mixer can take its format first.
	virtual void start() = 0;
};

// Returns nullptr when no output can be opened; the game then runs without sound.
std::unique_ptr<Output> openOutput(RenderCallback callback, void* user);

}
