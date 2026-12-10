module;
#include <cstddef>
#include <cstdint>

export module Net.ClientContext.AccumulatedBuffer;
import Net.Config;
export namespace Net {
	class AccumulatedBuffer {
        const std::byte* m_startPtr;
        uint16_t m_front = 0;
        uint16_t m_rear = RING_BUFFER_SIZE - 1;
        bool m_last_op = RELEASE;

        uint16_t AdvancePosition(uint16_t origin, uint16_t change) const;
    public: 
        AccumulatedBuffer(std::byte* startPtr): m_startPtr(startPtr) {
        }

        void Clear() {
            m_front = 0;
            m_rear = RING_BUFFER_SIZE - 1;
            m_last_op = RELEASE;
        }

        uint16_t GetLen() const;

        void Pop(uint32_t len);
        uint16_t Push(uint32_t len);

        bool IsNextPos(std::byte* pos) const;

        std::byte* GetStartPtr() const { return const_cast<std::byte*>(m_startPtr);}
        uint16_t GetFront() const { return m_front; }
        uint16_t GetRear() const { return m_rear; }
        std::byte* GetFrontPtr() const { return const_cast<std::byte*>(m_startPtr) + m_front; }
	};
}