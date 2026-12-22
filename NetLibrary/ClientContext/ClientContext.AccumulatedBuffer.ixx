module;
#include <cstddef>
#include <cstdint>

export module Net.ClientContext.AccumulatedBuffer;
import Net.Config;
export namespace Net {
	// 정책: RingBuffer의 메모리를 소유하지 않고, 받았지만 아직 패킷으로 자르지 않은 구간 [front, rear]만 가리킨다.
	//       front == rear + 1일 때 빈 상태와 가득 찬 상태는 마지막 연산(m_last_op)으로 구분한다.
	class AccumulatedBuffer {
    public:
        AccumulatedBuffer(const std::byte* startPtr): m_startPtr(startPtr) {
        }

        void Clear() {
            m_front = 0;
            m_rear = RING_BUFFER_SIZE - 1;
            m_last_op = RELEASE;
        }

        uint16_t GetLen() const;

        void Pop(uint32_t len);
        uint16_t Push(uint32_t len);

        bool IsNextPos(const std::byte* pos) const;

        const std::byte* GetStartPtr() const { return m_startPtr; }
        uint16_t GetFront() const { return m_front; }
        uint16_t GetRear() const { return m_rear; }
        const std::byte* GetFrontPtr() const { return m_startPtr + m_front; }

    private:
        const std::byte* m_startPtr;
        uint16_t m_front = 0;
        uint16_t m_rear = RING_BUFFER_SIZE - 1;
        bool m_last_op = RELEASE;

        uint16_t AdvancePosition(uint16_t origin, uint16_t change) const;
	};
}