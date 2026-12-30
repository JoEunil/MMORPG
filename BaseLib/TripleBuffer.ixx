module;

export module Base.TripleBuffer;
import <atomic>;
import <algorithm>;
import <memory>;
import <new>;
import <thread>;

export namespace Base {
	template <typename T>
	class BufferReader;

	// 정책: 단일 writer가 발행한 스냅샷을 여러 reader가 공유한다.
	//       기존 reader가 모두 반납하면 다음 Read가 대기 중인 최신 스냅샷을 가져온다.
	// 동기화: 포인터 교환 권한을 flag로 직렬화한다. 권한을 가진 스레드가 선점되면 다른 Read와 Write는 대기한다.
	template <typename T>
	class TripleBuffer {
	public:
		TripleBuffer() = default;
		TripleBuffer(const TripleBuffer&) = delete;
		TripleBuffer& operator=(const TripleBuffer&) = delete;
		TripleBuffer(TripleBuffer&&) = delete;
		TripleBuffer& operator=(TripleBuffer&&) = delete;
		~TripleBuffer() {
			delete back1;
			delete back2;
		}
		void Init(T* b1, T* b2) {
			back1 = b1;
			back2 = b2;
		}
		void Write(T*& write) {
			// 근거: 벤치마크의 경합 스핀 p99 최댓값 8에 50% 여유를 뒀다.
			constexpr uint32_t maxSpin = 12;
			uint32_t spin = 0;
			while (true)
			{
				uint16_t old_flag = flag.load(std::memory_order_relaxed);
				uint16_t flagNotUsing = old_flag & (0x8000 - 1); // 정책: 교환 락(0x8000)이 해제된 상태일 때만 진입한다.
				uint16_t flagUsing = old_flag | 0x8000;
				if (flag.compare_exchange_weak(flagNotUsing, flagUsing, std::memory_order_acq_rel, std::memory_order_relaxed))
					break;
				if (++spin >= maxSpin)
					std::this_thread::yield();
			}

			std::swap(back1, write);

			while (true)
			{
				uint16_t old_flag = flag.load(std::memory_order_relaxed);
				uint16_t flagNotUsing = old_flag & (0x4000 - 1); // reader 수를 유지하고 교환·최신 표시를 내린다.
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
				if (old_flag == 0) { // reader가 없고 back2 갱신이 필요한 상태
					new_flag = 0x8000;
				}
				else if (old_flag & 0x8000) {
					if (++spin >= maxSpin)
						std::this_thread::yield();
					continue;
				}
				else {
					new_flag = old_flag + 1;
				}

				if (flag.compare_exchange_weak(old_flag, new_flag, std::memory_order_acq_rel, std::memory_order_relaxed)) {
					break;
				}
			}

			if (new_flag == 0x8000) {
				std::swap(back1, back2);
				// 정책: 0x8000 락을 잡았고 진입 시 reader가 0이었으므로 다른 Write·Read와 경합하지 않아 store로 충분하다.
				flag.store(0x4000 + 1, std::memory_order_release);
			}

			return BufferReader<T>(back2, this);
		}
		void ReadDone() {
			flag.fetch_sub(1, std::memory_order_release);
		}

	private:
		alignas(std::hardware_destructive_interference_size) T* back1 = nullptr;
		alignas(std::hardware_destructive_interference_size) T* back2 = nullptr;
		// 0x8000은 포인터 교환 중, 0x4000은 back2가 최신, 하위 14비트는 reader 수다.
		alignas(std::hardware_destructive_interference_size) std::atomic<uint16_t> flag = 0;
		char padding[std::hardware_destructive_interference_size - sizeof(uint16_t)];
	};

	// 정책: 읽기 권한을 보유한 동안 스냅샷의 재사용을 막는다.
	template <typename T>
	class BufferReader {
	public:
		const T* data;
		~BufferReader() {
			if (owner != nullptr)
				owner->ReadDone();
		}
		BufferReader(const BufferReader&) = delete;
		BufferReader& operator=(const BufferReader&) = delete;

		BufferReader(BufferReader&& other) noexcept // std::optional에 넘길 때 사용한다.
			: data(other.data), owner(other.owner) {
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

	private:
		friend class TripleBuffer<T>;
		TripleBuffer<T>* owner;
		BufferReader(const T* ptr, TripleBuffer<T>* o) : data(ptr), owner(o) {}
	};
}
