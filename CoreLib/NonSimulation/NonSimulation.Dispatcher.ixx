module;

export module Core.NonSimulation.Dispatcher;
import <memory>;

import Core.Interface.IPacketView;
import Core.NonSimulation.Event;
import Core.NonSimulation.Handler.SessionLifecycle;
import Core.NonSimulation.Handler.WorldEntry;
import Core.NonSimulation.Handler.Bazaar;
import Core.NonSimulation.Handler.Zone;
import Core.NonSimulation.Handler.PlayerData;
import Core.NonSimulation.Handler.Chat;

export namespace Core {
    class NonSimulationDispatcher {
    public:
        NonSimulationDispatcher(WorldEntryHandler& worldEntry, BazaarRequestHandler& bazaar, ZoneRequestHandler& zone,
            PlayerDataRequestHandler& playerData, ChatRequestHandler& chatRequests,
            SessionLifecycleHandler& lifecycle)
            : worldEntry(worldEntry), bazaar(bazaar), zone(zone), playerData(playerData),
              chatRequests(chatRequests), lifecycle(lifecycle) {}

        void Process(NonSimulationEvent& event);

    private:
        struct EventVisitor {
            NonSimulationDispatcher& dispatcher;
            void operator()(NonSimulationWorkEvent& event) const;
            void operator()(NonSimulationDisconnectEvent& event) const;
            void operator()(NonSimulationLobbyReturnEvent& event) const;
        };
        WorldEntryHandler& worldEntry;
        BazaarRequestHandler& bazaar;
        ZoneRequestHandler& zone;
        PlayerDataRequestHandler& playerData;
        ChatRequestHandler& chatRequests;
        SessionLifecycleHandler& lifecycle;

        void ProcessPacket(std::unique_ptr<IPacketView, PacketViewDeleter> packet);
    };
}
