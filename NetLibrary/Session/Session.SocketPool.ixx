export module Net.Session.SocketPool;
import <array>;
import <mutex>;
import <vector>;
import Net.Config;
import Net.Session.Socket;
import Net.Session.ISessionSocketCloser;

export namespace Net {
    // 정책: 슬롯은 서버가 도는 동안 해제하지 않고 재사용한다. 종료할 때는 열려 있는 슬롯을 모두 닫아 남은 I/O를 취소한다.
    class SessionSocketPool : public ISessionSocketCloser {
    public:
        SessionSocketPool() {
            m_free.reserve(m_sockets.size());
            for (SessionSocket& socket : m_sockets)
                m_free.push_back(&socket);
        }
        SessionSocketPool(const SessionSocketPool&) = delete;
        SessionSocketPool& operator=(const SessionSocketPool&) = delete;

        SessionSocket* Acquire() {
            std::lock_guard lock(m_mutex);
            if (m_free.empty())
                return nullptr;
            SessionSocket* socket = m_free.back();
            m_free.pop_back();
            return socket;
        }

        void Return(SessionSocket* socket) {
            std::lock_guard lock(m_mutex);
            m_free.push_back(socket);
        }

    private:
        std::array<SessionSocket, MAX_CLIENT_CONNECTION> m_sockets;
        std::vector<SessionSocket*> m_free;
        std::mutex m_mutex;

        void CloseSockets() override {
            for (SessionSocket& socket : m_sockets)
                socket.CloseIfOpen();
        }
    };
}
