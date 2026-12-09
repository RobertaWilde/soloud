/*
SoLoud audio engine
Copyright (c) 2013-2026 Jari Komppa

This software is provided 'as-is', without any express or implied
warranty. In no event will the authors be held liable for any damages
arising from the use of this software.

Permission is granted to anyone to use this software for any purpose,
including commercial applications, and to alter it and redistribute it
freely, subject to the following restrictions:

   1. The origin of this software must not be misrepresented; you must not
   claim that you wrote the original software. If you use this software
   in a product, an acknowledgment in the product documentation would be
   appreciated but is not required.

   2. Altered source versions must be plainly marked as such, and must not be
   misrepresented as being the original software.

   3. This notice may not be removed or altered from any source
   distribution.
*/

#include <string.h>
#include <math.h>
#include "soloud.h"
#include "soloud_error.h"
#include "soloud_looppoint.h"

namespace SoLoud
{
	static bool loopFinite(float aValue)
	{
		// This catches both NaN and infinities without requiring C99 math
		// classification functions on older toolchains.
		return aValue >= -3.402823466e+38f && aValue <= 3.402823466e+38f;
	}

	LoopPoint::LoopPoint()
	{
		reset();
	}

	result LoopPoint::getStatus() const
	{
		return mStatus;
	}

	bool LoopPoint::isConfigured() const
	{
		return mConfigured;
	}

	float LoopPoint::getSampleRate() const
	{
		return mSampleRate;
	}

	unsigned int LoopPoint::getChannels() const
	{
		return mChannels;
	}

	unsigned int LoopPoint::getStartFrame() const
	{
		return mStartFrame;
	}

	unsigned int LoopPoint::getEndFrame() const
	{
		return mEndFrame;
	}

	unsigned int LoopPoint::getLoopLength() const
	{
		return mConfigured ? mEndFrame - mStartFrame : 0;
	}

	unsigned int LoopPoint::getFadeFrames() const
	{
		return mFadeFrames;
	}

	unsigned int LoopPoint::getBufferBytes()
	{
		return sizeof(float) * (MAX_FADE_FRAMES * MAX_CHANNELS + MAX_FADE_FRAMES);
	}

	void LoopPoint::reset()
	{
		mStatus = SO_NO_ERROR;
		mConfigured = false;
		mHeadCaptured = false;
		mSampleRate = 0;
		mChannels = 0;
		mStartFrame = 0;
		mEndFrame = 0;
		mFadeFrames = 0;
		memset(mFadeWeight, 0, sizeof(mFadeWeight));
		memset(mHead, 0, sizeof(mHead));
	}

	result LoopPoint::configure(float aSampleRate, unsigned int aChannels,
		unsigned int aStartFrame, unsigned int aEndFrame,
		unsigned int aFadeFrames)
	{
		unsigned int resultCode = SO_NO_ERROR;
		unsigned int loopLength = 0;
		unsigned int fadeFrames = 0;

		if (!loopFinite(aSampleRate) || aSampleRate <= 0 ||
			aChannels == 0 || aChannels > MAX_CHANNELS ||
			aEndFrame <= aStartFrame)
		{
			resultCode = LOOP_POINT_INVALID;
		}

		if (resultCode == SO_NO_ERROR)
		{
			loopLength = aEndFrame - aStartFrame;
			if (loopLength >= 4)
			{
				fadeFrames = aFadeFrames;
				if (fadeFrames > MAX_FADE_FRAMES)
					fadeFrames = MAX_FADE_FRAMES;
				if (fadeFrames > loopLength / 2)
					fadeFrames = loopLength / 2;
			}
		}

		if (resultCode != SO_NO_ERROR)
		{
			mStatus = resultCode;
			mConfigured = false;
			mHeadCaptured = false;
			return resultCode;
		}

		mSampleRate = aSampleRate;
		mChannels = aChannels;
		mStartFrame = aStartFrame;
		mEndFrame = aEndFrame;
		mFadeFrames = fadeFrames;
		mHeadCaptured = false;
		mStatus = SO_NO_ERROR;
		mConfigured = true;

		unsigned int i;
		for (i = 0; i < mFadeFrames; i++)
		{
			// Raised cosine in/out. Weight 0 is almost entirely tail,
			// weight fadeFrames-1 is almost entirely head.
			double phase = M_PI * (double)(i + 1) / (double)(mFadeFrames + 1);
			mFadeWeight[i] = (float)(0.5 - 0.5 * cos(phase));
		}

		return SO_NO_ERROR;
	}

