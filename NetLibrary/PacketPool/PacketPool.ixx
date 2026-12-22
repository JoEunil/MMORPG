module;

#include <cstddef>
#include <cstdint>

export module Net.PacketPool;
import <memory>;
import Net.Config;
import Core.Interface.IPacket;
import Core.Interface.IPacketPoolManager;
export import :Pool;
export import :Packet;

export namespace Net {
    // 정책: PacketPool과 Packet은 파티션에 숨기고, 이 모듈을 가져오는 쪽에는 PacketPoolManager만 보이게 한다.
    class PacketPoolManager : public Core::IPacketPoolManager {
    public:
        std::shared_ptr<Core::IPacket> Acquire(Core::PacketPoolType type) override {
            switch (type) {
            case Core::PacketPoolType::Normal: return m_normalPool.Acquire();
            case Core::PacketPoolType::Big: return m_bigPool.Acquire();
            case Core::PacketPoolType::Giant: return m_giantPool.Acquire();
            }
            return nullptr;
        }

        std::unique_ptr<Core::IPacket, Core::PacketDeleter> AcquireUnique(Core::PacketPoolType type) override {
            switch (type) {
            case Core::PacketPoolType::Normal: return m_normalPool.AcquireUnique();
            case Core::PacketPoolType::Big: return m_bigPool.AcquireUnique();
            case Core::PacketPoolType::Giant: return m_giantPool.AcquireUnique();
            }
            return nullptr;
        }

        size_t GetPoolSize(Core::PacketPoolType type) const {
            switch (type) {
            case Core::PacketPoolType::Normal: return m_normalPool.GetPoolSize();
            case Core::PacketPoolType::Big: return m_bigPool.GetPoolSize();
            case Core::PacketPoolType::Giant: return m_giantPool.GetPoolSize();
            }
            return 0;
        }

    private:
        PacketPool<PACKETPOOL_SIZE> m_normalPool{ NORMAL_PACKET_LENGTH };
        PacketPool<BPACKETPOOL_SIZE> m_bigPool{ BIG_PACKET_LENGTH };
        PacketPool<GPACKETPOOL_SIZE> m_giantPool{ GIANT_PACKET_LENGTH };
    };
}
