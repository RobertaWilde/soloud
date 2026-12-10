#include "soloud.h"

#include <cstdio>

namespace
{
	struct DummyAudioInstance : SoLoud::AudioSourceInstance
	{
		unsigned int getAudio(float * /*aBuffer*/, unsigned int /*aSamplesToRead*/, unsigned int /*aBufferSize*/) override
		{
			return 0;
		}

		bool hasEnded() override
		{
			return true;
		}
	};

	struct DummyAudioSource : SoLoud::AudioSource
	{
		DummyAudioSource()
		{
			mBaseSamplerate = 44100.0f;
			mChannels = 1;
			mVolume = 1.0f;
		}

		SoLoud::AudioSourceInstance *createInstance() override
		{
			return new DummyAudioInstance();
		}
	};

	int failures = 0;

	void check(bool condition, const char *message)
	{
		if (!condition)
		{
			++failures;
			std::printf("FAIL: %s\n", message);
		}
	}
}

int main()
{
	SoLoud::Soloud soloud;
	SoLoud::result initResult = soloud.init(SoLoud::Soloud::CLIP_ROUNDOFF,
	                                       SoLoud::Soloud::NULLDRIVER,
	                                       44100,
	                                       512,
	                                       2);
	check(initResult == SoLoud::SO_NO_ERROR, "null backend initialization");

	DummyAudioSource source;
	SoLoud::handle voiceHandle = soloud.play(source);
	check(voiceHandle != 0, "play returned a handle");
	check(soloud.isValidVoiceHandle(voiceHandle), "new voice handle is valid");

	const SoLoud::handle malformedHandles[] = {
		0u,
		0x00001000u,
		0x00000401u,
		0x00000fffu,
		0xfffff000u,
		0xfffff001u,
		0xbaadf00du,
		0xdeadbeefu,
		0xffffffffu
	};

	for (SoLoud::handle badHandle : malformedHandles)
	{
		check(!soloud.isValidVoiceHandle(badHandle), "malformed handle rejected");
		soloud.stop(badHandle);
	}

	soloud.stop(voiceHandle);
	check(!soloud.isValidVoiceHandle(voiceHandle), "normal stop invalidates handle");
	soloud.stop(voiceHandle);
	check(!soloud.isValidVoiceHandle(voiceHandle), "duplicate stop remains safe");

	soloud.deinit();
	std::printf("Soloud core handle safety: %d failures\n", failures);
	return failures == 0 ? 0 : 1;
}
