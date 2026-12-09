module;

#include <cstdint>
#include <memory>

module Core.NonSimulation.SessionLifecycleHandler;

import Core.World.Session.SessionManager;
import Core.World.Session.LobbyZone;
import Core.World.Interface.IZoneRequestQueue;
import Core.Cache.CacheCommandSender;
import Core.Response.Interface.IServerResponseQueue;
import Core.Packet.PacketWriter;
import Core.World.Character.CharacterState;

namespace Core {
    void SessionLifecycleHandler::Disconnect(uint64_t sessionID) {
        const auto request = sessionManager->BeginDisconnect(sessionID);
        if (!request)
            return;
        if (request->zoneID != 0) {
            // 실패하면 캐릭터가 Zone에 남아 종료 때에만 저장된다.
            if (!zoneRequests->TryEnqueueDisconnect(ZoneSessionContext{.sessionID = sessionID, .zoneID = request->zoneID, .ownershipEpoch = request->ownershipEpoch}))
                errorLogger->LogError("SessionLifecycleHandler", "could not queue zone disconnect", {{"func", __func__}, {"sessionID", sessionID}, {"zoneID", request->zoneID},
                    {"ownershipEpoch", request->ownershipEpoch}});
            return;
        }
        CharacterState character;
        const bool save = request->chatID != 0 && lobbyZone->EmigrateChar(sessionID, character);
        if (request->chatID == 0)
            lobbyZone->Disconnect(sessionID);
        if (!sessionManager->CompleteLobbyDisconnect(sessionID, request->ownershipEpoch))
            errorLogger->LogError("SessionLifecycleHandler", "lobby disconnect metadata changed", {{"func", __func__}, {"sessionID", sessionID}});
        if (save)
            cacheCommands->EnqueueCharacterStateUpdate(sessionID, character);
    }

    void SessionLifecycleHandler::ReturnToLobby(const std::shared_ptr<ZoneTransfer>& transfer) {
        const auto sessionID = transfer->character.sessionID;
        const auto epoch = lobbyZone->ReturnZoneTransfer(transfer);
        if (!epoch)
            return;

        responses->Enqueue(sessionID, writer->WriteZoneChangeLobby(*epoch));
    }

}
