module;

#include <winsock2.h>
#include <windows.h>
#include <cstdint>

export module Net.Session.Socket;
import <mutex>;
import <array>;
import <vector>;
import Net.Config;
import Net.IOCP.Overlapped;
import Net.Session.ISessionSocketCloser;
import Core.LoggerGlobal;

export namespace Net {
    enum class SocketPostResult : uint8_t {
        Posted,
        Closed,     // 이미 닫혔거나 다른 세션의 소켓
        Failed      // WSASend·WSARecv가 즉시 실패
    };

    // 정책: 연결 하나의 소켓 핸들을 소유한다. 세션 ID가 맞고 열려 있을 때만 I/O를 걸고, 닫기는 세션마다 한 번만 한다.
    // 정책: 슬롯은 닫은 직후 재사용한다. 세션 ID는 재사용하지 않으므로, 이전 세션의 작업은 세션 ID 비교에서 걸러진다.
    // 동기화: WSASend·WSARecv 제출과 closesocket을 m_mutex로 직렬화한다. 그래서 닫힌 소켓이나 그 핸들을 재사용한 새 연결에 I/O를 걸지 않는다.
    class SessionSocket {
        std::mutex m_mutex;
        SOCKET m_socket = INVALID_SOCKET;
        uint64_t m_sessionID = 0; // 0이면 닫힘

        bool IsOpenLocked(uint64_t sessionID) const {
            return m_sessionID != 0 && m_sessionID == sessionID;
        }

        SocketPostResult ToPostResult(int result, const char* operation) const {
            if (result != SOCKET_ERROR)
                return SocketPostResult::Posted;
            const int error = WSAGetLastError();
            if (error == WSA_IO_PENDING)
                return SocketPostResult::Posted;
            Core::errorLogger->LogWarn("SessionSocket", "socket post failed", {{"func", operation}, {"socket", m_socket}, {"error", error}});
            return SocketPostResult::Failed;
        }

    public:
        SessionSocket() = default;
        SessionSocket(const SessionSocket&) = delete;
        SessionSocket& operator=(const SessionSocket&) = delete;

        void Open(SOCKET sock, uint64_t sessionID) {
            std::lock_guard lock(m_mutex);
            m_socket = sock;
            m_sessionID = sessionID;
        }

        SocketPostResult Send(uint64_t sessionID, STOverlappedEx& work) {
            std::lock_guard lock(m_mutex);
            if (!IsOpenLocked(sessionID))
                return SocketPostResult::Closed;
            const int result = WSASend(m_socket, work.wsaBuf.data(), static_cast<DWORD>(work.wsaBuf.size()), nullptr, 0, &work.wsaOverlapped, nullptr);
            return ToPostResult(result, "WSASend");
        }

        SocketPostResult Recv(uint64_t sessionID, STOverlappedEx& work) {
            std::lock_guard lock(m_mutex);
            if (!IsOpenLocked(sessionID))
                return SocketPostResult::Closed;
            DWORD bytesReceived = 0;
            DWORD flags = 0;
            const int result = WSARecv(m_socket, work.wsaBuf.data(), 1, &bytesReceived, &flags, &work.wsaOverlapped, nullptr);
            return ToPostResult(result, "WSARecv");
        }

        bool Close(uint64_t sessionID) {
            std::lock_guard lock(m_mutex);
            if (!IsOpenLocked(sessionID))
                return false;
            CloseLocked();
            return true;
        }

        void CloseIfOpen() {
            std::lock_guard lock(m_mutex);
            if (m_sessionID != 0)
                CloseLocked();
        }

    private:
        void CloseLocked() {
            if (!CancelIoEx(reinterpret_cast<HANDLE>(m_socket), nullptr) && GetLastError() != ERROR_NOT_FOUND) // ERROR_NOT_FOUND: 걸린 I/O 없음
                Core::errorLogger->LogWarn("SessionSocket", "CancelIoEx failed", {{"func", __func__}, {"socket", m_socket}, {"error", GetLastError()}});
            if (closesocket(m_socket) == SOCKET_ERROR) // 취소 completion이 회수될 때까지 RECV 버퍼는 ClientContext가 유지한다.
                Core::errorLogger->LogError("SessionSocket", "closesocket failed", {{"func", __func__}, {"socket", m_socket}, {"error", WSAGetLastError()}});
            m_socket = INVALID_SOCKET;
            m_sessionID = 0;
        }
    };

    // 정책: 슬롯은 서버가 도는 동안 해제하지 않고 재사용한다. 종료할 때는 열려 있는 슬롯을 모두 닫아 남은 I/O를 취소한다.
    class SessionSocketPool : public ISessionSocketCloser {
        std::array<SessionSocket, MAX_CLIENT_CONNECTION> m_sockets;
        std::vector<SessionSocket*> m_free;
        std::mutex m_mutex;

        void CloseSockets() override {
            for (SessionSocket& socket : m_sockets)
                socket.CloseIfOpen();
        }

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
    };
}
