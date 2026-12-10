#include "soloud_handle_lifecycle.h"

#include <atomic>
#include <cstdio>
#include <thread>
#include <vector>

using SoLoud::HandleLifecycle::Handle;
using SoLoud::HandleLifecycle::TypedHandleLifecycleTable;

namespace
{
	struct AudioVoice
	{
		unsigned int id;
		float volume;

		explicit AudioVoice(unsigned int aId)
			: id(aId)
			, volume(1.0f)
		{
		}

		void setVolume(float aVolume)
		{
			volume = aVolume;
		}
	};

	void releaseAudioVoice(void *aPayload, Handle aHandle, void * /*aUserData*/)
	{
		delete static_cast<AudioVoice *>(aPayload);
		std::printf("release callback: handle=%u\n", aHandle);
	}
}

int main()
{
	TypedHandleLifecycleTable<AudioVoice, 16> table(releaseAudioVoice);
	std::vector<Handle> handles;

	for (unsigned int i = 0; i < 4; ++i)
	{
		handles.push_back(table.acquire(new AudioVoice(i)));
	}

	for (Handle handle : handles)
	{
		table.visit(handle, [](AudioVoice &voice) {
			voice.setVolume(0.5f);
		});
	}

	table.release(handles[0]);
	std::printf("released handle valid=%d; duplicate release=%d\n",
	            table.isValid(handles[0]),
	            table.release(handles[0]));

	std::atomic<int> concurrentSuccesses(0);
	std::vector<std::thread> threads;
	for (int i = 0; i < 8; ++i)
	{
		threads.emplace_back([&]() {
			if (table.release(handles[1]))
			{
				concurrentSuccesses.fetch_add(1, std::memory_order_relaxed);
			}
		});
	}
	for (std::thread &thread : threads)
	{
		thread.join();
	}

	std::printf("concurrent release winners=%d (expected 1)\n", concurrentSuccesses.load());

	for (std::size_t i = 2; i < handles.size(); ++i)
	{
		table.release(handles[i]);
	}

	return concurrentSuccesses.load() == 1 ? 0 : 1;
}
