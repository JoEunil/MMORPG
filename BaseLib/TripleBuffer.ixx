module;

export module Base.TripleBuffer;
import <atomic>;
import <algorithm>;
import <memory>;
import <new>;
import <thread>;

// SPMC Snapshot Buffer
// Eventually consistent reads via triple buffering
// Not lock-free: Write() acquires a lock bit (0x8000) by CAS, so a stalled writer
//                blocks the swap path. No progress guarantee is provided.
// Suitable for: short read operations, latest-snapshot workloads
// Not suitable for: long read operations, ordered update processing

export namespace Base {
	template <typename T>
	class BufferReader;

	template <typename T>
	class TripleBuffer {
		alignas(std::hardware_destructive_interference_size) T* back1 = nullptr;
		alignas(std::hardware_destructive_interference_size) T* back2 = nullptr; // reader 가 참조
		alignas(std::hardware_destructive_interference_size) std::atomic<uint16_t> flag = 0;
		char padding[std::hardware_destructive_interference_size - sizeof(uint16_t)];
		// 상위 2비트는 상태 표시 , 이전 비트는 counter
		// 첫번째 비트: back1, back2 lock
		// 두번째 비트 : back2가 최신 상태인지, (write 시 0, back1-back2 swap 시 1)
		// 하위 비트: read counte
		// 두번째 비트만 1 일 때 back1-back2 swap

	public:
		~TripleBuffer() {
			delete back1;
			delete back2;
		}
		void Init(T* b1, T* b2) {
			back1 = b1;
			back2 = b2;
		}
		void Write(T*& write) {
			// reader lock 중 컨텍스트 스위칭으로 인한 busy spin 방지
			constexpr uint32_t maxSpin = 12;
			uint32_t spin = 0;
			while (true)
			{
				uint16_t old_flag = flag.load(std::memory_order_relaxed);
				uint16_t flagNotUsing = old_flag & (0x8000 - 1); // mask: 001111...
				uint16_t flagUsing = old_flag | 0x8000;
				if (flag.compare_exchange_weak(flagNotUsing, flagUsing, std::memory_order_acq_rel, std::memory_order_relaxed))
					break;
				if (++spin >= maxSpin)
					std::this_thread::yield();
			}
			// back1 swap 권한 획득, flag lock

			std::swap(back1, write);

			// back1 swap 종료, flag release
			while (true)
			{
				uint16_t old_flag = flag.load(std::memory_order_relaxed);
				uint16_t flagNotUsing = old_flag & (0x4000 - 1);
				if (flag.compare_exchange_weak(old_flag, flagNotUsing, std::memory_order_acq_rel, std::memory_order_relaxed))
					break;
			}
		}

		BufferReader<T> Read() {
			constexpr uint32_t maxSpin = 12;
			uint32_t spin = 0;
			uint16_t new_flag;

			while (true) {
				uint16_t old_flag = flag.load(std::memory_order_relaxed);
				if (old_flag == 0) { // 최신 + not reading
					new_flag = 0x8000;          // swap 진행
				}
				else if (old_flag & 0x8000) {
					// write 일 때에도 block 되지만, back swap일 때 새로운 read block 하기 위함.
					if (++spin >= maxSpin)
						std::this_thread::yield();
					continue;
				}
				else {
					new_flag = old_flag + 1;  // 단순 reader count 증가
				}

				if (flag.compare_exchange_weak(old_flag, new_flag, std::memory_order_acq_rel, std::memory_order_relaxed)) {
					break; // 성공하면 루프 탈출
				}
				// CAS 실패하면 old_flag가 갱신됨 → 다시 계산
			}

			if (new_flag == 0x8000) {
				std::swap(back1, back2);
				flag.store(0x4000 + 1, std::memory_order_release);
			}

			return BufferReader<T>(back2, this);
		}
		void ReadDone() {
			flag.fetch_sub(1, std::memory_order_release);
		}
	};


	template <typename T>
	class BufferReader {
		friend class TripleBuffer<T>;
		TripleBuffer<T>* owner;
		BufferReader(const T* ptr, TripleBuffer<T>* o) : owner(o), data(ptr) {}

	public:
		const T* data;
		~BufferReader() {
			if (owner != nullptr)
				owner->ReadDone();
		}
		// 복사 금지
		BufferReader(const BufferReader&) = delete;
		BufferReader& operator=(const BufferReader&) = delete;

		// 이동 허용
		BufferReader(BufferReader&& other) noexcept
			: owner(other.owner), data(other.data) {
			other.owner = nullptr;
			other.data = nullptr;
		}

		BufferReader& operator=(BufferReader&& other) noexcept {
			if (this != &other) {
				if (owner != nullptr) {
					owner->ReadDone();
				}

				owner = other.owner;
				data = other.data;
				other.owner = nullptr;
				other.data = nullptr;
			}
			return *this;
		}
	};
}
