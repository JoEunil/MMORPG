module;
#include <cstdint>

export module Core.NonSimulation.Handler.Bazaar;
import <memory>;

import Core.Interface.IPacketView;
import Core.Cache.CommandSender;
import Core.Response.Worker.IServerResponseQueue;
import Core.Packet.Writer;
import Core.World.Session.Manager;

export namespace Core {
    class BazaarRequestHandler {
    public:
        BazaarRequestHandler(IServerResponseQueue& responses, PacketWriter& writer,
            const CacheCommandSender& cacheCommands, SessionManager& sessionManager)
            : responses(responses), writer(writer), cacheCommands(cacheCommands), sessionManager(sessionManager) {}

        void BazaarBuy(IPacketView* p);
        void BazaarRegister(IPacketView* p);
        void BazaarOutboxList(IPacketView* p);
        void BazaarCheckOutbox(IPacketView* p);
        void BazaarCancelListing(IPacketView* p);
        void BazaarClaim(IPacketView* p);
        void BazaarMyList(IPacketView* p);
        void BazaarSearch(IPacketView* p);

    private:
        IServerResponseQueue& responses;
        PacketWriter& writer;
        const CacheCommandSender& cacheCommands;
        SessionManager& sessionManager;
    };
}
