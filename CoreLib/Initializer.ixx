module;

export module Core.Initializer;
import <memory>;

import Core.Data;
import Core.Interface.INetworkSender;
import Core.Interface.IPacketPoolManager;
import Core.Interface.ISessionAuth;
import Core.Interface.IMessageQueue;
import Core.Interface.IProfileCache;
import Core.Interface.IInventoryOperations;
import Core.Interface.IPacketDispatcher;
import Core.Interface.IPingPacketWriter;

export namespace Core {
    class Initializer {
    public:
        Initializer(INetworkSender& networkSender, IPacketPoolManager& packetPoolManager, ISessionAuth& auth,
            IMessageQueue& sendMQ, const Data::GameData& data, IProfileCache* profileCache, IInventoryOperations* inventory = nullptr);
        ~Initializer();

        void Start();
        IPacketDispatcher* GetPacketDispatcher();
        IPingPacketWriter* GetPingPacketWriter();
        IMessageQueue* GetMessageQueue();
        void StopProducers();
        void FinishShutdown();

    private:
        struct Components;
        std::unique_ptr<Components> m;
    };
}