	result LoopPoint::configureFromTime(time aLoopPoint, time aEndPoint,
		float aSampleRate, unsigned int aChannels, unsigned int aFadeFrames)
	{
		if (!loopFinite((float)aLoopPoint) || !loopFinite((float)aEndPoint) ||
			!loopFinite(aSampleRate) || aSampleRate <= 0 ||
			aLoopPoint < 0 || aEndPoint <= aLoopPoint)
		{
			mStatus = LOOP_POINT_INVALID;
			mConfigured = false;
			mHeadCaptured = false;
			return LOOP_POINT_INVALID;
		}

		double start = floor(aLoopPoint * aSampleRate + 0.5);
		double end = floor(aEndPoint * aSampleRate + 0.5);

		if (start < 0 || end < 0 ||
			start > 4294967294.0 || end > 4294967294.0 ||
			(unsigned int)end <= (unsigned int)start)
		{
			mStatus = LOOP_POINT_INVALID;
			mConfigured = false;
			mHeadCaptured = false;
			return LOOP_POINT_INVALID;
		}

		return configure(aSampleRate, aChannels,
			(unsigned int)start, (unsigned int)end, aFadeFrames);
	}

	result LoopPoint::validateData(const float *aData, unsigned int aFrameCount,
		unsigned int aStride, float aSourceSampleRate) const
	{
		if (aData == 0 || mChannels == 0 ||
			aFrameCount < mEndFrame || aStride < aFrameCount)
			return LOOP_POINT_INVALID;

		float rateDiff = aSourceSampleRate - mSampleRate;
		if (rateDiff < 0)
			rateDiff = -rateDiff;
		float rateTolerance = mSampleRate * 0.000001f;
		if (rateTolerance < 1.0f)
			rateTolerance = 1.0f;
		if (rateDiff > rateTolerance)
			return LOOP_POINT_INVALID;

		unsigned int c, i;
		for (c = 0; c < mChannels; c++)
		{
			const float *channel = aData + c * aStride;
			for (i = 0; i < aFrameCount; i++)
			{
				if (!loopFinite(channel[i]))
					return CORRUPT_AUDIO_FRAME;
			}
		}
		return SO_NO_ERROR;
	}

	result LoopPoint::captureHead(const float *aData, unsigned int aStride,
		float aSourceSampleRate)
	{
		if (!mConfigured || aData == 0 || aStride < mFadeFrames)
			return LOOP_POINT_INVALID;

		float rateDiff = aSourceSampleRate - mSampleRate;
		if (rateDiff < 0)
			rateDiff = -rateDiff;
		float rateTolerance = mSampleRate * 0.000001f;
		if (rateTolerance < 1.0f)
			rateTolerance = 1.0f;
		if (rateDiff > rateTolerance)
			return LOOP_POINT_INVALID;

		unsigned int c, i;
		for (c = 0; c < mChannels; c++)
		{
			const float *channel = aData + c * aStride;
			float *head = mHead + c * MAX_FADE_FRAMES;
			for (i = 0; i < mFadeFrames; i++)
			{
				if (!loopFinite(channel[i]))
					return CORRUPT_AUDIO_FRAME;
			}
			memcpy(head, channel, sizeof(float) * mFadeFrames);
		}
		mHeadCaptured = true;
		return SO_NO_ERROR;
	}

	result LoopPoint::spliceChannel(float *aTail, const float *aHead,
		unsigned int aFadeOffset, unsigned int aFrames) const
	{
		if (!mConfigured || aTail == 0 || aHead == 0 ||
			aFadeOffset > mFadeFrames ||
			aFrames > mFadeFrames - aFadeOffset)
			return LOOP_POINT_INVALID;

		unsigned int i;
		for (i = 0; i < aFrames; i++)
		{
			float weight = mFadeWeight[aFadeOffset + i];
			aTail[i] = aTail[i] * (1.0f - weight) + aHead[i] * weight;
		}
		return SO_NO_ERROR;
	}

	result LoopPoint::spliceCachedChannel(float *aTail, unsigned int aChannel,
		unsigned int aFadeOffset, unsigned int aFrames) const
	{
		if (!mHeadCaptured || aChannel >= mChannels)
			return LOOP_POINT_INVALID;
		return spliceChannel(aTail, mHead + aChannel * MAX_FADE_FRAMES,
			aFadeOffset, aFrames);
	}
};
