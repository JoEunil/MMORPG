module;

#include <cstdint>

export module Net.PacketPool:Pool;
import <atomic>;
import <vector>;
import <mutex>;
import <functional>;
import :Packet;
import Base.FixedObjectPool;
import Core.Interface.IPacket;
import Core.Interface.IPacketPool;
import Core.LoggerGlobal;

namespace Net {
    template <uint32_t PoolSize>
    class PacketPool : public Core::IPacketPool {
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

    private:
        const uint32_t m_packetLen;

        // 제약: FixedObjectPool은 생성 인자를 const&로 받으므로, 풀 참조는 std::ref로 넘긴다.
        Base::FixedObjectPool<Packet, PoolSize> m_fixedPool{ m_packetLen, std::ref(*this) };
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
    };
}
