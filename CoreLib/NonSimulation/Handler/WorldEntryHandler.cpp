module;
#include <cstring>
#include <cstdint>

module Core.NonSimulation.Handler.WorldEntry;
import <memory>;

import Core.Cache.CommandSender;
import Core.NonSimulation.Config;
import Core.Packet.Types;
import Core.Response.Worker.IServerResponseQueue;
import Core.Packet.Writer;
import Core.World.Session.Manager;
import Core.Interface.ISessionAuth;

namespace Core {
    void WorldEntryHandler::ResponseSession(uint64_t sessionID, uint8_t resStatus, uint64_t userID) {
        const bool authenticated = resStatus == RES_STATUS::SUCCESS;
        if (!sessionManager->CompleteAuth(sessionID, userID, authenticated))
            return;
        if (authenticated)
            responses->Enqueue(sessionID, writer->WriteAuthResponse(resStatus));
        else
            responses->EnqueueThenClose(sessionID, writer->WriteAuthResponse(resStatus));
    }

    void WorldEntryHandler::CheckSession(IPacketView* p) {
        AuthRequestBody* body = parseBody<AuthRequestBody>(p->GetPtr());
        auto privdata = std::make_unique<SessionCallbackData>();
        privdata->sessionID = p->GetSessionID();
        privdata->userID = body->userID;
        std::memcpy(privdata->sessionToken.data(), body->sessionToken, privdata->sessionToken.size());
        privdata->callbackFunc = [this](uint64_t sessionID, uint8_t resStatus, uint64_t userID) {
            ResponseSession(sessionID, resStatus, userID);
        };
        sessionManager->BeginAuth(privdata->sessionID);
        auth->CheckSession(privdata.release());
    }

    void WorldEntryHandler::GetCharacterList(IPacketView* p) {
        const auto sessionID = p->GetSessionID();
        cacheCommands->EnqueueCharacterList(sessionID, CHANNEL_ID, sessionManager->GetUserID(sessionID));
    }

    void WorldEntryHandler::GetCharacterState(IPacketView* p) {
        const auto sessionID = p->GetSessionID();
        const auto* packetBody = parseBody<EnterWorldRequestBody>(p->GetPtr());
        cacheCommands->EnqueueCharacterState(sessionID, CHANNEL_ID, sessionManager->GetUserID(sessionID), packetBody->characterID);
    }
}
