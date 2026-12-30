module;
#include <cstddef>
#include <cstdint>

module Net.ClientContext.RingBuffer;
import <algorithm>;
import <span>;
import Net.Config;
namespace Net {
	uint16_t RingBuffer::AdvancePosition(uint16_t origin, uint16_t change) const {
		origin += change;
		return origin & m_mask;
	}
	uint16_t RingBuffer::HasSpace() const
	{
		if (m_tail == m_head)
			return m_last_op == RELEASE ? std::min<uint16_t>(static_cast<uint16_t>(m_capacity), static_cast<uint16_t>(m_capacity - m_tail)) : 0;
		if (m_tail < m_head)
			return std::min<uint16_t>(static_cast<uint16_t>(m_capacity), static_cast<uint16_t>(m_head - m_tail));
		return std::min<uint16_t>(static_cast<uint16_t>(m_capacity), static_cast<uint16_t>(m_capacity - m_tail));
	}

	std::span<std::byte> RingBuffer::TryAcquireBuffer(uint16_t maxSize)
	{
		const uint16_t len = std::min(HasSpace(), maxSize);
		if (len == 0)
			return {};
		std::byte* start = m_buffer.get() + m_tail;
		m_tail = AdvancePosition(m_tail, len);
		m_last_op = ACQUIRE;
		return { start, len };
	}


	bool RingBuffer::Release(uint16_t front, uint16_t rear)
	{
		// 사용 완료한 버퍼 처리
		if (front != m_head)
			return false;
		uint16_t used;
		if (m_tail == m_head)
			used = (m_last_op == ACQUIRE) ? static_cast<uint16_t>(m_capacity) : 0;
		else
			used = (m_tail > m_head) ? static_cast<uint16_t>(m_tail - m_head) : static_cast<uint16_t>(m_capacity - m_head + m_tail);

		uint16_t releaseLen = ((rear - front) & m_mask) + 1;
		if (releaseLen > used)
			return false;

		m_head = AdvancePosition(rear, 1);
		m_last_op = RELEASE;
		return true;
	}

	void RingBuffer::ReleaseLeftOver(uint16_t notWr, bool hasData)
	{
		// 수신 후 남은 버퍼 공간만큼 앞으로 당기기
		m_tail = AdvancePosition(notWr, 0);
		if (m_tail == m_head)
			m_last_op = hasData ? ACQUIRE : RELEASE;
	}

	std::byte* RingBuffer::GetStartPtr(){
		return m_buffer.get();
	}
}
