module;

#include <cstdint>

export module Net.PacketFilter;
import <memory>;
import <optional>;
import Net.Config;
import Net.ClientContext.Jitter;
import Net.ClientContext.AccumulatedBuffer;
import Net.PerfCollector.IJitterCounter;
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
    public:
        NetPacketFilter(Core::IPacketDispatcher& p, IJitterCounter& j, Core::ICachedClock& c)
            : packetDispatcher(p), jitterCounter(j), clock(c) {
        }

        static PacketValidation HasCompletePacket(const AccumulatedBuffer& accumulatedBuf, PacketHeader& header, uint64_t sessionId);
        bool TryDispatch(std::unique_ptr<Core::IPacketView, Core::PacketViewDeleter> pv, Jitter& jitter, std::optional<uint64_t>& pongRTT) const;
        void Disconnect(uint64_t sessionID) const {
            packetDispatcher.Disconnect(sessionID);
        }

    private:
        Core::IPacketDispatcher& packetDispatcher;
        IJitterCounter& jitterCounter;
        Core::ICachedClock& clock;

        static PacketHeader ParseHeader(const AccumulatedBuffer& accumulatedBuf);
        static bool CheckPacketValid(const AccumulatedBuffer& accumulatedBuf, const PacketHeader& header, uint64_t sessionID);
    };

}
