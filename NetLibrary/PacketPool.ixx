module;

#include <atomic>
#include <vector>
#include <mutex>
#include <cstdint>

export module Net.PacketPool;
import Net.Initializer.Declaration;
import Net.Config;
import Net.Packet;
import Base.FixedObjectPool;
export import Core.Interface.IPacket;
export import Core.Interface.IPacketPool;
export import Core.LoggerGlobal;
export import Core.Interface.IPacketPoolManager;

export namespace Net {
    template <uint32_t PoolSize>
    class PacketPool : public Core::IPacketPool {
        const uint32_t m_packetLen;

        Base::FixedObjectPool<Packet, PoolSize> m_fixedPool{ m_packetLen, this };
        std::atomic<bool> m_exhausted = false;

        Packet* Allocate() {
            Packet* packet = m_fixedPool.Allocate();
            if (packet == nullptr) {
                if (!m_exhausted.exchange(true, std::memory_order_relaxed))
                    Core::errorLogger->LogWarn("PacketPool", "packet pool exhausted", {{"func", __func__}, {"packetLength", static_cast<uint64_t>(m_packetLen)}});
                return nullptr;
            }
            if (m_exhausted.load(std::memory_order_relaxed) && m_exhausted.exchange(false, std::memory_order_relaxed))
                Core::errorLogger->LogInfo("PacketPool", "packet pool recovered", {{"func", __func__}, {"packetLength", static_cast<uint64_t>(m_packetLen)}});
            packet->SetLength(0);
            return packet;
        }

        bool IsReady() const {
            if (m_fixedPool.GetPoolSize() < PoolSize / 2) {
                Core::sysLogger->LogError("PacketPool", "m_fixedPool not initialized", {{"func", __func__}});
                return false;
			}
            return true;
        }

        friend class Initializer;
        friend class PacketPoolManager;
    public:
		explicit PacketPool(uint32_t packetLen) :m_packetLen(packetLen) {
        }

		std::shared_ptr<Core::IPacket> Acquire() override {
			Packet* packet = Allocate();
			if (packet == nullptr) {
				return nullptr;
			}

			// 커스텀 deleter: delete 대신 PacketPool에 반환
			return std::shared_ptr<Core::IPacket>(packet, [this](Packet* p) { this->Return(p); });
		}

		std::unique_ptr<Core::IPacket, Core::PacketDeleter> AcquireUnique() override {
			Packet* packet = Allocate();
			if (packet == nullptr) {
				return nullptr;
			}
			return std::unique_ptr<Core::IPacket, Core::PacketDeleter>(static_cast<Core::IPacket*>(packet));
		}

		void Return(Core::IPacket* packet) override {
			Packet* p = static_cast<Packet*>(packet);
			m_fixedPool.Deallocate(p);
		}

        size_t GetPoolSize() const {
            return m_fixedPool.GetPoolSize();
        }
    };
}

export namespace Net {
    class PacketPoolManager : public Core::IPacketPoolManager {
        PacketPool<PACKETPOOL_SIZE> m_normalPool{ NORMAL_PACKET_LENGTH };
        PacketPool<BPACKETPOOL_SIZE> m_bigPool{ BIG_PACKET_LENGTH };
        PacketPool<GPACKETPOOL_SIZE> m_giantPool{ GIANT_PACKET_LENGTH };

        bool IsReady() const {
            return m_normalPool.IsReady() && m_bigPool.IsReady() && m_giantPool.IsReady();
        }
        friend class Initializer;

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
    };
}
