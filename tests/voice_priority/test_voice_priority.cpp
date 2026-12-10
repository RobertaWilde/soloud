#include "soloud.h"

#include <stdio.h>
#include <string.h>
#include <vector>

namespace
{
	int gFailures = 0;
	std::vector<int> gCallbackOrder;

	struct ProbeSource : SoLoud::AudioSource
	{
		int mId;
		int mCalls;

		explicit ProbeSource(int aId) : mId(aId), mCalls(0)
		{
			mChannels = 2;
		}

		SoLoud::AudioSourceInstance *createInstance();
	};

	struct ProbeInstance : SoLoud::AudioSourceInstance
	{
		ProbeSource *mSource;

		ProbeInstance(ProbeSource *aSource) : mSource(aSource)
		{
			mChannels = 2;
			mBaseSamplerate = 44100;
			mSamplerate = 44100;
		}

		unsigned int getAudio(float *aBuffer, unsigned int aSamplesToRead, unsigned int aBufferSize)
		{
			++mSource->mCalls;
			gCallbackOrder.push_back(mSource->mId);
			for (unsigned int channel = 0; channel < 2; ++channel)
			{
				memset(aBuffer + channel * aBufferSize, 0, sizeof(float) * aSamplesToRead);
			}
			return aSamplesToRead;
		}

		bool hasEnded()
		{
			return false;
		}
	};

	SoLoud::AudioSourceInstance *ProbeSource::createInstance()
	{
		return new ProbeInstance(this);
	}

	void check(bool aCondition, int aLine)
	{
		if (!aCondition)
		{
			++gFailures;
			printf("FAIL line %d\n", aLine);
		}
	}

	void resetProbes(ProbeSource *aSources, int aCount)
	{
		for (int i = 0; i < aCount; ++i)
		{
			aSources[i].mCalls = 0;
		}
		gCallbackOrder.clear();
	}

	void mixOnce(SoLoud::Soloud &aSoloud)
	{
		std::vector<float> buffer(512 * 2);
		aSoloud.mix(&buffer[0], 512);
	}

	void testPrioritySelection()
	{
		SoLoud::Soloud soloud;
		check(soloud.init(SoLoud::Soloud::CLIP_ROUNDOFF, SoLoud::Soloud::NULLDRIVER, 44100, 2048, 2) == 0, __LINE__);
		check(soloud.setMaxActiveVoiceCount(4) == 0, __LINE__);

		ProbeSource sources[8] = {
			ProbeSource(0), ProbeSource(1), ProbeSource(2), ProbeSource(3),
			ProbeSource(4), ProbeSource(5), ProbeSource(6), ProbeSource(7)
		};
		const unsigned int priorities[8] = { 1, 3, 2, 5, 4, 0, 3, 2 };
		SoLoud::handle handles[8];

		for (int i = 0; i < 8; ++i)
		{
			sources[i].setPriority(priorities[i]);
			check(sources[i].getPriority() == priorities[i], __LINE__);
			handles[i] = soloud.play(sources[i]);
			check(handles[i] != 0, __LINE__);
		}

		check(soloud.getActiveVoiceCount() == 4, __LINE__);
		mixOnce(soloud);
		check(sources[3].mCalls > 0, __LINE__);
		check(sources[4].mCalls > 0, __LINE__);
		check(sources[1].mCalls > 0, __LINE__);
		check(sources[6].mCalls > 0, __LINE__);
		check(sources[0].mCalls == 0, __LINE__);
		check(sources[2].mCalls == 0, __LINE__);
		check(sources[5].mCalls == 0, __LINE__);
		check(sources[7].mCalls == 0, __LINE__);

		check(gCallbackOrder.size() == 4, __LINE__);
		check(gCallbackOrder[0] == 3, __LINE__);
		check(gCallbackOrder[1] == 4, __LINE__);
		check(gCallbackOrder[2] == 1, __LINE__);
		check(gCallbackOrder[3] == 6, __LINE__);

		resetProbes(sources, 8);
		soloud.setPriority(handles[5], 99);
		check(soloud.getPriority(handles[5]) == 99, __LINE__);
		check(soloud.getVoicePriority(handles[5]) == 99, __LINE__);
		check(soloud.getActiveVoiceCount() == 4, __LINE__);
		mixOnce(soloud);
		check(sources[5].mCalls > 0, __LINE__);
		check(gCallbackOrder.size() == 4, __LINE__);
		check(gCallbackOrder[0] == 5, __LINE__);

		soloud.deinit();
	}

