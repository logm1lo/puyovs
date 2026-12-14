// Android sound output through AAudio (part of Android since API 26; the app needs 28).

#include "output.h"
#include "common.h"

#include <aaudio/AAudio.h>

#include <mutex>
#include <system_error>
#include <thread>

namespace alib {

namespace {

class AAudioOutput final : public Output {
public:
	AAudioOutput(RenderCallback callback, void* user)
		: m_callback(callback)
		, m_user(user)
	{
	}

	~AAudioOutput() override
	{
		{
			std::lock_guard<std::mutex> lock(m_lock);
			m_closing = true;
		}
		// A reopen in progress sees m_closing once it gets the lock and stops.
		if (m_reopen.joinable())
			m_reopen.join();
		// No other thread touches m_stream now: the error callback returns early once m_closing
		// is set. Closing without the lock held, because AAudioStream_close can wait for a
		// running error callback, and that callback takes the lock.
		closeStream();
	}

	bool open()
	{
		std::lock_guard<std::mutex> lock(m_lock);
		return openLocked();
	}

	int sampleRate() const override { return kRate; }
	int channels() const override { return kChannels; }

	void start() override
	{
		std::lock_guard<std::mutex> lock(m_lock);
		m_started = true;
		if (m_stream)
			requestStart(m_stream);
	}

private:
	static constexpr int kRate = 44100;
	static constexpr int kChannels = 2;

	// Caller holds m_lock.
	bool openLocked()
	{
		AAudioStreamBuilder* builder = nullptr;
		if (AAudio_createStreamBuilder(&builder) != AAUDIO_OK)
			return false;
		AAudioStreamBuilder_setDirection(builder, AAUDIO_DIRECTION_OUTPUT);
		AAudioStreamBuilder_setFormat(builder, AAUDIO_FORMAT_PCM_FLOAT);
		AAudioStreamBuilder_setChannelCount(builder, kChannels);
		// With a rate set, AAudio converts to the device's own rate for us.
		AAudioStreamBuilder_setSampleRate(builder, kRate);
		AAudioStreamBuilder_setSharingMode(builder, AAUDIO_SHARING_MODE_SHARED);
		AAudioStreamBuilder_setPerformanceMode(builder, AAUDIO_PERFORMANCE_MODE_LOW_LATENCY);
		AAudioStreamBuilder_setUsage(builder, AAUDIO_USAGE_GAME);
		AAudioStreamBuilder_setContentType(builder, AAUDIO_CONTENT_TYPE_MUSIC);
		AAudioStreamBuilder_setDataCallback(builder, &AAudioOutput::dataCallback, this);
		AAudioStreamBuilder_setErrorCallback(builder, &AAudioOutput::errorCallback, this);

		AAudioStream* stream = nullptr;
		const aaudio_result_t result = AAudioStreamBuilder_openStream(builder, &stream);
		AAudioStreamBuilder_delete(builder);
		if (result != AAUDIO_OK || !stream) {
			ALIB_ERROR("AAudio: cannot open the output: %s\n", AAudio_convertResultToText(result));
			return false;
		}

		// The mixer was set up for float stereo at kRate. Anything else would be misread.
		if (AAudioStream_getFormat(stream) != AAUDIO_FORMAT_PCM_FLOAT
			|| AAudioStream_getChannelCount(stream) != kChannels
			|| AAudioStream_getSampleRate(stream) != kRate) {
			ALIB_ERROR("AAudio: the output has a different format than asked for\n");
			AAudioStream_close(stream);
			return false;
		}
		m_stream = stream;
		return true;
	}

	static void requestStart(AAudioStream* stream)
	{
		const aaudio_result_t result = AAudioStream_requestStart(stream);
		if (result != AAUDIO_OK)
			ALIB_ERROR("AAudio: cannot start the output: %s\n", AAudio_convertResultToText(result));
	}

	void closeStream()
	{
		if (m_stream) {
			AAudioStream_requestStop(m_stream);
			AAudioStream_close(m_stream);
			m_stream = nullptr;
		}
	}

	static aaudio_data_callback_result_t dataCallback(AAudioStream*, void* self, void* audio, int32_t frames)
	{
		auto* o = static_cast<AAudioOutput*>(self);
		if (frames > 0)
			o->m_callback(o->m_user, static_cast<float*>(audio), frames);
		return AAUDIO_CALLBACK_RESULT_CONTINUE;
	}

	// The stream dies when the route changes (headphones plugged in or out, Bluetooth). AAudio
	// forbids closing it from this callback, so a helper thread reopens it.
	static void errorCallback(AAudioStream*, void* self, aaudio_result_t error)
	{
		auto* o = static_cast<AAudioOutput*>(self);
		if (error != AAUDIO_ERROR_DISCONNECTED) {
			ALIB_ERROR("AAudio: output error: %s\n", AAudio_convertResultToText(error));
			return;
		}
		std::lock_guard<std::mutex> lock(o->m_lock);
		if (o->m_closing || o->m_reopening)
			return;
		// The previous reopen thread has finished: it clears m_reopening as its last step.
		if (o->m_reopen.joinable())
			o->m_reopen.join();
		o->m_reopening = true;
		try {
			o->m_reopen = std::thread([o] {
			// Close the dead stream outside the lock (see the destructor).
			AAudioStream* dead = nullptr;
			{
				std::lock_guard<std::mutex> l(o->m_lock);
				if (o->m_closing) {
					o->m_reopening = false;
					return;
				}
				dead = o->m_stream;
				o->m_stream = nullptr;
			}
			if (dead) {
				AAudioStream_requestStop(dead);
				AAudioStream_close(dead);
			}
			std::lock_guard<std::mutex> l(o->m_lock);
			if (!o->m_closing) {
				if (!o->openLocked())
					ALIB_ERROR("AAudio: the output did not come back after a route change; sound is off\n");
				else if (o->m_started)
					requestStart(o->m_stream);
			}
			o->m_reopening = false;
		});
		} catch (const std::system_error&) {
			// No thread: give up on sound rather than throw out of a C callback.
			o->m_reopening = false;
			ALIB_ERROR("AAudio: cannot start a thread to reopen the output; sound is off\n");
		}
	}

	RenderCallback m_callback;
	void* m_user;
	std::mutex m_lock;
	AAudioStream* m_stream = nullptr;
	std::thread m_reopen;
	bool m_started = false;
	bool m_closing = false;
	bool m_reopening = false;
};

}

std::unique_ptr<Output> openOutput(RenderCallback callback, void* user)
{
	auto out = std::make_unique<AAudioOutput>(callback, user);
	if (!out->open())
		return nullptr;
	return out;
}

}
