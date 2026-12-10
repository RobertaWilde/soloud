#include "soloud_handle_lifecycle.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdint>
#include <random>
#include <thread>
#include <vector>

using SoLoud::HandleLifecycle::Handle;
using SoLoud::HandleLifecycle::HandleLifecycleTable;

template <uint32_t aCapacity>
using HandleTable = SoLoud::HandleLifecycle::HandleLifecycleTable<aCapacity>;

namespace
{
	std::atomic<int> gCheckCount(0);
	std::atomic<int> gFailureCount(0);

	#define CHECK(condition)                                                                          \
		do                                                                                           \
		{                                                                                            \
			gCheckCount.fetch_add(1, std::memory_order_relaxed);                                    \
			if (!(condition))                                                                        \
			{                                                                                        \
				gFailureCount.fetch_add(1, std::memory_order_relaxed);                               \
				std::printf("CHECK failed at %s:%d: %s\n", __FILE__, __LINE__, #condition);        \
			}                                                                                        \
		} while (0)

	void countReleaseCallback(void * /*aPayload*/, Handle /*aHandle*/, void *aUserData)
	{
		static_cast<std::atomic<int> *>(aUserData)->fetch_add(1, std::memory_order_relaxed);
	}

	struct StressVoice
	{
		uint32_t id;
		std::atomic<int> readCount;
		uint32_t canary;

		StressVoice(uint32_t aId)
			: id(aId)
			, readCount(0)
			, canary(0xc0ffeeu)
		{
		}

		void touch()
		{
			readCount.fetch_add(1, std::memory_order_relaxed);
		}
	};

	std::atomic<int> gDeletedVoiceCount(0);

	void deleteStressVoiceCallback(void *aPayload, Handle /*aHandle*/, void * /*aUserData*/)
	{
		delete static_cast<StressVoice *>(aPayload);
		gDeletedVoiceCount.fetch_add(1, std::memory_order_release);
	}

	void testNormalDuplicateAndUseAfterRelease()
	{
		HandleTable<8> table;
		int payload = 42;

		Handle handle = table.acquire(&payload);
		CHECK(handle != SoLoud::HandleLifecycle::kInvalidHandle);
		CHECK(table.isValid(handle));

		{
			auto access = table.access(handle);
			CHECK(access.valid());
			CHECK(static_cast<int *>(access.get()) == &payload);
			CHECK(access.as<int>() == &payload);
		}

		bool visited = false;
		CHECK(table.visit(handle, [&](void *aPayload) {
			CHECK(aPayload == &payload);
			*static_cast<int *>(aPayload) = 43;
			visited = true;
		}));
		CHECK(visited);
		CHECK(payload == 43);

		CHECK(table.release(handle));
		CHECK(!table.isValid(handle));
		CHECK(!table.release(handle));
		CHECK(!table.visit(handle, [](void *) { CHECK(false); }));

		{
			auto access = table.access(handle);
			CHECK(!access);
			CHECK(access.get() == 0);
		}

		Handle replacement = table.acquire(&payload);
		CHECK(replacement != handle);
		CHECK(table.isValid(replacement));
		CHECK(!table.isValid(handle));
		CHECK(table.release(replacement));
		CHECK(table.activeCount() == 0);
	}

	void testReleaseCallbackExactlyOnce()
	{
		std::atomic<int> callbackCount(0);
		HandleTable<4> table(countReleaseCallback, &callbackCount);
		int payload = 1;
		Handle handle = table.acquire(&payload);

		CHECK(table.release(handle));
		CHECK(callbackCount.load() == 1);
		CHECK(!table.release(handle));
		CHECK(callbackCount.load() == 1);
		CHECK(!table.isValid(handle));
	}

	void testHardCapacity()
	{
		constexpr uint32_t capacity = 4;
		HandleTable<capacity> table;
		std::vector<int> payloads(capacity);
		std::vector<Handle> handles;

		for (uint32_t i = 0; i < capacity; ++i)
		{
			handles.push_back(table.acquire(&payloads[i]));
			CHECK(handles[i] != 0);
		}

		CHECK(table.capacity() == capacity);
		CHECK(table.activeCount() == capacity);
		CHECK(table.freeCount() == 0);
		CHECK(table.acquire(&payloads[0]) == 0);

		CHECK(table.release(handles[0]));
		Handle replacement = table.acquire(&payloads[0]);
		CHECK(replacement != handles[0]);
		CHECK(table.activeCount() == capacity);
		CHECK(table.acquire(&payloads[0]) == 0);

		CHECK(table.release(replacement));
		for (uint32_t i = 1; i < capacity; ++i)
		{
			CHECK(table.release(handles[i]));
		}
		CHECK(table.activeCount() == 0);
		CHECK(table.freeCount() == capacity);

		for (int cycle = 0; cycle < 256; ++cycle)
		{
			std::vector<Handle> cycleHandles;
			for (uint32_t i = 0; i < capacity; ++i)
			{
				cycleHandles.push_back(table.acquire(&payloads[i]));
				CHECK(cycleHandles[i] != 0);
			}
			CHECK(table.acquire(&payloads[0]) == 0);
			for (Handle cycleHandle : cycleHandles)
			{
				CHECK(table.release(cycleHandle));
			}
		}
	}

	void testMalformedAndOutOfRangeHandles()
	{
		HandleTable<1024> table;
		const Handle badHandles[] = {
			0u,
			1u,
			2u,
			0x00000401u,
			0x00000fffu,
			0x00001000u,
			0xfffff000u,
			0xfffff001u,
			0xfffff002u,
			0xdeadbeefu,
			0x80000000u,
			0x55555555u,
			0xfffffff0u,
			0xffffffffu
		};

		for (Handle handle : badHandles)
		{
			CHECK(!table.isValid(handle));
			CHECK(!table.release(handle));
			CHECK(!table.visit(handle, [](void *) { CHECK(false); }));
			auto access = table.access(handle);
			CHECK(!access);
			CHECK(access.get() == 0);
		}

		std::vector<std::thread> threads;
		for (int threadIndex = 0; threadIndex < 8; ++threadIndex)
		{
			threads.emplace_back([&]() {
				for (int iteration = 0; iteration < 2000; ++iteration)
				{
					for (Handle handle : badHandles)
					{
						table.isValid(handle);
						table.release(handle);
						table.visit(handle, [](void *) {});
						auto access = table.access(handle);
						(void)access;
					}
				}
			});
		}
		for (std::thread &thread : threads)
		{
			thread.join();
		}
	}

	void testConcurrentReleaseOneHandle()
	{
		std::atomic<int> callbackCount(0);
		HandleTable<16> table(countReleaseCallback, &callbackCount);
		int payload = 9;
		Handle handle = table.acquire(&payload);

		std::atomic<bool> start(false);
		std::atomic<int> successCount(0);
		std::atomic<int> failureCount(0);
		std::vector<std::thread> threads;
		const int threadCount = 16;

		for (int i = 0; i < threadCount; ++i)
		{
			threads.emplace_back([&]() {
				while (!start.load(std::memory_order_acquire))
				{
					std::this_thread::yield();
				}
				if (table.release(handle))
				{
					successCount.fetch_add(1, std::memory_order_relaxed);
				}
				else
				{
					failureCount.fetch_add(1, std::memory_order_relaxed);
				}
			});
		}

		start.store(true, std::memory_order_release);
		for (std::thread &thread : threads)
		{
			thread.join();
		}

		CHECK(successCount.load() == 1);
		CHECK(failureCount.load() == threadCount - 1);
		CHECK(callbackCount.load() == 1);
		CHECK(!table.isValid(handle));
		CHECK(!table.release(handle));
		CHECK(callbackCount.load() == 1);
	}

	void testConcurrentReleaseAndVisits()
	{
		constexpr uint32_t capacity = 64;
		gDeletedVoiceCount.store(0);
		HandleTable<capacity> table(deleteStressVoiceCallback, 0);
		std::vector<StressVoice *> voices;
		std::vector<Handle> handles;

		for (uint32_t i = 0; i < capacity; ++i)
		{
			StressVoice *voice = new StressVoice(i);
			voices.push_back(voice);
			handles.push_back(table.acquire(voice));
			CHECK(handles.back() != 0);
		}

		std::atomic<uint64_t> readerOperations(0);
		std::vector<std::thread> readers;
		for (int readerIndex = 0; readerIndex < 4; ++readerIndex)
		{
			readers.emplace_back([&, readerIndex]() {
				std::mt19937 rng(static_cast<unsigned>(readerIndex + 1));
				for (int iteration = 0; iteration < 500; ++iteration)
				{
					std::vector<Handle> order = handles;
					std::shuffle(order.begin(), order.end(), rng);
					for (Handle handle : order)
					{
						table.visit(handle, [&](void *aPayload) {
							static_cast<StressVoice *>(aPayload)->touch();
							readerOperations.fetch_add(1, std::memory_order_relaxed);
						});
					}
				}
			});
		}

		std::vector<std::thread> releasers;
		for (int releaserIndex = 0; releaserIndex < 8; ++releaserIndex)
		{
			releasers.emplace_back([&, releaserIndex]() {
				std::mt19937 rng(static_cast<unsigned>(releaserIndex + 101));
				for (int round = 0; round < 5; ++round)
				{
					std::vector<Handle> order = handles;
					std::shuffle(order.begin(), order.end(), rng);
					for (Handle handle : order)
					{
						table.release(handle);
					}
				}
			});
		}

		for (std::thread &thread : releasers)
		{
			thread.join();
		}
		for (std::thread &thread : readers)
		{
			thread.join();
		}

		CHECK(gDeletedVoiceCount.load() == static_cast<int>(capacity));
		CHECK(table.activeCount() == 0);
		CHECK(table.freeCount() == capacity);
		CHECK(readerOperations.load() > 0);

		for (Handle handle : handles)
		{
			CHECK(!table.isValid(handle));
			CHECK(!table.release(handle));
		}
	}

	struct CycleVoice
	{
		uint32_t worker;
		uint32_t cycle;

		CycleVoice(uint32_t aWorker, uint32_t aCycle)
			: worker(aWorker)
			, cycle(aCycle)
		{
		}

		void touch() {}
	};

	std::atomic<int> gCycleDeleteCount(0);

	void deleteCycleVoiceCallback(void *aPayload, Handle /*aHandle*/, void * /*aUserData*/)
	{
		delete static_cast<CycleVoice *>(aPayload);
		gCycleDeleteCount.fetch_add(1, std::memory_order_release);
	}

	void testConcurrentAcquireReleaseCycles()
	{
		constexpr uint32_t capacity = 32;
		const int workerCount = 8;
		const int cyclesPerWorker = 500;
		gCycleDeleteCount.store(0);
		HandleTable<capacity> table(deleteCycleVoiceCallback, 0);
		std::vector<std::thread> workers;

		for (int workerIndex = 0; workerIndex < workerCount; ++workerIndex)
		{
			workers.emplace_back([&, workerIndex]() {
				for (int cycle = 0; cycle < cyclesPerWorker; ++cycle)
				{
					CycleVoice *voice = new CycleVoice(static_cast<uint32_t>(workerIndex), static_cast<uint32_t>(cycle));
					Handle handle = 0;
					while ((handle = table.acquire(voice)) == 0)
					{
						std::this_thread::yield();
					}

					{
						auto access = table.access(handle);
						CHECK(access.valid());
						if (access.valid())
						{
							access.as<CycleVoice>()->touch();
						}
					}

					CHECK(table.release(handle));
				}
			});
		}

		for (std::thread &thread : workers)
		{
			thread.join();
		}

		CHECK(gCycleDeleteCount.load() == workerCount * cyclesPerWorker);
		CHECK(table.activeCount() == 0);
		CHECK(table.freeCount() == capacity);
	}

	void testAccessHoldsReleaseUntilUseCompletes()
	{
		gDeletedVoiceCount.store(0);
		HandleTable<1> table(deleteStressVoiceCallback, 0);
		StressVoice *voice = new StressVoice(123);
		Handle handle = table.acquire(voice);
		std::atomic<bool> releaseFinished(false);
		std::thread releaser;

		{
			auto access = table.access(handle);
			CHECK(access.valid());
			releaser = std::thread([&]() {
				CHECK(table.release(handle));
				releaseFinished.store(true, std::memory_order_release);
			});
			std::this_thread::sleep_for(std::chrono::milliseconds(20));
			CHECK(!releaseFinished.load(std::memory_order_acquire));
			access.as<StressVoice>()->touch();
			CHECK(voice->readCount.load() == 1);
		}

		releaser.join();
		CHECK(releaseFinished.load());
		CHECK(gDeletedVoiceCount.load() == 1);
		CHECK(!table.isValid(handle));
	}

	void testDeferredCallbackAfterReleaseRejected()
	{
		HandleTable<4> table;
		int payload = 77;
		Handle handle = table.acquire(&payload);
		std::atomic<bool> deferredUseEntered(false);

		std::thread deferredCallback([&]() {
			std::this_thread::sleep_for(std::chrono::milliseconds(5));
			CHECK(!table.isValid(handle));
			bool visited = table.visit(handle, [&](void *) {
				deferredUseEntered.store(true, std::memory_order_release);
			});
			CHECK(!visited);
			auto access = table.access(handle);
			CHECK(!access);
		});

		CHECK(table.release(handle));
		deferredCallback.join();
		CHECK(!deferredUseEntered.load());
	}
}

int main()
{
	testNormalDuplicateAndUseAfterRelease();
	testReleaseCallbackExactlyOnce();
	testHardCapacity();
	testMalformedAndOutOfRangeHandles();
	testConcurrentReleaseOneHandle();
	testConcurrentReleaseAndVisits();
	testConcurrentAcquireReleaseCycles();
	testAccessHoldsReleaseUntilUseCompletes();
	testDeferredCallbackAfterReleaseRejected();

	std::printf("handle lifecycle tests: %d checks, %d failures\n", gCheckCount.load(), gFailureCount.load());
	return gFailureCount.load() == 0 ? 0 : 1;
}
