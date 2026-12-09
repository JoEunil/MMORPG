module;

#include <cstdint>
#include <memory>

module Core.Packet.PacketDispatcher;

import Core.Packet.PacketTypes;
import Core.LoggerGlobal;
import Core.Packet.PacketHeader;

namespace Core {
    void PacketDispatcher::Process(std::unique_ptr<IPacketView, PacketViewDeleter> pv) {
        PacketHeader* h = parseHeader(pv->GetPtr());
        
        uint64_t sessionID = pv->GetSessionID();
        
        if (IsSimulationFlag(h->flags)) {
            int16_t zoneID = sessions->GetZoneID(sessionID);
            if (zoneID <= 0) {
                errorLogger->LogWarn("PacketDispatcher", "Invalid ZoneID", {{"func", __func__}, {"zoneID", zoneID}, {"sessionID", pv->GetSessionID()}});
                return;
            }
            zonePackets->TryEnqueuePacket(zoneID, std::move(pv));
        } else {
            nonSimulationQueue->EnqueuePacket(std::move(pv));
        }
    }
    void PacketDispatcher::Disconnect(uint64_t sessionID) {
        nonSimulationQueue->EnqueueDisconnect(sessionID);
    }
}
