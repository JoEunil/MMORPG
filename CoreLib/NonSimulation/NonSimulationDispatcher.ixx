module;
#include <memory>

export module Core.NonSimulation.NonSimulationDispatcher;
import Core.Initializer.Declaration;

export import Core.Interface.IPacketView;
export import Core.NonSimulation.NonSimulationEvent;
export import Core.LoggerGlobal;
import Core.NonSimulation.SessionLifecycleHandler;
import Core.NonSimulation.WorldEntryHandler;
import Core.NonSimulation.BazaarRequestHandler;
import Core.NonSimulation.ZoneRequestHandler;
import Core.NonSimulation.PlayerDataRequestHandler;
import Core.NonSimulation.ChatRequestHandler;

export namespace Core {
    class NonSimulationDispatcher {
        struct EventVisitor {
            NonSimulationDispatcher& dispatcher;
            void operator()(NonSimulationWorkEvent& event) const;
            void operator()(NonSimulationDisconnectEvent& event) const;
            void operator()(NonSimulationLobbyReturnEvent& event) const;
        };
        WorldEntryHandler* worldEntry = nullptr;
        BazaarRequestHandler* bazaar = nullptr;
        ZoneRequestHandler* zone = nullptr;
        PlayerDataRequestHandler* playerData = nullptr;
        ChatRequestHandler* chatRequests = nullptr;
        SessionLifecycleHandler* lifecycle = nullptr;
        void Initialize(WorldEntryHandler& worldEntryHandler, BazaarRequestHandler& bazaarHandler,
            ZoneRequestHandler& zoneHandler, PlayerDataRequestHandler& playerDataHandler,
            ChatRequestHandler& chatRequestsHandler, SessionLifecycleHandler& sessionLifecycle) {
            worldEntry = &worldEntryHandler;
            bazaar = &bazaarHandler;
            zone = &zoneHandler;
            playerData = &playerDataHandler;
            chatRequests = &chatRequestsHandler;
            lifecycle = &sessionLifecycle;
        }

        bool IsReady() const {
            if (worldEntry == nullptr) {
                sysLogger->LogError("NonSimulationDispatcher", "worldEntry handler not initialized", {{"func", __func__}});
                return false;
            }
            if (bazaar == nullptr) {
                sysLogger->LogError("NonSimulationDispatcher", "bazaar handler not initialized", {{"func", __func__}});
                return false;
            }
            if (zone == nullptr) {
                sysLogger->LogError("NonSimulationDispatcher", "zone handler not initialized", {{"func", __func__}});
                return false;
            }
            if (playerData == nullptr) {
                sysLogger->LogError("NonSimulationDispatcher", "playerData handler not initialized", {{"func", __func__}});
                return false;
            }
            if (chatRequests == nullptr) {
                sysLogger->LogError("NonSimulationDispatcher", "chatRequests handler not initialized", {{"func", __func__}});
                return false;
            }
            if (lifecycle == nullptr) {
                sysLogger->LogError("NonSimulationDispatcher", "lifecycle handler not initialized", {{"func", __func__}});
                return false;
            }
            return true;
        }
        void ProcessPacket(std::unique_ptr<IPacketView, PacketViewDeleter> packet);
        friend class Initializer;
    public:
        void Process(NonSimulationEvent& event);
    };
}
