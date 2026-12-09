module;
#include <cstdint>
#include <memory>
#include <variant>

export module Core.NonSimulation.NonSimulationEvent;

export import Core.Interface.IPacketView;
import Core.World.Session.ZoneTransfer;

export namespace Core {
    struct NonSimulationWorkEvent {
        std::unique_ptr<IPacketView, PacketViewDeleter> work;
    };

    struct NonSimulationDisconnectEvent {
        uint64_t sessionID = 0;
    };

    struct NonSimulationLobbyReturnEvent {
        std::shared_ptr<ZoneTransfer> transfer;
    };

    using NonSimulationEvent = std::variant<NonSimulationWorkEvent, NonSimulationDisconnectEvent, NonSimulationLobbyReturnEvent>;
}
