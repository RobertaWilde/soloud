/*
SoLoud audio engine
Copyright (c) 2013-2018 Jari Komppa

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
#include <stdio.h>
#include <stdlib.h>
#include "soloud.h"
#include "dr_flac.h"
#include "dr_mp3.h"
#include "dr_wav.h"
#include "soloud_wavstream.h"
#include "soloud_file.h"
#include "stb_vorbis.h"

namespace SoLoud
{
	static bool streamSamplesValid(const float *aData, unsigned int aLength)
	{
		unsigned int i;
		for (i = 0; i < aLength; i++)
		{
			if (!(aData[i] >= -3.402823466e+38f &&
				aData[i] <= 3.402823466e+38f))
				return false;
		}
		return true;
	}

	static unsigned int streamLoopStartFrame(time aLoopPoint, float aSampleRate)
	{
		double frame = floor(aLoopPoint * (double)aSampleRate + 0.5);
		if (frame < 0)
			return 0;
		if (frame > 4294967294.0)
			return ~0u;
		return (unsigned int)frame;
	}

	size_t drflac_read_func(void* pUserData, void* pBufferOut, size_t bytesToRead)
	{
		File *fp = (File*)pUserData;
		return fp->read((unsigned char*)pBufferOut, (unsigned int)bytesToRead);
	}

	size_t drmp3_read_func(void* pUserData, void* pBufferOut, size_t bytesToRead)
	{
		File *fp = (File*)pUserData;
		return fp->read((unsigned char*)pBufferOut, (unsigned int)bytesToRead);
	}

	size_t drwav_read_func(void* pUserData, void* pBufferOut, size_t bytesToRead)
	{
		File *fp = (File*)pUserData;
		return fp->read((unsigned char*)pBufferOut, (unsigned int)bytesToRead);
	}

	drflac_bool32 drflac_seek_func(void* pUserData, int offset, drflac_seek_origin origin)
	{
		File *fp = (File*)pUserData;
		if (origin != drflac_seek_origin_start)
			offset += fp->pos();
		fp->seek(offset);
		return 1;
	}

	drmp3_bool32 drmp3_seek_func(void* pUserData, int offset, drmp3_seek_origin origin)
	{
		File *fp = (File*)pUserData;
		if (origin != drmp3_seek_origin_start)
			offset += fp->pos();
		fp->seek(offset);
		return 1;
	}

	drmp3_bool32 drwav_seek_func(void* pUserData, int offset, drwav_seek_origin origin)
	{
		File *fp = (File*)pUserData;
		if (origin != drwav_seek_origin_start)
			offset += fp->pos();
		fp->seek(offset);
		return 1;
	}

	WavStreamInstance::WavStreamInstance(WavStream *aParent)
	{
		mOggFrameSize = 0;
		mParent = aParent;
		mOffset = 0;
		mCodec.mOgg = 0;
		mCodec.mFlac = 0;
		mFile = 0;
		mLoopPointConfigured = false;
		mConfiguredLoopPoint = 0;
		if (aParent->mMemFile)
		{
			MemoryFile *mf = new MemoryFile();
			mFile = mf;
			mf->openMem(aParent->mMemFile->getMemPtr(), aParent->mMemFile->length(), false, false);
		}
		else
		if (aParent->mFilename)
		{
			DiskFile *df = new DiskFile;
			mFile = df;
			df->open(aParent->mFilename);
		}
		else
		if (aParent->mStreamFile)
		{
			mFile = aParent->mStreamFile;
			mFile->seek(0); // stb_vorbis assumes file offset to be at start of ogg
		}
		else
		{
			return;
		}
		
		if (mFile)
		{
			if (mParent->mFiletype == WAVSTREAM_WAV)
			{
				mCodec.mWav = new drwav;
				if (!drwav_init(mCodec.mWav, drwav_read_func, drwav_seek_func, (void*)mFile, NULL))
				{
					delete mCodec.mWav;
					mCodec.mWav = 0;
					if (mFile != mParent->mStreamFile)
						delete mFile;
					mFile = 0;
				}
			}
			else
			if (mParent->mFiletype == WAVSTREAM_OGG)
			{
				int e;

				mCodec.mOgg = stb_vorbis_open_file((Soloud_Filehack *)mFile, 0, &e, 0);

				if (!mCodec.mOgg)
				{
					if (mFile != mParent->mStreamFile)
						delete mFile;
					mFile = 0;
				}
				mOggFrameSize = 0;
				mOggFrameOffset = 0;
				mOggOutputs = 0;
			}
			else
			if (mParent->mFiletype == WAVSTREAM_FLAC)
			{
				mCodec.mFlac = drflac_open(drflac_read_func, drflac_seek_func, (void*)mFile, NULL);
				if (!mCodec.mFlac)
				{
					if (mFile != mParent->mStreamFile)
						delete mFile;
					mFile = 0;
				}
			}
			else
			if (mParent->mFiletype == WAVSTREAM_MP3)
			{
				mCodec.mMp3 = new drmp3;
				if (!drmp3_init(mCodec.mMp3, drmp3_read_func, drmp3_seek_func, (void*)mFile, NULL))
				{
					delete mCodec.mMp3;
					mCodec.mMp3 = 0;
					if (mFile != mParent->mStreamFile)
						delete mFile;
					mFile = 0;
				}
			}
			else
			{
				if (mFile != mParent->mStreamFile)
					delete mFile;
				mFile = NULL;
				return;
			}
		}
	}

	WavStreamInstance::~WavStreamInstance()
	{
		switch (mParent->mFiletype)
		{
		case WAVSTREAM_OGG:
			if (mCodec.mOgg)
			{
				stb_vorbis_close(mCodec.mOgg);
			}
			break;
		case WAVSTREAM_FLAC:
			if (mCodec.mFlac)
			{
				drflac_close(mCodec.mFlac);
			}
			break;
		case WAVSTREAM_MP3:
			if (mCodec.mMp3)
			{
				drmp3_uninit(mCodec.mMp3);
				delete mCodec.mMp3;
				mCodec.mMp3 = 0;
			}
			break;
		case WAVSTREAM_WAV:
			if (mCodec.mWav)
			{
				drwav_uninit(mCodec.mWav);
				delete mCodec.mWav;
				mCodec.mWav = 0;
			}
			break;
		}
		if (mFile != mParent->mStreamFile)
		{
			delete mFile;
		}
	}

	static int getOggData(float **aOggOutputs, float *aBuffer, int aSamples, int aPitch, int aFrameSize, int aFrameOffset, int aChannels)
	{			
		if (aFrameSize <= 0)
			return 0;

		int samples = aSamples;
		if (aFrameSize - aFrameOffset < samples)
		{
			samples = aFrameSize - aFrameOffset;
		}

		int i;
		for (i = 0; i < aChannels; i++)
		{
			memcpy(aBuffer + aPitch * i, aOggOutputs[i] + aFrameOffset, sizeof(float) * samples);
		}
		return samples;
	}

	

	unsigned int WavStreamInstance::getAudio(float *aBuffer, unsigned int aSamplesToRead, unsigned int aBufferSize)
	{
		if (mFile == NULL || mParent == NULL || mParent->mSampleCount == 0)
			return 0;

		bool looping = (mFlags & AudioSourceInstance::LOOPING) != 0;
		unsigned int loopStart = 0;
		unsigned int fadeFrames = 0;
		unsigned int end = mParent->mSampleCount;

		if (looping)
		{
			prepareLoop_internal(looping, loopStart, fadeFrames);
			if (!looping)
				mFlags &= ~AudioSourceInstance::LOOPING;
		}

		unsigned int fadeStart = end - fadeFrames;
		unsigned int written = 0;
		while (written < aSamplesToRead)
		{
			if (mOffset >= end)
			{
				if (!looping)
					break;
				result seekResult = seekFrame_internal(loopStart + fadeFrames);
				if (seekResult != SO_NO_ERROR)
				{
					mLoopPointStatus = seekResult;
					looping = false;
					mFlags &= ~AudioSourceInstance::LOOPING;
					break;
				}
				mLoopCount++;
			}

			if (!looping || mOffset < loopStart)
			{
				unsigned int limit = looping ? loopStart : end;
				if (mOffset > limit)
					limit = end;
				unsigned int count = limit - mOffset;
				if (count > aSamplesToRead - written)
					count = aSamplesToRead - written;
				if (count == 0)
					break;
				unsigned int got = 0;
				result readResult = readFrames_internal(
					aBuffer + written, count, aBufferSize, &got);
				if (readResult != SO_NO_ERROR)
				{
					mLoopPointStatus = readResult;
					looping = false;
					mFlags &= ~AudioSourceInstance::LOOPING;
					break;
				}
				mOffset += got;
				written += got;
				if (got < count)
				{
					mLoopPointStatus = CORRUPT_AUDIO_FRAME;
					looping = false;
					mFlags &= ~AudioSourceInstance::LOOPING;
					break;
				}
				continue;
			}

			if (mOffset < fadeStart)
			{
				unsigned int count = fadeStart - mOffset;
				if (count > aSamplesToRead - written)
					count = aSamplesToRead - written;
				if (count == 0)
					break;
				unsigned int got = 0;
				result readResult = readFrames_internal(
					aBuffer + written, count, aBufferSize, &got);
				if (readResult != SO_NO_ERROR)
				{
					mLoopPointStatus = readResult;
					looping = false;
					mFlags &= ~AudioSourceInstance::LOOPING;
					break;
				}
				mOffset += got;
				written += got;
				if (got < count)
				{
					mLoopPointStatus = CORRUPT_AUDIO_FRAME;
					looping = false;
					mFlags &= ~AudioSourceInstance::LOOPING;
					break;
				}
				continue;
			}

			unsigned int fadeOffset = mOffset - fadeStart;
			unsigned int count = end - mOffset;
			if (count > fadeFrames - fadeOffset)
				count = fadeFrames - fadeOffset;
			if (count > aSamplesToRead - written)
				count = aSamplesToRead - written;
			if (count == 0)
			{
				mOffset = end;
				continue;
			}

			unsigned int got = 0;
			result readResult = readFrames_internal(
				aBuffer + written, count, aBufferSize, &got);
			if (readResult != SO_NO_ERROR)
			{
				mLoopPointStatus = readResult;
				looping = false;
				mFlags &= ~AudioSourceInstance::LOOPING;
				break;
			}
			if (got < count)
			{
				mLoopPointStatus = CORRUPT_AUDIO_FRAME;
				looping = false;
				mFlags &= ~AudioSourceInstance::LOOPING;
				break;
			}

			unsigned int c;
			for (c = 0; c < mChannels; c++)
			{
				mLoopPointSplicer.spliceCachedChannel(
					aBuffer + c * aBufferSize + written,
					c, fadeOffset, got);
			}
			mOffset += got;
			written += got;
		}
		return written;
	}

	result WavStreamInstance::readFrames_internal(float *aBuffer, unsigned int aFrames,
		unsigned int aStride, unsigned int *aRead)
	{
		if (aBuffer == NULL || aRead == NULL || mFile == NULL)
			return INVALID_PARAMETER;

		*aRead = 0;
		float tmp[512 * MAX_CHANNELS];
		unsigned int offset = 0;

		switch (mParent->mFiletype)
		{
		case WAVSTREAM_FLAC:
			{
				if (mCodec.mFlac == NULL || mCodec.mFlac->channels > MAX_CHANNELS)
					return CORRUPT_AUDIO_FRAME;
				while (offset < aFrames)
				{
					unsigned int blockSize = aFrames - offset;
					if (blockSize > 512)
						blockSize = 512;
					unsigned int got = (unsigned int)drflac_read_pcm_frames_f32(
						mCodec.mFlac, blockSize, tmp);
					if (got == 0)
						break;
					unsigned int j, k;
					for (j = 0; j < got; j++)
						for (k = 0; k < mChannels; k++)
							aBuffer[k * aStride + offset + j] =
								tmp[j * mCodec.mFlac->channels + k];
					offset += got;
				}
			}
			break;
		case WAVSTREAM_MP3:
			{
				if (mCodec.mMp3 == NULL || mCodec.mMp3->channels > MAX_CHANNELS)
					return CORRUPT_AUDIO_FRAME;
				while (offset < aFrames)
				{
					unsigned int blockSize = aFrames - offset;
					if (blockSize > 512)
						blockSize = 512;
					unsigned int got = (unsigned int)drmp3_read_pcm_frames_f32(
						mCodec.mMp3, blockSize, tmp);
					if (got == 0)
						break;
					unsigned int j, k;
					for (j = 0; j < got; j++)
						for (k = 0; k < mChannels; k++)
							aBuffer[k * aStride + offset + j] =
								tmp[j * mCodec.mMp3->channels + k];
					offset += got;
				}
			}
			break;
		case WAVSTREAM_OGG:
			{
				while (offset < aFrames)
				{
					if (mOggFrameOffset >= mOggFrameSize)
					{
						mOggFrameSize = stb_vorbis_get_frame_float(
							mCodec.mOgg, NULL, &mOggOutputs);
						mOggFrameOffset = 0;
						if (mOggFrameSize == 0)
							break;
					}
					int got = getOggData(mOggOutputs,
						aBuffer + offset, aFrames - offset, aStride,
						mOggFrameSize, mOggFrameOffset, mChannels);
					if (got == 0)
						break;
					offset += (unsigned int)got;
					mOggFrameOffset += (unsigned int)got;
				}
			}
			break;
		case WAVSTREAM_WAV:
			{
				if (mCodec.mWav == NULL || mCodec.mWav->channels > MAX_CHANNELS)
					return CORRUPT_AUDIO_FRAME;
				while (offset < aFrames)
				{
					unsigned int blockSize = aFrames - offset;
					if (blockSize > 512)
						blockSize = 512;
					unsigned int got = (unsigned int)drwav_read_pcm_frames_f32(
						mCodec.mWav, blockSize, tmp);
					if (got == 0)
						break;
					unsigned int j, k;
					for (j = 0; j < got; j++)
						for (k = 0; k < mChannels; k++)
							aBuffer[k * aStride + offset + j] =
								tmp[j * mCodec.mWav->channels + k];
					offset += got;
				}
			}
			break;
		default:
			return INVALID_PARAMETER;
		}

		unsigned int c;
		for (c = 0; c < mChannels; c++)
		{
			if (!streamSamplesValid(aBuffer + c * aStride, offset))
				return CORRUPT_AUDIO_FRAME;
		}
		*aRead = offset;
		if (offset == 0 && aFrames != 0)
			return CORRUPT_AUDIO_FRAME;
		return SO_NO_ERROR;
	}

	result WavStreamInstance::seekFrame_internal(unsigned int aFrame)
	{
		if (mFile == NULL || aFrame > mParent->mSampleCount)
			return INVALID_PARAMETER;

		bool ok = false;
		switch (mParent->mFiletype)
		{
		case WAVSTREAM_OGG:
			ok = stb_vorbis_seek(mCodec.mOgg, aFrame) != 0;
			mOggFrameSize = 0;
			mOggFrameOffset = 0;
			mOggOutputs = 0;
			break;
		case WAVSTREAM_FLAC:
			ok = drflac_seek_to_pcm_frame(mCodec.mFlac, aFrame) != 0;
			break;
		case WAVSTREAM_MP3:
			ok = drmp3_seek_to_pcm_frame(mCodec.mMp3, aFrame) != 0;
			break;
		case WAVSTREAM_WAV:
			ok = drwav_seek_to_pcm_frame(mCodec.mWav, aFrame) != 0;
			break;
		default:
			return INVALID_PARAMETER;
		}
		if (!ok)
			return CORRUPT_AUDIO_FRAME;

		mOffset = aFrame;
		mStreamPosition = aFrame / (double)mBaseSamplerate;
		return SO_NO_ERROR;
	}

	result WavStreamInstance::prepareLoop_internal(bool &aLooping,
		unsigned int &aLoopStart, unsigned int &aFadeFrames)
	{
		result res = validateLoopPoint(mLoopPoint);
		if (res != SO_NO_ERROR)
		{
			mLoopPointStatus = res;
			aLooping = false;
			return res;
		}

		aLoopStart = streamLoopStartFrame(mLoopPoint, mParent->mBaseSamplerate);
		if (!mLoopPointConfigured || mConfiguredLoopPoint != mLoopPoint)
		{
			res = mLoopPointSplicer.configure(mParent->mBaseSamplerate,
				mChannels, aLoopStart, mParent->mSampleCount,
				LoopPoint::MAX_FADE_FRAMES);
			if (res != SO_NO_ERROR)
			{
				mLoopPointStatus = res;
				aLooping = false;
				return res;
			}

			unsigned int fadeFrames = mLoopPointSplicer.getFadeFrames();
			if (fadeFrames > 0)
			{
				unsigned int savedOffset = mOffset;
				float head[LoopPoint::MAX_FADE_FRAMES * MAX_CHANNELS];
				unsigned int got = 0;

				res = seekFrame_internal(aLoopStart);
				if (res == SO_NO_ERROR)
				{
					res = readFrames_internal(head,
						fadeFrames, LoopPoint::MAX_FADE_FRAMES, &got);
				}
				if (res == SO_NO_ERROR && got != fadeFrames)
					res = CORRUPT_AUDIO_FRAME;
				if (res == SO_NO_ERROR)
				{
					res = mLoopPointSplicer.captureHead(
						head, LoopPoint::MAX_FADE_FRAMES,
						mParent->mBaseSamplerate);
				}

				result restoreResult = seekFrame_internal(savedOffset);
				if (restoreResult != SO_NO_ERROR)
					res = restoreResult;
				if (res != SO_NO_ERROR)
				{
					mLoopPointStatus = res;
					aLooping = false;
					return res;
				}
			}

			mConfiguredLoopPoint = mLoopPoint;
			mLoopPointConfigured = true;
		}

		aFadeFrames = mLoopPointSplicer.getFadeFrames();
		mLoopPointStatus = SO_NO_ERROR;
		return SO_NO_ERROR;
	}


	result WavStreamInstance::seek(double aSeconds, float* mScratch, unsigned int mScratchSize)
	{
		(void)mScratch;
		(void)mScratchSize;
		if (mFile == NULL || !(aSeconds >= 0) || !(mSamplerate > 0))
			return INVALID_PARAMETER;
		double frame = floor(aSeconds * (double)mSamplerate + 0.5);
		if (frame < 0 || frame > mParent->mSampleCount)
			return INVALID_PARAMETER;
		return seekFrame_internal((unsigned int)frame);
	}

	result WavStreamInstance::rewind()
	{
		if (mFile == NULL)
			return INVALID_PARAMETER;
		return seekFrame_internal(0);
	}

	bool WavStreamInstance::hasEnded()
	{
		if (mParent == NULL || mFile == NULL)
			return 1;
		if (mOffset >= mParent->mSampleCount)
		{
			return 1;
		}
		return 0;
	}

	result WavStreamInstance::validateLoopPoint(time aLoopPoint)
	{
		result res = AudioSourceInstance::validateLoopPoint(aLoopPoint);
		if (res != SO_NO_ERROR)
			return res;
		if (mParent == NULL || mParent->mSampleCount == 0 ||
			mParent->mBaseSamplerate <= 0)
			return LOOP_POINT_INVALID;
		double frame = floor(aLoopPoint * (double)mParent->mBaseSamplerate + 0.5);
		if (frame >= (double)mParent->mSampleCount)
			return LOOP_POINT_INVALID;
		return SO_NO_ERROR;
	}

	WavStream::WavStream()
	{
		mFilename = 0;
		mSampleCount = 0;
		mFiletype = WAVSTREAM_WAV;
		mMemFile = 0;
		mStreamFile = 0;
	}
	
	WavStream::~WavStream()
	{
		stop();
		delete[] mFilename;
		delete mMemFile;
	}
	
#define MAKEDWORD(a,b,c,d) (((d) << 24) | ((c) << 16) | ((b) << 8) | (a))

	result WavStream::loadwav(File * fp)
	{
		fp->seek(0);
		drwav decoder;

		if (!drwav_init(&decoder, drwav_read_func, drwav_seek_func, (void*)fp, NULL))
			return FILE_LOAD_FAILED;

		mChannels = decoder.channels;
		if (mChannels == 0 || mChannels > MAX_CHANNELS ||
			decoder.totalPCMFrameCount == 0)
		{
			drwav_uninit(&decoder);
			return FILE_LOAD_FAILED;
		}

		mBaseSamplerate = (float)decoder.sampleRate;
		mSampleCount = (unsigned int)decoder.totalPCMFrameCount;
		mFiletype = WAVSTREAM_WAV;
		drwav_uninit(&decoder);

		return SO_NO_ERROR;
	}

	result WavStream::loadogg(File * fp)
	{
		fp->seek(0);
		int e;
		stb_vorbis *v;
		v = stb_vorbis_open_file((Soloud_Filehack *)fp, 0, &e, 0);
		if (v == NULL)
			return FILE_LOAD_FAILED;
		stb_vorbis_info info = stb_vorbis_get_info(v);
		mChannels = info.channels;
		if (info.channels > MAX_CHANNELS)
		{
			mChannels = MAX_CHANNELS;
		}
		mBaseSamplerate = (float)info.sample_rate;
		int samples = stb_vorbis_stream_length_in_samples(v);
		stb_vorbis_close(v);
		mFiletype = WAVSTREAM_OGG;

		mSampleCount = samples;
		if (mSampleCount == 0)
			return FILE_LOAD_FAILED;

		return 0;
	}

	result WavStream::loadflac(File * fp)
	{
		fp->seek(0);
		drflac* decoder = drflac_open(drflac_read_func, drflac_seek_func, (void*)fp, NULL);

		if (decoder == NULL)
			return FILE_LOAD_FAILED;
		
		mChannels = decoder->channels;
		if (mChannels == 0 || mChannels > MAX_CHANNELS ||
			decoder->totalPCMFrameCount == 0)
		{
			drflac_close(decoder);
			return FILE_LOAD_FAILED;
		}

		mBaseSamplerate = (float)decoder->sampleRate;
		mSampleCount = (unsigned int)decoder->totalPCMFrameCount;
		mFiletype = WAVSTREAM_FLAC;
		drflac_close(decoder);

		return SO_NO_ERROR;
	}

	result WavStream::loadmp3(File * fp)
	{
		fp->seek(0);
		drmp3 decoder;
		if (!drmp3_init(&decoder, drmp3_read_func, drmp3_seek_func, (void*)fp, NULL))
			return FILE_LOAD_FAILED;


		mChannels = decoder.channels;
		if (mChannels == 0 || mChannels > MAX_CHANNELS)
		{
			drmp3_uninit(&decoder);
			return FILE_LOAD_FAILED;
		}

		drmp3_uint64 samples = drmp3_get_pcm_frame_count(&decoder);
		if (samples == 0)
		{
			drmp3_uninit(&decoder);
			return FILE_LOAD_FAILED;
		}

		mBaseSamplerate = (float)decoder.sampleRate;
		mSampleCount = (unsigned int)samples;
		mFiletype = WAVSTREAM_MP3;
		drmp3_uninit(&decoder);

		return SO_NO_ERROR;
	}

	result WavStream::load(const char *aFilename)
	{
		delete[] mFilename;
		delete mMemFile;
		mMemFile = 0;
		mFilename = 0;
		mSampleCount = 0;
		DiskFile fp;
		int res = fp.open(aFilename);
		if (res != SO_NO_ERROR)
			return res;
		
		int len = (int)strlen(aFilename);
		mFilename = new char[len+1];		
		memcpy(mFilename, aFilename, len);
		mFilename[len] = 0;
		
		res = parse(&fp);

		if (res != SO_NO_ERROR)
		{
			delete[] mFilename;
			mFilename = 0;
			return res;
		}

		return 0;
	}

	result WavStream::loadMem(const unsigned char *aData, unsigned int aDataLen, bool aCopy, bool aTakeOwnership)
	{
		delete[] mFilename;
		delete mMemFile;
		mStreamFile = 0;
		mMemFile = 0;
		mFilename = 0;
		mSampleCount = 0;

		if (aData == NULL || aDataLen == 0)
			return INVALID_PARAMETER;

		MemoryFile *mf = new MemoryFile();
		int res = mf->openMem(aData, aDataLen, aCopy, aTakeOwnership);
		if (res != SO_NO_ERROR)
		{
			delete mf;
			return res;
		}

		res = parse(mf);

		if (res != SO_NO_ERROR)
		{
			delete mf;
			return res;
		}

		mMemFile = mf;

		return 0;
	}

	result WavStream::loadToMem(const char *aFilename)
	{
		DiskFile df;
		int res = df.open(aFilename);
		if (res == SO_NO_ERROR)
		{
			res = loadFileToMem(&df);
		}
		return res;
	}

	result WavStream::loadFile(File *aFile)
	{
		delete[] mFilename;
		delete mMemFile;
		mStreamFile = 0;
		mMemFile = 0;
		mFilename = 0;
		mSampleCount = 0;

		int res = parse(aFile);

		if (res != SO_NO_ERROR)
		{
			return res;
		}

		mStreamFile = aFile;

		return 0;
	}

	result WavStream::loadFileToMem(File *aFile)
	{
		delete[] mFilename;
		delete mMemFile;
		mStreamFile = 0;
		mMemFile = 0;
		mFilename = 0;
		mSampleCount = 0;

		MemoryFile *mf = new MemoryFile();
		int res = mf->openFileToMem(aFile);
		if (res != SO_NO_ERROR)
		{
			delete mf;
			return res;
		}

		res = parse(mf);

		if (res != SO_NO_ERROR)
		{
			delete mf;
			return res;
		}

		mMemFile = mf;

		return res;
	}


	result WavStream::parse(File *aFile)
	{
		int tag = aFile->read32();
		int res = SO_NO_ERROR;
		if (tag == MAKEDWORD('O', 'g', 'g', 'S'))
		{
			res = loadogg(aFile);
		}
		else
		if (tag == MAKEDWORD('R', 'I', 'F', 'F'))
		{
			res = loadwav(aFile);
		}
		else
		if (tag == MAKEDWORD('f', 'L', 'a', 'C'))
		{
			res = loadflac(aFile);
		}
		else
		if (loadmp3(aFile) == SO_NO_ERROR)
		{
			res = SO_NO_ERROR;
		}
		else
		{
			res = FILE_LOAD_FAILED;
		}
		return res;
	}

	AudioSourceInstance *WavStream::createInstance()
	{
		return new WavStreamInstance(this);
	}

	double WavStream::getLength()
	{
		if (mBaseSamplerate == 0)
			return 0;
		return mSampleCount / mBaseSamplerate;
	}

	result WavStream::validateLoopPoint(time aLoopPoint)
	{
		result res = AudioSource::validateLoopPoint(aLoopPoint);
		if (res != SO_NO_ERROR)
			return res;
		if (mSampleCount == 0 || mBaseSamplerate <= 0)
			return LOOP_POINT_INVALID;
		double frame = floor(aLoopPoint * (double)mBaseSamplerate + 0.5);
		if (frame >= (double)mSampleCount)
			return LOOP_POINT_INVALID;
		return SO_NO_ERROR;
	}
};
