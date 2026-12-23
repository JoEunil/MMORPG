module;
#include <cstdint>

export module Base.Queue.MPMC;
import <array>;
import <bit>;
import <atomic>;
import <new>;
import <memory>;
import <type_traits>;

export namespace Base {
	// 정책: 고정 용량의 다중 생산자·다중 소비자 큐다. 슬롯 예약에 성공한 push만 입력을 이동한다.
	// 동기화: Vyukov 방식의 head·tail CAS로 슬롯을 예약하고, seq로 데이터 발행과 슬롯 재사용을 동기화한다.
	template<typename T, size_t QSize>
		requires (QSize >= 2 && std::has_single_bit(QSize) && std::is_nothrow_move_assignable_v<T>)
	class MPMCQueue {
	public:
		using value_type = T;

		MPMCQueue() : m_mask(QSize-1) {
			m_head.store(0, std::memory_order_relaxed);
			m_tail.store(0, std::memory_order_relaxed);
			m_queue = std::make_unique<Cell[]>(QSize);
			for (size_t i = 0; i < QSize; i++)
			{
				m_queue[i].seq.store(i, std::memory_order_relaxed);
			}
		}

		bool push(const T& item) requires std::is_copy_constructible_v<T> {
			return push(T(item));
		}

		// 정책: 큐가 가득 차 실패하면 item을 이동하지 않는다.
		bool push(T&& item) {
			while (true)
			{
 				auto tail = m_tail.load(std::memory_order_relaxed);
				auto idx = tail & m_mask;
				auto seq = m_queue[idx].seq.load(std::memory_order_acquire);
				int64_t diff = static_cast<int64_t>(seq) - static_cast<int64_t>(tail);

				if (diff == 0) {
					if (m_tail.compare_exchange_weak(tail, tail +1, std::memory_order_acq_rel, std::memory_order_relaxed)) {
						m_queue[idx].data = std::move(item);
						m_queue[idx].seq.store(tail + 1, std::memory_order_release); // 기록을 마친 데이터를 소비자에게 공개한다.
						return true;
					}
					continue;
				}

				if (diff < 0) { // 이 슬롯이 아직 생산자에게 돌아오지 않았다.
					return false;
				}
			}
		}

		bool pop(T& out) {
			while (true)
			{
				auto head = m_head.load(std::memory_order_relaxed);
				auto idx = head & m_mask;
				auto seq = m_queue[idx].seq.load(std::memory_order_acquire);
				int64_t diff = static_cast<int64_t>(seq) - static_cast<int64_t>(head + 1);
				if (diff == 0) {
					if (m_head.compare_exchange_weak(head, head + 1, std::memory_order_acq_rel, std::memory_order_relaxed)) {
						out = std::move(m_queue[idx].data);
						m_queue[idx].seq.store(head + QSize, std::memory_order_release); // 다음 회차의 생산자에게 슬롯을 돌려준다.
						return true;
					}
					continue;
				}

				if (diff < 0) { // 이 슬롯의 데이터가 아직 발행되지 않았다.
					return false;
				}
			}
		}

	private:
		struct alignas(std::hardware_destructive_interference_size) Cell {
			std::atomic<uint64_t> seq;
			T data;
		};
		std::unique_ptr <Cell[]> m_queue;

		alignas(std::hardware_destructive_interference_size) std::atomic<uint64_t> m_head;
		alignas(std::hardware_destructive_interference_size) std::atomic<uint64_t> m_tail;
		char padding[std::hardware_destructive_interference_size - sizeof(uint64_t)];

		size_t m_mask;
	};
}
