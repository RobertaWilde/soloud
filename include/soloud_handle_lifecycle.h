#ifndef SOLOUD_HANDLE_LIFECYCLE_H
#define SOLOUD_HANDLE_LIFECYCLE_H

#include <atomic>
#include <cstdint>
#include <mutex>
#include <utility>
#include <vector>

namespace SoLoud
{
	namespace HandleLifecycle
	{
		typedef uint32_t Handle;

		static const Handle kInvalidHandle = 0;
		static const uint32_t kIndexBits = 12;
		static const uint32_t kIndexMask = (1u << kIndexBits) - 1;
		static const uint32_t kMaxCapacity = kIndexMask;
		static const uint32_t kGenerationShift = kIndexBits;
		static const uint32_t kGenerationMask = 0xfffffu;
		static const uint32_t kReservedGeneration = kGenerationMask;
		static const uint32_t kDefaultCapacity = 1024;

		enum SlotState : uint32_t
		{
			kSlotFree = 0,
			kSlotActive = 1,
			kSlotReleasing = 2
		};

		template <uint32_t Capacity = kDefaultCapacity>
		class HandleLifecycleTable
		{
			static_assert(Capacity >= 1, "Handle lifecycle capacity must be non-zero");
			static_assert(Capacity <= kMaxCapacity, "Handle lifecycle capacity exceeds 12-bit slot encoding");

		public:
			typedef void (*ReleaseCallback)(void *aPayload, Handle aHandle, void *aUserData);

			class Access
			{
			public:
				Access(HandleLifecycleTable &aTable, Handle aHandle)
					: mLock(aTable.mMutex)
					, mPayload(0)
					, mValid(false)
				{
					uint32_t slot = 0;
					uint32_t generation = 0;
					if (aTable.decode(aHandle, slot, generation))
					{
						uint32_t info = aTable.mInfo[slot].load(std::memory_order_acquire);
						if (info == packInfo(generation, kSlotActive))
						{
							mPayload = aTable.mPayloads[slot];
							mValid = (mPayload != 0);
						}
					}
				}

				Access(const Access &) = delete;
				Access &operator=(const Access &) = delete;

				Access(Access &&aOther) noexcept
					: mLock(std::move(aOther.mLock))
					, mPayload(aOther.mPayload)
					, mValid(aOther.mValid)
				{
					aOther.mPayload = 0;
					aOther.mValid = false;
				}

				Access &operator=(Access &&) = delete;
				~Access() {}

				bool valid() const noexcept
				{
					return mValid;
				}

				explicit operator bool() const noexcept
				{
					return mValid;
				}

				void *get() const noexcept
				{
					return mPayload;
				}

				template <typename PayloadType>
				PayloadType *as() const noexcept
				{
					return static_cast<PayloadType *>(mPayload);
				}

			private:
				std::unique_lock<std::mutex> mLock;
				void *mPayload;
				bool mValid;
			};

			explicit HandleLifecycleTable(ReleaseCallback aReleaseCallback = 0, void *aUserData = 0)
				: mNextGeneration(0)
				, mActiveCount(0)
				, mReleaseCallback(aReleaseCallback)
				, mUserData(aUserData)
			{
				for (uint32_t i = 0; i < Capacity; ++i)
				{
					mInfo[i].store(packInfo(0, kSlotFree), std::memory_order_release);
					mPayloads[i] = 0;
				}
				mFreeSlots.reserve(Capacity);
				for (uint32_t i = Capacity; i > 0; --i)
				{
					mFreeSlots.push_back(i - 1);
				}
			}

			~HandleLifecycleTable() {}

			HandleLifecycleTable(const HandleLifecycleTable &) = delete;
			HandleLifecycleTable &operator=(const HandleLifecycleTable &) = delete;

			Handle acquire(void *aPayload)
			{
				std::lock_guard<std::mutex> lock(mMutex);
				if (mFreeSlots.empty())
				{
					return kInvalidHandle;
				}

				uint32_t slot = mFreeSlots.back();
				mFreeSlots.pop_back();

				uint32_t generation = mNextGeneration;
				++mNextGeneration;
				if (mNextGeneration == kReservedGeneration)
				{
					mNextGeneration = 1;
				}

				mPayloads[slot] = aPayload;
				mInfo[slot].store(packInfo(generation, kSlotActive), std::memory_order_release);
				++mActiveCount;

				return encode(slot, generation);
			}

