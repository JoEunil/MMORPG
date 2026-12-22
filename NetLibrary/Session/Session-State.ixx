module;

#include <cstdint>

export module Net.Session:State;
import Net.Config;
import Net.Session.FloodDetect;
import Core.LoggerGlobal;

namespace Net {
    // 정책: Ping 미응답 횟수, Flood, 컨텍스트 유효 여부로 세션의 생존을 판정한다. Flood는 한 번 감지되면 세션이 끝날 때까지 유지한다.
    // 동기화: 자체 동기화가 없다. 모든 접근이 SessionManager의 shard 락 아래에서 일어난다.
    class SessionState {
    public:
        uint64_t GetSessionID() const {
            return m_sessionID;
        }

        void InitializeSession(uint64_t sessionID) {
            m_sessionID = sessionID;
            m_sessionPingCount = 0;
            m_rtt = 0;
            m_flood = false;
            m_contextStatus = true;
            m_floodDetector = TrafficFloodDetector{};
        }

        bool CheckSession() const {
            if (m_contextStatus == false) {
                Core::gameLogger->LogWarn("SessionState", "context invalid", {{"func", __func__}, {"sessionID", m_sessionID}});
                return false;
            }
            if (m_sessionPingCount >= PING_COUNT_LIMIT) {
                Core::gameLogger->LogWarn("SessionState", "ping count exceed", {{"func", __func__}, {"sessionID", m_sessionID}, {"pingCount", m_sessionPingCount}});
                return false;
            }
            if (m_flood) {
                Core::gameLogger->LogWarn("SessionState", "Net Traffic Flood", {{"func", __func__}, {"sessionID", m_sessionID}});
                return false;
            }
            return true;
        }

        void PongReceived(uint64_t rtt) {
            m_sessionPingCount = 0;
            m_rtt = rtt;
        }
        void PingSent() {
            if (m_sessionPingCount < PING_COUNT_LIMIT)
                ++m_sessionPingCount;
        }

        uint64_t GetRtt() const {
            // 직전 Pong으로 잰 값이라 실제보다 늦을 수 있다. 다음 Ping에 담아 클라이언트 표시용으로만 보낸다.
            return m_rtt;
        }

        bool BufferReceived(uint32_t byte, uint64_t now) {
            m_flood = m_flood || m_floodDetector.ByteReceived(byte, now);
            return !m_flood;
        }

        void SetContextInvalid() {
            m_contextStatus = false;
        }

    private:
        uint64_t m_sessionID = 0;
        // 네트워크(소켓) -> 게임 로직(세션)

        uint8_t m_sessionPingCount = 0; // 누적 시 종료 (half-open)
        uint64_t m_rtt = 0;

        bool m_flood = false;
        bool m_contextStatus = false;
        TrafficFloodDetector m_floodDetector{};
    };
}
