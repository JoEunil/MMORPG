module;
#include <cstdint>

export module Core.NonSimulation.Handler.Bazaar;
import <memory>;
import Core.Initializer;

import Core.Interface.IPacketView;
import Core.LoggerGlobal;
import Core.Cache.CommandSender;
import Core.Response.Worker.IServerResponseQueue;
import Core.Packet.Writer;
import Core.World.Session.Manager;

export namespace Core {
    class BazaarRequestHandler {
        IServerResponseQueue* responses = nullptr;
        PacketWriter* writer = nullptr;
        const CacheCommandSender* cacheCommands = nullptr;
        SessionManager* sessionManager = nullptr;

        void Initialize(IServerResponseQueue* responsesValue, PacketWriter* writerValue, const CacheCommandSender* cacheCommandsValue, SessionManager* sessionManagerValue) {
            responses = responsesValue;
            writer = writerValue;
            cacheCommands = cacheCommandsValue;
            sessionManager = sessionManagerValue;
        }
        bool IsReady() const {
            if (responses == nullptr) {
                sysLogger->LogError("BazaarRequestHandler", "responses not initialized", {{"func", __func__}});
                return false;
            }
            if (writer == nullptr) {
                sysLogger->LogError("BazaarRequestHandler", "writer not initialized", {{"func", __func__}});
                return false;
            }
            if (cacheCommands == nullptr) {
                sysLogger->LogError("BazaarRequestHandler", "cacheCommands not initialized", {{"func", __func__}});
                return false;
            }
            if (sessionManager == nullptr) {
                sysLogger->LogError("BazaarRequestHandler", "sessionManager not initialized", {{"func", __func__}});
                return false;
            }
            return true;
        }
        friend class Initializer;

    public:
        void BazaarBuy(IPacketView* p);
        void BazaarRegister(IPacketView* p);
        void BazaarOutboxList(IPacketView* p);
        void BazaarCheckOutbox(IPacketView* p);
        void BazaarCancelListing(IPacketView* p);
        void BazaarClaim(IPacketView* p);
        void BazaarMyList(IPacketView* p);
        void BazaarSearch(IPacketView* p);
    };
}
