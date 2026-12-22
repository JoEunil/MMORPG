module;
#include <cstdint>

export module Net.ClientContext.Jitter;

export namespace Net {
    // 정책: RFC 6298의 SRTT·RTTVAR 계산으로 RTO를 추정하고, 이전 RTO를 넘은 RTT를 지연 급증으로 본다.
    // 동기화: 자체 동기화가 없다. ClientContext의 m_mutex 아래에서만 호출된다.
    class Jitter {
    public:
        bool IsSpike(uint64_t rtt) {
            // 제약: 이번 표본을 반영하기 전의 RTO와 비교해야 한다. 반영 후에는 RTO가 표본보다 커져 급증을 놓친다.
            const bool spike = m_hasSample && rtt > m_srtt + (m_rttvar << 2);
            Update(rtt);
            return spike;
        }

    private:
        uint64_t m_srtt = 0; // EWMA 
        uint64_t m_rttvar = 0; // 평균 절대 편차: RTT가 SRTT에서 벗어난 거리 |SRTT − RTT|의 EWMA
        bool m_hasSample = false;

        void Update(uint64_t rtt) {
            if (!m_hasSample) {
                m_srtt = rtt;
                m_rttvar = rtt >> 1;
                m_hasSample = true;
                return;
            }
            const uint64_t difference = m_srtt > rtt ? m_srtt - rtt : rtt - m_srtt;
            m_rttvar = m_rttvar - (m_rttvar >> 2) + (difference >> 2);
            m_srtt = m_srtt - (m_srtt >> 3) + (rtt >> 3);
        }
    };
}