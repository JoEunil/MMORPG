module;
#include <winsock2.h>
#include <cstdint>

export module Net.IOCP.IAbortSocket;

export namespace Net {
	// 정책: 패킷 검증 실패나 Ping 타임아웃으로 연결을 끊는 쪽이 IOCP 전체가 아니라 소켓 종료만 참조하도록 분리한다.
	class IAbortSocket {
	public:
        virtual ~IAbortSocket() = default;
        virtual void AbortSocket(SOCKET sock, uint64_t expectedSessionID) = 0;
	};
}
