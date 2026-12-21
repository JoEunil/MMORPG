module;

#include <winsock2.h>
#include <cstddef>
#include <cstdint>

export module Net.Config;
import <algorithm>;
import <bit>;
import <chrono>;
import <limits>;
import Core.Config;
import Core.Packet.Types;
import Core.Packet.Config;
import Core.Packet.Header;
export namespace Net {
    // Net에서 사용하는 Core 계약(타입·상수·프로토콜 규칙·용량)을 모아 연결하는 곳.
    using PacketHeader = Core::PacketHeader;
    using Pong = Core::Pong;

    static_assert(sizeof(PacketHeader) == 8);
    static_assert(offsetof(PacketHeader, length) == 2);
    static_assert(offsetof(PacketHeader, opcode) == 6);
    static_assert(offsetof(PacketHeader, flags) == 7);

    inline constexpr uint16_t MAGIC = Core::MAGIC;
    inline constexpr uint16_t MAX_DEFINED_OPCODE = Core::MAX_DEFINED_OPCODE;
    inline constexpr uint8_t AUTH_OPCODE = static_cast<uint8_t>(Core::OP::AUTH);
    inline constexpr uint8_t PONG_OPCODE = static_cast<uint8_t>(Core::OP::PONG);
    inline constexpr uint8_t MASK_EXIST = Core::MASK_EXIST;
    inline constexpr uint8_t MASK_AUTHENTICATED = Core::MASK_AUTHENTICATED;
    inline constexpr uint8_t MASK_NOT_CHEAT = Core::MASK_NOT_CHEAT;

    // 프로토콜 규칙의 구현은 Core에 두고, 수신 필터에서 사용할 함수를 연결한다.
    inline constexpr auto GetReqPacketLen = &Core::GetReqPacketLen;
    inline constexpr auto IsElasticReqPacket = &Core::IsElasticReqPacket;
    inline constexpr auto IsSimulationFlag = &Core::IsSimulationFlag;
    inline constexpr auto IsSimulationOpcode = &Core::IsSimulationOpcode;

    inline constexpr size_t PACKET_HEADER_SIZE = sizeof(Core::PacketHeader);
    inline constexpr uint32_t MAX_REQ_PACKET_LEN = Core::MAX_REQ_PACKET_LEN;
    inline constexpr uint16_t SEND_BUFFER_RESERVE = Core::AOICellCount;
    inline constexpr size_t REQUIRED_GIANT_PACKET_LENGTH = std::max({
        sizeof(Core::PacketStruct<Core::FullSnapshotBody>),
        sizeof(Core::PacketStruct<Core::MonsterFullSnapshotBody>),
        Core::MAX_ZONE_CAPACITY * 10 * sizeof(Core::DeltaUpdateField)
    });
}

export namespace Net {
	inline constexpr uint8_t IOCP_THREADPOOL_SIZE = 8; // IOCP 워커
	inline constexpr uint16_t MAX_CLIENT_CONNECTION = 5000;
    inline constexpr const char* LISTEN_ADDRESS = "0.0.0.0"; // 모든 인터페이스에서 접속을 받는다.
	inline constexpr uint16_t LISTEN_PORT = 19999;
    inline constexpr uint16_t PREPOSTED_ACCEPTS = 10; // 미리 걸어 두는 AcceptEx 수

	inline constexpr uint32_t NORMAL_PACKET_LENGTH = 512; 
	inline constexpr uint32_t BIG_PACKET_LENGTH = 32768;  
	inline constexpr uint32_t GIANT_PACKET_LENGTH = 256 * 1024; 
	static_assert(GIANT_PACKET_LENGTH >= REQUIRED_GIANT_PACKET_LENGTH);

	inline constexpr uint32_t PACKETPOOL_SIZE = 30000;
	inline constexpr uint32_t BPACKETPOOL_SIZE = 20000;
	inline constexpr uint32_t GPACKETPOOL_SIZE = 4096; // 1 GiB. 캐릭터 Full·Delta 스냅샷과 bootstrap에 쓴다.
	inline constexpr uint32_t OVERLAPPEDPOOL_SIZE = MAX_CLIENT_CONNECTION * 16;
	inline constexpr uint32_t PACKETVIEWPOOL_SIZE = 50000;

	inline constexpr uint16_t FLUSH_CONTEXTPOOL = 500;

	inline constexpr uint32_t SEND_QUEUE_SIZE = 32;
	inline constexpr uint8_t MAX_IN_FLIGHT_SENDS = 8;
	// 제약: SO_SNDBUF=0에서는 WSASend가 완료될 때까지 넘긴 버퍼의 페이지가 잠긴다.
	//       세션당 잠기는 양을 MAX_SEND_BATCH × MAX_IN_FLIGHT_SENDS 요청으로 제한한다.
	inline constexpr uint8_t MAX_SEND_BATCH = 8;
	inline constexpr bool ZERO_COPY_SEND = true;
	static_assert(MAX_IN_FLIGHT_SENDS > 0);
	static_assert(MAX_SEND_BATCH > 0);

	inline constexpr uint16_t RECV_BUFFER_SIZE = 128;   
	inline constexpr uint32_t RING_BUFFER_SIZE_MIN = RECV_BUFFER_SIZE* 256; 
	inline constexpr uint32_t RING_BUFFER_SIZE = std::bit_ceil(RING_BUFFER_SIZE_MIN);
	static_assert(RING_BUFFER_SIZE_MIN > 0 && RING_BUFFER_SIZE <= std::numeric_limits<uint16_t>::max(),
		"RING_BUFFER_SIZE must be nonzero and fit in uint16_t");
	inline constexpr uint32_t RING_BUFFER_SIZE_MASK = RING_BUFFER_SIZE - 1;
	inline constexpr uint16_t MAX_PACKET_LEN = 4096; // PacketPool에서 미리 할당할 패킷 크기, 대용량 상태 동기화 패킷 처리를 위해 4KB로 설정

	inline constexpr uint16_t RELEASE_Q_SIZE_MIN = RING_BUFFER_SIZE / PACKET_HEADER_SIZE;

	inline constexpr uint16_t RELEASE_Q_SIZE = std::bit_ceil(RELEASE_Q_SIZE_MIN);
	inline constexpr uint16_t RELEASE_Q_SIZE_MASK = RELEASE_Q_SIZE - 1;

	inline constexpr uint16_t SESSION_SHARD_SIZE = 16;
	inline constexpr uint16_t SESSION_SHARD_MASK = SESSION_SHARD_SIZE-1;
	inline constexpr uint8_t PING_COUNT_LIMIT = 5;

	inline constexpr std::chrono::seconds PING_LOOP_WAIT = std::chrono::seconds(1);


	inline constexpr uint64_t BYTES_TOKEN_CAPACITY = 10000;
	inline constexpr uint64_t BYTES_TOKEN_REFILL_RATE = 10;    // bytes/ms
	
	inline constexpr uint64_t RECV_TOKEN_CAPACITY = 500;
	inline constexpr uint64_t RECV_TOKEN_REFILL_RATE = 1;    // recv/10ms
	inline constexpr uint64_t RECV_UNIT = 10;    // 10ms

	inline constexpr size_t ACCEPT_BUFFER_SIZE = (sizeof(SOCKADDR_IN) + 16) * 2;

	constexpr uint8_t RELEASE = 0;
	constexpr uint8_t ACQUIRE = 1;

	static_assert(std::has_single_bit(SESSION_SHARD_SIZE), "SESSION_SHARD_SIZE must be a power of two");
	static_assert(std::has_single_bit(RELEASE_Q_SIZE), "RELEASE_Q_SIZE must be a power of two");
}
