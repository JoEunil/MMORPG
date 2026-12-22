module;
#include <cstdint>

export module Core.NonSimulation.Handler.WorldEntry;
import <memory>;

import Core.Interface.IPacketView;
import Core.Cache.CommandSender;
import Core.Response.Worker.IServerResponseQueue;
import Core.Interface.ISessionAuth;
import Core.Packet.Writer;
import Core.World.Session.Manager;

export namespace Core {
    class WorldEntryHandler {
    public:
        WorldEntryHandler(IServerResponseQueue& responses, PacketWriter& writer, ISessionAuth& auth,
            const CacheCommandSender& cacheCommands, SessionManager& sessionManager)
            : responses(responses), writer(writer), auth(auth), cacheCommands(cacheCommands),
              sessionManager(sessionManager) {}

        void CheckSession(IPacketView* p);
        void GetCharacterList(IPacketView* p);
        void GetCharacterState(IPacketView* p);

    private:
        IServerResponseQueue& responses;
        PacketWriter& writer;
        ISessionAuth& auth;
        const CacheCommandSender& cacheCommands;
        SessionManager& sessionManager;

        void ResponseSession(uint64_t sessionID, uint8_t resStatus, uint64_t userID);
    };
}
