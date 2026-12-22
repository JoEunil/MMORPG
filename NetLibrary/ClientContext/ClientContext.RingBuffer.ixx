module;
#include <cstddef>
#include <cstdint>

export module Net.ClientContext.RingBuffer;
import <memory>;
import <span>;
import Net.Config;
export namespace Net {
    // 정책: 연속 구간만 내준다. 버퍼 끝에 걸리면 끝까지만 주고, 다음 획득은 앞에서 시작한다.
    // 정책: 반납은 획득 순서대로만 받는다. 순서가 어긋난 반납은 ClientContext가 seq 순으로 모아 넘긴다.
    // 동기화: 자체 동기화가 없다. 모든 호출은 ClientContext의 m_mutex 아래에서 일어난다.
    class RingBuffer {
    public:
        RingBuffer(uint32_t size) : m_buffer(std::make_unique<std::byte[]>(size)), m_capacity(size), m_mask(size - 1) {
        }
        std::span<std::byte> TryAcquireBuffer(uint16_t maxSize);
        bool Release(uint16_t front, uint16_t rear);
        void ReleaseLeftOver(uint16_t p, bool hasData);
        std::byte* GetStartPtr();
        void Clear() {
            m_head = 0;
            m_tail = 0;
            m_last_op = RELEASE;
        }

    private:
        uint16_t m_head = 0;  // 읽기 포인터 (데이터 시작 위치)
        uint16_t m_tail = 0; // 쓰기 포인터 (빈 공간 시작 위치)
        bool m_last_op = RELEASE; // head == tail 일 때 버퍼 상태 구분 (false 읽기, true 쓰기)

        // 수신 버퍼 재사용, 메모리 복사 없이 패킷 사용하기 위함 (Wrap-around 구간제외 하면 연속적인 메모리 공간, 별도 처리 필요)
        const std::unique_ptr<std::byte[]> m_buffer;
        const uint32_t m_capacity;
        const uint32_t m_mask;
        uint16_t HasSpace() const;
        uint16_t AdvancePosition(uint16_t origin, uint16_t change) const;
    };
}
