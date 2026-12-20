module;
#include <cstdint>

module Core.NonSimulation.Handler.Zone;
import <utility>;
import <memory>;

import Core.LoggerGlobal;
import Core.World.Session.LobbyZone;
import Core.World.Session.Manager;
import Core.World.Runtime.EventRouter.IZonePacketQueue;
import Core.World.Runtime.EventRouter.IZoneRequestQueue;
import Core.Packet.Types;
import Core.Response.Worker.IServerResponseQueue;
import Core.Packet.Writer;
import Core.Interface.IItemData;
import Core.Packet.Header;

namespace Core {
    void ZoneRequestHandler::Resync(IPacketView* p) {
        if (p->GetLength() == sizeof(PacketStruct<ZoneResyncBody>)) {
            const auto* body = parseBody<ZoneResyncBody>(p->GetPtr());
            const auto route = sessionManager.GetBootstrapRoute(p->GetSessionID(), body->ownershipEpoch);
            if (route)
                zoneRequests.TryEnqueueBootstrap(ZoneSessionContext{.sessionID = p->GetSessionID(), .zoneID = route->zoneID, .ownershipEpoch = route->ownershipEpoch}, false);
        }
    }

    void ZoneRequestHandler::ZoneChange(IPacketView* p) {
        const auto session = p->GetSessionID();
        if (p->GetLength() == sizeof(PacketStruct<ZoneChangeBody>)) {
            const auto request = sessionManager.GetLobbyEntry(session, parseBody<ZoneChangeBody>(p->GetPtr())->op);
            if (request) {
                const auto destination = lobbyZone.FindEntryZone(session, request->characterID);
                if (destination != 0 && zoneRequests.TryEnqueueLobbyEntry(ZoneSessionContext{.sessionID = session, .zoneID = destination, .ownershipEpoch = request->ownershipEpoch}))
                    return;
            }
        }
        responses.Enqueue(session, writer.WriteZoneChangeFailed());
    }

    void ZoneRequestHandler::RespawnToTown(IPacketView* p) {
        const auto session = p->GetSessionID();
        const bool validHeader = p->GetLength() == sizeof(PacketStruct<RespawnToTownBody>) && parseHeader(p->GetPtr())->magic == MAGIC &&
                                 parseHeader(p->GetPtr())->opcode == OP::RESPAWN_TO_TOWN && parseHeader(p->GetPtr())->length == p->GetLength() &&
                                 !IsSimulationFlag(parseHeader(p->GetPtr())->flags);
        if (validHeader) {
            const auto route = sessionManager.GetRespawnRoute(session, parseBody<RespawnToTownBody>(p->GetPtr())->ownershipEpoch);
            if (route) {
                const ZoneSessionContext context{.sessionID = session, .zoneID = route->zoneID, .ownershipEpoch = route->ownershipEpoch};
                if (route->alreadyPending
                    || (route->resync ? zoneRequests.TryEnqueueBootstrap(context, true) : zoneRequests.TryEnqueueRespawn(context)))
                    return;
            }
        }
        responses.Enqueue(session, writer.WriteZoneChangeFailed());
    }

    void ZoneRequestHandler::ForwardZoneRequest(std::unique_ptr<IPacketView, PacketViewDeleter> packet) {
        const auto sessionID = packet->GetSessionID();
        const auto zoneID = sessionManager.GetZoneID(sessionID);
        const auto opcode = packet->GetOpcode();
        if (opcode == OP::ITEM_USE) {
            const auto request = *parseBody<ItemUseRequestBody>(packet->GetPtr());
            if (zonePackets.TryEnqueuePacket(zoneID, std::move(packet)))
                return;
            const ItemUseResponseBody result{
                .requestID = request.requestID,
                .itemID = request.itemID,
                .status = static_cast<uint8_t>(ItemUseStatus::Busy),
                .remainingQuantity = 0,
                .cooldownRemainingTicks = 0
            };
            errorLogger->LogWarn("ZoneRequestHandler", "item request queue full", {{"func", __func__}, {"sessionID", sessionID}, {"zoneID", zoneID}});
            responses.Enqueue(sessionID, writer.WriteItemUseResponse(result));
            return;
        }
        uint64_t requestID, epoch;
        uint32_t itemID = 0;
        uint8_t slot = 0;
        const bool write = opcode == OP::EQUIPMENT_SET;
        if (write) {
            const auto request = *parseBody<EquipmentSetRequestBody>(packet->GetPtr());
            if (!Data::IsValidEquipmentSlot(static_cast<Data::EquipmentSlot>(request.slot)))
                return;
            requestID = request.requestID;
            epoch = request.ownershipEpoch;
            slot = request.slot;
            itemID = request.itemID;
        } else {
            const auto request = *parseBody<EquipmentGetRequestBody>(packet->GetPtr());
            requestID = request.requestID;
            epoch = request.ownershipEpoch;
        }
        EquipmentResponseBody result{
            .requestID = requestID,
            .ownershipEpoch = epoch,
            .operation = static_cast<uint8_t>(write ? 1 : 0),
            .status = static_cast<uint8_t>(EquipmentStatus::Invalid),
            .slot = slot
        };
        const auto check = sessionManager.CheckEquipment(sessionID, zoneID, requestID, epoch, write, slot, itemID, result);
        if (check == SessionRequestStatus::Ready) {
            if (zonePackets.TryEnqueuePacket(zoneID, std::move(packet)))
                return;
            result.status = static_cast<uint8_t>(EquipmentStatus::Busy);
            errorLogger->LogWarn("ZoneRequestHandler", "equipment request queue full", {{"func", __func__}, {"sessionID", sessionID}, {"zoneID", zoneID}});
        } else if (check == SessionRequestStatus::StaleOwnership)
            result.status = static_cast<uint8_t>(EquipmentStatus::StaleOwnership);
        else if (check == SessionRequestStatus::StaleRequest)
            result.status = static_cast<uint8_t>(EquipmentStatus::StaleRequest);
        responses.Enqueue(sessionID, writer.WriteEquipmentResponse(result));
    }
}
