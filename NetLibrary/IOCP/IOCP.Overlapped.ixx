module;

#include <winsock2.h>
#include <cstdint>

export module Net.IOCP.Overlapped;
import <memory>;
import <vector>;
import Net.Config;
import Net.ClientContext.IReceiveContext;
import Core.Interface.IPacket;
import Core.Interface.INetworkSender;

export namespace Net {
    enum class IOOperation : uint8_t
    {
        RECV, // 0
        SEND, // 1
        ACCEPT, // 2
    };

    // 송신 요청 하나. 단일 패킷이거나, 헤더와 여러 세션이 함께 쓰는 chunk 목록이다.
    struct SendItem {
        std::unique_ptr<Core::IPacket, Core::PacketDeleter> unique;
        std::shared_ptr<Core::IPacket> shared;
        std::shared_ptr<const Core::PacketChunks> chunks;

        void AppendBuffers(std::vector<WSABUF>& out) const {
            if (unique)
                out.push_back(WSABUF{unique->GetLength(), reinterpret_cast<char*>(unique->GetBuffer())});
            if (shared)
                out.push_back(WSABUF{shared->GetLength(), reinterpret_cast<char*>(shared->GetBuffer())});
            if (!chunks)
                return;
            for (const auto& chunk : *chunks) {
                if (chunk && chunk->GetLength() != 0)
                    out.push_back(WSABUF{chunk->GetLength(), reinterpret_cast<char*>(chunk->GetBuffer())});
            }
        }
    };

    // 제약: Windows I/O API는 LPOVERLAPPED raw pointer로 요청을 받고 완료 시 같은 주소를 돌려준다.
    //       WSAOVERLAPPED를 상속해 완료 처리에서 static_cast로 되돌리고,
    //       커널이 포인터를 쥐는 동안은 스마트 포인터 대신 풀이 수명을 관리한다.
    struct alignas(64)  STOverlappedEx : WSAOVERLAPPED {
        int totalBytes = 0;
        SOCKET          clientSocket = INVALID_SOCKET;     // 클라이언트 소켓
        IReceiveContext* receiveContext = nullptr; // RECV 버퍼 소유자. completion까지 재사용 금지
        uint64_t        sessionID = 0;     // 등록 당시 세션. 소켓/Context 재사용 검증용
        std::vector<WSABUF> wsaBuf;           // 버퍼 정보를 담는 구조체,
        //버퍼 크기와 버퍼 포인터를 담고 있음, 버퍼 관리는 send는 PacketPool, recv는 ClientContext에서

        IOOperation op = IOOperation::RECV;
        // 제약: WSASend가 완료될 때까지 wsaBuf가 가리키는 패킷을 붙잡아 둔다.
        std::vector<SendItem> sendItems;

        STOverlappedEx() : WSAOVERLAPPED{} {
            wsaBuf.reserve(SEND_BUFFER_RESERVE);
        }
        STOverlappedEx(const STOverlappedEx&) = delete;
        STOverlappedEx& operator=(const STOverlappedEx&) = delete;

        void ClearOverlapped() {
            static_cast<WSAOVERLAPPED&>(*this) = {};
        }

        void Reset()
        {
            ClearOverlapped();
            totalBytes = 0;
            clientSocket = INVALID_SOCKET;
            receiveContext = nullptr;
            sessionID = 0;

            wsaBuf.clear();
            sendItems.clear();
        }
    };

}
