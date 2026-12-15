module;

#include <cstdint>

export module Net.PacketFilter;
import <memory>;
import <optional>;
import Net.Initializer;
import Net.Config;
import Net.ClientContext.Jitter;
import Net.ClientContext.AccumulatedBuffer;
import Net.PerfCollector;
import Core.Interface.IPacketDispatcher;
import Core.Interface.ICachedClock;
import Core.LoggerGlobal;
import Core.Interface.IPacketView;

export namespace Net {
    enum class PacketValidation {
        Invalid,
		Incomplete,
        Complete
    };
    class NetPacketFilter {
        static void Initialize(Core::IPacketDispatcher* p, NetPerfCollector* pc, Core::ICachedClock* c) {
            packetDispatcher = p;
            perfCollector = pc;
            clock = c;
        };
        static bool IsReady() {
            if (packetDispatcher == nullptr) {
                Core::sysLogger->LogError("NetPacketFilter", "packetDispatcher not initialized", {{"func", __func__}});
                return false;
            }
            if (perfCollector == nullptr) {
                Core::sysLogger->LogError("NetPacketFilter", "perfCollector not initialized", {{"func", __func__}});
                return false;
            }
            if (clock == nullptr) {
                Core::sysLogger->LogError("NetPacketFilter", "clock not initialized", {{"func", __func__}});
                return false;
            }
            return true;
        }

        static PacketHeader ParseHeader(const AccumulatedBuffer& accumulatedBuf);
        static bool CheckPacketValid(const AccumulatedBuffer& accumulatedBuf, const PacketHeader& header, uint64_t sessionID);

        inline static Core::IPacketDispatcher* packetDispatcher = nullptr;
        inline static NetPerfCollector* perfCollector = nullptr;
        inline static Core::ICachedClock* clock = nullptr;
        friend class Initializer;

    public:
        static PacketValidation HasCompletePacket(const AccumulatedBuffer& accumulatedBuf, PacketHeader& header, uint64_t sessionId);
        static bool TryDispatch(std::unique_ptr<Core::IPacketView, Core::PacketViewDeleter> pv, Jitter& jitter, std::optional<uint64_t>& pongRTT);
        static void Disconnect(uint64_t sessionID) {
            packetDispatcher->Disconnect(sessionID);
        }

    };

}
