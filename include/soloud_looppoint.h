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

#ifndef SOLOUD_LOOPPOINT_H
#define SOLOUD_LOOPPOINT_H

#include "soloud.h"

namespace SoLoud
{
	// Fixed-size loop point splicer. The internal storage does not grow with
	// the length of the source material.
	class LoopPoint
	{
	public:
		enum
		{
			// Hard upper bound for the crossfade, in frames.
			MAX_FADE_FRAMES = 64
		};

		LoopPoint();

		// Configure an exclusive frame range [aStartFrame, aEndFrame).
		// aFadeFrames is clamped to both MAX_FADE_FRAMES and the loop length.
		result configure(float aSampleRate, unsigned int aChannels,
			unsigned int aStartFrame, unsigned int aEndFrame,
			unsigned int aFadeFrames = MAX_FADE_FRAMES);

		// Configure from seconds. Sample positions are quantized to the nearest
		// frame so repeated loops do not accumulate rounding error.
		result configureFromTime(time aLoopPoint, time aEndPoint,
			float aSampleRate, unsigned int aChannels,
			unsigned int aFadeFrames = MAX_FADE_FRAMES);

		result getStatus() const;
		bool isConfigured() const;
		float getSampleRate() const;
		unsigned int getChannels() const;
		unsigned int getStartFrame() const;
		unsigned int getEndFrame() const;
		unsigned int getLoopLength() const;
		unsigned int getFadeFrames() const;

		// Validate all frames in the planar source. Rejects non-finite samples,
		// sample-rate mismatches, missing data and too-short channel strides.
		result validateData(const float *aData, unsigned int aFrameCount,
			unsigned int aStride, float aSourceSampleRate) const;

		// Capture a planar block whose first frame is the configured start
		// frame. This is the only variable data cached by the splicer.
		result captureHead(const float *aData, unsigned int aStride,
			float aSourceSampleRate);

		// Crossfade the tail with the head. aFadeOffset is in [0, fadeFrames).
		// The head pointer must refer to the configured start frame.
		result spliceChannel(float *aTail, const float *aHead,
			unsigned int aFadeOffset, unsigned int aFrames) const;

		result spliceCachedChannel(float *aTail, unsigned int aChannel,
			unsigned int aFadeOffset, unsigned int aFrames) const;

		// Bytes reserved per LoopPoint instance. Independent of source length.
		static unsigned int getBufferBytes();

		void reset();

	private:
		result mStatus;
		bool mConfigured;
		bool mHeadCaptured;
		float mSampleRate;
		unsigned int mChannels;
		unsigned int mStartFrame;
		unsigned int mEndFrame;
		unsigned int mFadeFrames;
		float mFadeWeight[MAX_FADE_FRAMES];
		float mHead[MAX_FADE_FRAMES * MAX_CHANNELS];
	};
};

#endif