			bool release(Handle aHandle)
			{
				void *payload = 0;
				ReleaseCallback callback = 0;
				void *userData = 0;
				uint32_t slot = 0;
				uint32_t generation = 0;

				{
					std::lock_guard<std::mutex> lock(mMutex);
					if (!decode(aHandle, slot, generation))
					{
						return false;
					}

					uint32_t info = mInfo[slot].load(std::memory_order_acquire);
					if (info != packInfo(generation, kSlotActive))
					{
						return false;
					}

					mInfo[slot].store(packInfo(generation, kSlotReleasing), std::memory_order_release);
					payload = mPayloads[slot];
					mPayloads[slot] = 0;
					callback = mReleaseCallback;
					userData = mUserData;
					--mActiveCount;
				}

				if (callback != 0)
				{
					callback(payload, aHandle, userData);
				}

				{
					std::lock_guard<std::mutex> lock(mMutex);
					mInfo[slot].store(packInfo(generation, kSlotFree), std::memory_order_release);
					mFreeSlots.push_back(slot);
				}

				return true;
			}

			bool isValid(Handle aHandle) const noexcept
			{
				return resolveSlot(aHandle) >= 0;
			}

			int resolveSlot(Handle aHandle) const noexcept
			{
				uint32_t slot = 0;
				uint32_t generation = 0;
				if (!decode(aHandle, slot, generation))
				{
					return -1;
				}

				uint32_t info = mInfo[slot].load(std::memory_order_acquire);
				if (info != packInfo(generation, kSlotActive))
				{
					return -1;
				}

				return static_cast<int>(slot);
			}

			Access access(Handle aHandle)
			{
				return Access(*this, aHandle);
			}

			template <typename Callable>
			bool visit(Handle aHandle, Callable aCallable)
			{
				std::lock_guard<std::mutex> lock(mMutex);
				uint32_t slot = 0;
				uint32_t generation = 0;
				if (!decode(aHandle, slot, generation))
				{
					return false;
				}

				uint32_t info = mInfo[slot].load(std::memory_order_acquire);
				if (info != packInfo(generation, kSlotActive) || mPayloads[slot] == 0)
				{
					return false;
				}

				aCallable(mPayloads[slot]);
				return true;
			}

			static constexpr uint32_t capacity() noexcept
			{
				return Capacity;
			}

			uint32_t activeCount() const
			{
				std::lock_guard<std::mutex> lock(mMutex);
				return mActiveCount;
			}

			uint32_t freeCount() const
			{
				std::lock_guard<std::mutex> lock(mMutex);
				return static_cast<uint32_t>(mFreeSlots.size());
			}

			static Handle encode(uint32_t aSlot, uint32_t aGeneration)
			{
				return static_cast<Handle>((aGeneration << kGenerationShift) | (aSlot + 1));
			}

		private:
			static constexpr uint32_t kStateShift = 20;
			static constexpr uint32_t kActiveInfo = static_cast<uint32_t>(kSlotActive) << kStateShift;

			static uint32_t packInfo(uint32_t aGeneration, SlotState aState)
			{
				return (aGeneration & kGenerationMask) |
				       (static_cast<uint32_t>(aState) << kStateShift);
			}

			bool decode(Handle aHandle, uint32_t &aSlot, uint32_t &aGeneration) const
			{
				uint32_t low = aHandle & kIndexMask;
				if (low == 0)
				{
					return false;
				}

				aSlot = low - 1;
				if (aSlot >= Capacity)
				{
					return false;
				}

				aGeneration = aHandle >> kGenerationShift;
				return true;
			}

			mutable std::mutex mMutex;
			std::atomic<uint32_t> mInfo[Capacity];
			void *mPayloads[Capacity];
			std::vector<uint32_t> mFreeSlots;
			uint32_t mNextGeneration;
			uint32_t mActiveCount;
			ReleaseCallback mReleaseCallback;
			void *mUserData;
		};

		template <typename PayloadType, uint32_t Capacity = kDefaultCapacity>
		class TypedHandleLifecycleTable : public HandleLifecycleTable<Capacity>
		{
		public:
			typedef HandleLifecycleTable<Capacity> BaseTable;

			explicit TypedHandleLifecycleTable(typename BaseTable::ReleaseCallback aReleaseCallback = 0,
			                                  void *aUserData = 0)
				: BaseTable(aReleaseCallback, aUserData)
			{
			}

			Handle acquire(PayloadType *aPayload)
			{
				return BaseTable::acquire(static_cast<void *>(aPayload));
			}

			typename BaseTable::Access access(Handle aHandle)
			{
				return BaseTable::access(aHandle);
			}

			template <typename Callable>
			bool visit(Handle aHandle, Callable aCallable)
			{
				return BaseTable::visit(aHandle, [&](void *aPayload) {
					aCallable(*static_cast<PayloadType *>(aPayload));
				});
			}
		};
	}
}

#endif
