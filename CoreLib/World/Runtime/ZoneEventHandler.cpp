module;

#include <cstdint>

module Core.World.Runtime.ZoneEventHandler;
import <memory>;

import Core.World.ZoneState;
import Core.World.Session.SessionManager;
import Core.World.Session.LobbyZone;
import Core.World.Runtime.ZoneEventRouter.IZoneTransfer;
import Core.Cache.CacheCommandSender;
import Core.Response.ServerResponseWorker.IServerResponseQueue;
import Core.Packet.PacketWriter;
import Core.World.Character.CharacterState;
import Core.World.Runtime.ZoneEventRouter.IZoneRequestQueue;
import Core.World.Session.SessionZoneTransition;
import Core.World.Session.ZoneTransfer;

namespace Core {
    void ZoneEventHandler::ProcessLobbyEntry(ZoneState& zone, const ZoneLobbyEntryEvent& request) {
        const auto sessionID = request.sessionID;
        ZoneChangeResult result;
        const auto outcome = lobbyZone->EnterField(sessionID, request.ownershipEpoch, zone, result);
        if (outcome == ZoneOperationResult::Completed)
            SendZoneChange(sessionID, result);
        else if (outcome == ZoneOperationResult::Rejected)
            SendZoneChangeFailed(sessionID);
    }

    void ZoneEventHandler::ProcessRespawn(ZoneState& zone, const ZoneRespawnEvent& request) {
        const auto sessionID = request.sessionID;
        const auto respawn = sessionManager->CheckRespawnRequest(ZoneSessionContext{.sessionID = sessionID, .zoneID = zone.GetZoneID(), .ownershipEpoch = request.ownershipEpoch});
        if (respawn.status == RespawnRequest::Status::Ignored)
            return;
        if (respawn.status == RespawnRequest::Status::Rejected) {
            SendZoneChangeFailed(sessionID);
            return;
        }
        ZoneChangeResult result;
        switch (zone.Respawn(sessionID, respawn.characterID, request.ownershipEpoch, respawn.status == RespawnRequest::Status::Replay, *zoneTransfer, result)) {
        case ZoneState::RespawnResult::TransferStarted:
            return;
        case ZoneState::RespawnResult::RespawnedInTown:
            if (sessionManager->CompleteTownRespawn(sessionID, request.ownershipEpoch, result))
                SendZoneChange(sessionID, result);
            return;
        case ZoneState::RespawnResult::Failed:
            SendZoneChangeFailed(sessionID);
            return;
        }
    }

    void ZoneEventHandler::ProcessZoneTransfer(ZoneState& zone, const std::shared_ptr<ZoneTransfer>& transfer, bool returning) {
        if (!transfer)
            return;

        const auto sessionID = transfer->character.sessionID;
        const auto snapshot = sessionManager->ReadZoneTransfer(transfer, zone.GetZoneID(), returning);
        if (!snapshot)
            return;

        ZoneChangeResult result;
        if (!zone.TryResolveZoneTransfer(*snapshot, returning, result)) {
            if (returning || !zoneTransfer->TryEnqueueTransferRejected(transfer))
                zoneTransfer->EnqueueLobbyReturn(transfer);
            return;
        }

        const auto committed = sessionManager->CompleteZoneTransfer(transfer, zone.GetZoneID(), returning);
        if (!committed) {
            // Disconnect may have taken the pending record while admission was in progress.
            CharacterState discarded;
            if (!zone.EmigrateChar(sessionID, discarded))
                errorLogger->LogError("ZoneEventHandler", "could not roll back transfer admission", {{"func", __func__}, {"sessionID", sessionID}});
            return;
        }
        zone.CommitZoneArrival(sessionID, committed->profileID, committed->profileVersion, !returning && !snapshot->IsRespawn(), snapshot->skillSlot, snapshot->aimAngle);
        if (returning) {
            if (snapshot->IsRespawn())
                SendZoneChangeFailed(sessionID);
            return;
        }
        result.chatID = committed->chatID;
        result.ownershipEpoch = committed->ownershipEpoch;
        SendZoneChange(sessionID, result);
    }

    void ZoneEventHandler::ApplyProfileVersion(ZoneState& zone, const ProfileVersionUpdate& update) {
        auto route = sessionManager->RouteProfileVersion(update);
        if (route && *route == zone.GetZoneID()) {
            zone.UpdateProfileVersion(update.sessionID, update.profileID, update.version);
            return;
        }
        if (route && *route == 0)
            route = lobbyZone->ApplyProfileVersion(update);
        if (route && !zoneRequests->TryEnqueueProfileVersion(*route, update))
            errorLogger->LogWarn("ZoneEventHandler", "could not route profile version", {{"func", __func__}, {"sessionID", update.sessionID}, {"zoneID", *route}});
    }

    void ZoneEventHandler::ProcessDisconnect(ZoneState& zone, const ZoneDisconnectEvent& request) {
        const auto zoneID = zone.GetZoneID();
        std::shared_ptr<ZoneTransfer> pending;
        if (!sessionManager->CompleteZoneDisconnect(ZoneSessionContext{.sessionID = request.sessionID, .zoneID = zoneID, .ownershipEpoch = request.ownershipEpoch}, pending))
            return;

        if (pending) {
            cacheCommands->EnqueueCharacterStateUpdate(request.sessionID, pending->character);
            return;
        }
        CharacterState character;
        if (zone.EmigrateChar(request.sessionID, character))
            cacheCommands->EnqueueCharacterStateUpdate(request.sessionID, character);
        else
            gameLogger->LogWarn("ZoneEventHandler", "disconnect character not found", {{"func", __func__}, {"sessionID", request.sessionID}, {"zoneID", zoneID}});
    }

    void ZoneEventHandler::ProcessBootstrap(ZoneState& zone, const ZoneBootstrapEvent& request) {
        const auto info = sessionManager->PrepareZoneBootstrap(ZoneSessionContext{.sessionID = request.sessionID, .zoneID = zone.GetZoneID(), .ownershipEpoch = request.ownershipEpoch}, request.resendZoneChange);
        if (!info)
            return;
        if (request.resendZoneChange) {
            ZoneChangeResult transition;
            if (zone.DescribeZoneChange(request.sessionID, info->chatID, request.ownershipEpoch, transition))
                SendZoneChange(request.sessionID, transition);
            return;
        }
        zone.EnqueueBootstrap(request.sessionID, request.ownershipEpoch, info->bootstrapID);
    }

    void ZoneEventHandler::SendZoneChangeFailed(uint64_t sessionID) {
        responses->Enqueue(sessionID, writer->WriteZoneChangeFailed());
    }

    void ZoneEventHandler::SendZoneChange(uint64_t sessionID, const ZoneChangeResult& transition) {
        responses->EnqueueZoneChange(sessionID, writer->WriteZoneChangeSucess(transition), transition.zoneID, transition.ownershipEpoch);
    }

    void ZoneEventHandler::SaveRemainingCharacters(ZoneState& zone) {
        CharacterState character;
        while (zone.TakeCharacter(character))
            cacheCommands->EnqueueCharacterStateUpdate(character.sessionID, character);
    }
}
