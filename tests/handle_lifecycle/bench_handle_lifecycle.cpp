#include "soloud_handle_lifecycle.h"

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <random>
#include <vector>

using SoLoud::HandleLifecycle::Handle;
using SoLoud::HandleLifecycle::HandleLifecycleTable;

namespace
{
	constexpr uint32_t kCapacity = 1024;
	constexpr int kRepetitions = 20000;
	constexpr int kRounds = 11;

	struct LegacyVoice
	{
		uint32_t mPlayIndex;
	};

	struct LegacyHandleTable
	{
		LegacyVoice *mVoice[kCapacity];
	};

#if defined(__GNUC__)
#define HANDLE_BENCH_NOINLINE __attribute__((noinline))
#else
#define HANDLE_BENCH_NOINLINE
#endif

	HANDLE_BENCH_NOINLINE
	int legacyJudge(const LegacyHandleTable &aTable, Handle aHandle)
	{
		if (aHandle == 0)
		{
			return -1;
		}

		int channel = static_cast<int>(aHandle & 0xfffu) - 1;
		uint32_t index = aHandle >> 12;
		if (channel < 0 || channel >= static_cast<int>(kCapacity))
		{
			return -1;
		}

		LegacyVoice *voice = aTable.mVoice[channel];
		if (voice != 0 && (voice->mPlayIndex & 0xfffffu) == index)
		{
			return channel;
		}
		return -1;
	}

	HANDLE_BENCH_NOINLINE
	int lifecycleJudge(const HandleLifecycleTable<kCapacity> &aTable, Handle aHandle)
	{
		return aTable.resolveSlot(aHandle);
	}

	struct Measurement
	{
		double nanosecondsPerCall;
		uint64_t checksum;
	};

	template <typename Judge>
	Measurement measure(const std::vector<Handle> &aHandles, Judge aJudge)
	{
		const auto start = std::chrono::steady_clock::now();
		uint64_t checksum = 0;
		const uint64_t callCount = static_cast<uint64_t>(kRepetitions) * aHandles.size();

		for (int repetition = 0; repetition < kRepetitions; ++repetition)
		{
			for (Handle handle : aHandles)
			{
				checksum += static_cast<uint64_t>(aJudge(handle));
			}
		}

		const auto end = std::chrono::steady_clock::now();
		const double elapsedNanoseconds = static_cast<double>(
			std::chrono::duration_cast<std::chrono::nanoseconds>(end - start).count());
		return {elapsedNanoseconds / static_cast<double>(callCount), checksum};
	}

	double median(std::vector<double> aValues)
	{
		std::sort(aValues.begin(), aValues.end());
		return aValues[aValues.size() / 2];
	}
}

int main()
{
	HandleLifecycleTable<kCapacity> table;
	LegacyVoice legacyObjects[kCapacity] = {};
	LegacyHandleTable legacyTable = {};
	std::vector<Handle> handles;
	handles.reserve(kCapacity);

	for (uint32_t slot = 0; slot < kCapacity; ++slot)
	{
		legacyObjects[slot].mPlayIndex = slot;
		legacyTable.mVoice[slot] = &legacyObjects[slot];
		handles.push_back(table.acquire(0));
	}

	std::vector<Handle> workload = handles;
	std::mt19937 rng(76678u);
	std::shuffle(workload.begin(), workload.end(), rng);

	std::vector<double> legacyTimes;
	std::vector<double> lifecycleTimes;
	uint64_t legacyChecksum = 0;
	uint64_t lifecycleChecksum = 0;

	for (int round = 0; round < kRounds; ++round)
	{
		Measurement legacyResult;
		Measurement lifecycleResult;
		if ((round & 1) == 0)
		{
			legacyResult = measure(workload, [&](Handle handle) {
				return legacyJudge(legacyTable, handle);
			});
			lifecycleResult = measure(workload, [&](Handle handle) {
				return lifecycleJudge(table, handle);
			});
		}
		else
		{
			lifecycleResult = measure(workload, [&](Handle handle) {
				return lifecycleJudge(table, handle);
			});
			legacyResult = measure(workload, [&](Handle handle) {
				return legacyJudge(legacyTable, handle);
			});
		}

		legacyTimes.push_back(legacyResult.nanosecondsPerCall);
		lifecycleTimes.push_back(lifecycleResult.nanosecondsPerCall);
		legacyChecksum += legacyResult.checksum;
		lifecycleChecksum += lifecycleResult.checksum;

		std::printf("round %2d: legacy %.3f ns/call, lifecycle %.3f ns/call, ratio %.4f\n",
		            round,
		            legacyResult.nanosecondsPerCall,
		            lifecycleResult.nanosecondsPerCall,
		            lifecycleResult.nanosecondsPerCall / legacyResult.nanosecondsPerCall);
	}

	const double legacyMedian = median(legacyTimes);
	const double lifecycleMedian = median(lifecycleTimes);
	const double ratio = lifecycleMedian / legacyMedian;
	const double bestRatio = *std::min_element(lifecycleTimes.begin(), lifecycleTimes.end()) /
	                         *std::min_element(legacyTimes.begin(), legacyTimes.end());

	std::printf("\nmedian legacy: %.3f ns/call\n", legacyMedian);
	std::printf("median lifecycle: %.3f ns/call\n", lifecycleMedian);
	std::printf("median ratio: %.4f (limit 1.0500)\n", ratio);
	std::printf("best-of-round ratio: %.4f\n", bestRatio);
	std::printf("checksums: legacy=%llu lifecycle=%llu\n",
	            static_cast<unsigned long long>(legacyChecksum),
	            static_cast<unsigned long long>(lifecycleChecksum));

	if (legacyChecksum != lifecycleChecksum)
	{
		std::printf("BENCH FAIL: judgment checksums differ\n");
		return 2;
	}

	if (ratio > 1.05)
	{
		std::printf("BENCH FAIL: lifecycle judgment exceeds 1.05x baseline\n");
		return 1;
	}

	std::printf("BENCH PASS: overhead within 1.05x\n");
	return 0;
}
