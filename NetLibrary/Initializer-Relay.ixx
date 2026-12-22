module;

#include <cstdint>

export module Net.Initializer:Relay;
import <memory>;
import Core.Interface.IPacket;
import Core.Interface.IPacketView;
import Core.Interface.IPacketDispatcher;
import Core.Interface.IPingPacketWriter;
import Core.LoggerGlobal;

namespace Net {
    // 정책: Core는 Net보다 늦게 만들어지므로, 내부 컴포넌트는 중계 객체를 받고 실제 대상은 InjectDependencies에서 연결한다.
    class PacketDispatcherRelay : public Core::IPacketDispatcher {
    public:
        void Bind(Core::IPacketDispatcher* target) { m_target = target; }
        bool IsBound() const {
            if (m_target == nullptr) {
                Core::sysLogger->LogError("Initializer", "packet dispatcher not bound", {{"func", __func__}});
                return false;
            }
            return true;
        }
        void Process(std::unique_ptr<Core::IPacketView, Core::PacketViewDeleter> pv) override {
            m_target->Process(std::move(pv));
        }
        void Disconnect(uint64_t sessionID) override {
            m_target->Disconnect(sessionID);
        }
        uint8_t HealthCheck(uint64_t sessionID) override {
            return m_target->HealthCheck(sessionID);
        }

    private:
        Core::IPacketDispatcher* m_target = nullptr;
    };

    class PingPacketWriterRelay : public Core::IPingPacketWriter {
    public:
        void Bind(Core::IPingPacketWriter* target) { m_target = target; }
        bool IsBound() const {
            if (m_target == nullptr) {
                Core::sysLogger->LogError("Initializer", "ping packet writer not bound", {{"func", __func__}});
                return false;
            }
            return true;
        }
        std::unique_ptr<Core::IPacket, Core::PacketDeleter> GetPingPacket(uint64_t rtt, uint64_t nowMs) override {
            return m_target->GetPingPacket(rtt, nowMs);
        }

    private:
        Core::IPingPacketWriter* m_target = nullptr;
    };
}
