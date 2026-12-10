module;

export module Core.World.Interface.ILobbyReturnQueue;
import <memory>;

import Core.World.Session.ZoneTransfer;

export namespace Core {
    class ILobbyReturnQueue {
    public:
        virtual ~ILobbyReturnQueue() = default;
        virtual void EnqueueLobbyReturn(const std::shared_ptr<ZoneTransfer>& transfer) = 0;
    };
}
