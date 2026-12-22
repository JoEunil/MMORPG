module;
#include <cstdint>

export module Base.Queue.Ring;
import <array>;
import <bit>;

export namespace Base {
	// 정책: 한 슬롯을 비워 빈 상태와 가득 찬 상태를 구분한다. 실제 용량은 SIZE - 1이다.
	// 동기화: 공유 접근은 외부에서 직렬화한다.
	template <typename T, uint32_t SIZE>
		requires (SIZE >= 2 && std::has_single_bit(SIZE))
	class RingQueue {
	public:
		bool push(const T& data) {
			if (full())
				return false;
			queue[rear] = data;
			rear = (rear + 1) & (SIZE - 1);
			return true;
		}
		bool push(T&& data) {
			if (full())
				return false;
			queue[rear] = std::move(data);
			rear = (rear + 1) & (SIZE - 1);
			return true;
		}
		bool pop(T& out) {
			if (empty())
				return false;
			out = std::move(queue[front]);
			front = (front + 1) & (SIZE - 1);
			return true;
		}
		bool empty() const {
			return front == rear;
		}
		bool full() const {
			return ((rear + 1) & (SIZE - 1)) == front;
		}
		size_t size() const {
			if (rear >= front) {
				return rear - front;
			}
			else {
				return SIZE - front + rear;
			}
		}

	private:
		std::array<T, SIZE> queue;
		uint32_t front = 0, rear = 0;
	};
}