	void testTriggerOrderWithoutPriorities()
	{
		SoLoud::Soloud soloud;
		check(soloud.init(SoLoud::Soloud::CLIP_ROUNDOFF, SoLoud::Soloud::NULLDRIVER, 44100, 2048, 2) == 0, __LINE__);
		check(soloud.setMaxActiveVoiceCount(2) == 0, __LINE__);

		ProbeSource sources[4] = { ProbeSource(0), ProbeSource(1), ProbeSource(2), ProbeSource(3) };
		resetProbes(sources, 4);
		for (int i = 0; i < 4; ++i)
		{
			check(soloud.play(sources[i]) != 0, __LINE__);
		}

		mixOnce(soloud);
		check(sources[0].mCalls > 0, __LINE__);
		check(sources[1].mCalls > 0, __LINE__);
		check(sources[2].mCalls == 0, __LINE__);
		check(sources[3].mCalls == 0, __LINE__);
		check(gCallbackOrder.size() == 2, __LINE__);
		check(gCallbackOrder[0] == 0, __LINE__);
		check(gCallbackOrder[1] == 1, __LINE__);

		soloud.deinit();
	}

	void testProtectedVoice()
	{
		SoLoud::Soloud soloud;
		check(soloud.init(SoLoud::Soloud::CLIP_ROUNDOFF, SoLoud::Soloud::NULLDRIVER, 44100, 2048, 2) == 0, __LINE__);
		check(soloud.setMaxActiveVoiceCount(1) == 0, __LINE__);

		ProbeSource normal(0);
		ProbeSource protectedSource(1);
		normal.setPriority(10);
		SoLoud::handle normalHandle = soloud.play(normal);
		SoLoud::handle protectedHandle = soloud.play(protectedSource);
		soloud.setProtectVoice(protectedHandle, true);

		check(normalHandle != 0, __LINE__);
		check(protectedHandle != 0, __LINE__);
		check(soloud.getActiveVoiceCount() == 1, __LINE__);
		mixOnce(soloud);
		check(normal.mCalls == 0, __LINE__);
		check(protectedSource.mCalls > 0, __LINE__);

		soloud.deinit();
	}

	void testHardVoiceLimit()
	{
		SoLoud::Soloud soloud;
		check(soloud.init(SoLoud::Soloud::CLIP_ROUNDOFF, SoLoud::Soloud::NULLDRIVER, 44100, 2048, 2) == 0, __LINE__);

		ProbeSource filler(0);
		for (int i = 0; i < VOICE_COUNT; ++i)
		{
			check(soloud.play(filler) != 0, __LINE__);
		}

		SoLoud::handle dropped = soloud.play(filler);
		check(dropped == 0, __LINE__);
		check(!soloud.isValidVoiceHandle(dropped), __LINE__);

		ProbeSource critical(1);
		critical.setPriority(1);
		SoLoud::handle criticalHandle = soloud.play(critical);
		check(criticalHandle != 0, __LINE__);
		check(soloud.getPriority(criticalHandle) == 1, __LINE__);
		check(soloud.getVoiceCount() == VOICE_COUNT, __LINE__);
		mixOnce(soloud);
		check(critical.mCalls > 0, __LINE__);

		soloud.deinit();
	}
}

int main()
{
	testPrioritySelection();
	testTriggerOrderWithoutPriorities();
	testProtectedVoice();
	testHardVoiceLimit();

	if (gFailures != 0)
	{
		printf("%d voice priority checks failed\n", gFailures);
		return 1;
	}
	printf("All voice priority checks passed.\n");
	return 0;
}
