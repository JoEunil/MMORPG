module;

#include <winsock2.h>
#include <cstdint>

export module Net.IOCP.Overlapped;
import <memory>;
import <vector>;
import Net.Config;
import Net.ClientContext.IReceiveContext;
import Core.Interface.IPacket;

export namespace Net {
    enum class IOOperation : uint8_t
    {
        RECV, // 0
        SEND, // 1
        ACCEPT, // 2
    };

    struct alignas(64)  STOverlappedEx {
        WSAOVERLAPPED   wsaOverlapped{};    //Overlapped IO 구조체
        int totalBytes = 0;
        SOCKET          clientSocket = INVALID_SOCKET;     // 클라이언트 소켓
        IReceiveContext* receiveContext = nullptr; // RECV 버퍼 소유자. completion까지 재사용 금지
        uint64_t        sessionID = 0;     // 등록 당시 세션. 소켓/Context 재사용 검증용
        std::vector<WSABUF> wsaBuf;           // 버퍼 정보를 담는 구조체,
        //버퍼 크기와 버퍼 포인터를 담고 있음, 버퍼 관리는 send는 PacketPool, recv는 ClientContext에서

        IOOperation op = IOOperation::RECV;
        std::unique_ptr<Core::IPacket, Core::PacketDeleter> uniquePacket; // 단일 대상 send
        std::shared_ptr<Core::IPacket> sharedPacket; // 여러 대상 send
        std::vector<std::shared_ptr<Core::IPacket>> packetChunks;

        STOverlappedEx() {
            wsaBuf.reserve(SEND_BUFFER_RESERVE);
            packetChunks.reserve(SEND_BUFFER_RESERVE);
        }
        STOverlappedEx(const STOverlappedEx&) = delete;
        STOverlappedEx& operator=(const STOverlappedEx&) = delete;

        void Reset()
        {
            wsaOverlapped = {};
            totalBytes = 0;
            clientSocket = INVALID_SOCKET;
            receiveContext = nullptr;
            sessionID = 0;

            wsaBuf.clear();

            uniquePacket.reset();
            sharedPacket.reset();
            packetChunks.clear();
        }
    };

}
