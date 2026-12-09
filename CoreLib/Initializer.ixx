module;
#include <memory>

export module Core.Initializer;

import Core.Interface.INetworkSender;
import Core.Interface.IPacketPoolManager;
import Core.Interface.ISessionAuth;
import Core.Interface.IMessageQueue;
import Core.Interface.IProfileCache;
import Core.Interface.IInventoryOperations;
import Core.Interface.IPacketDispatcher;
import Core.Interface.IPingPacketWriter;
import Core.LoggerGlobal;

export namespace Core {
    // The components are defined in the implementation unit, so they can import this module to befriend Initializer.
    class Initializer {
        struct Components;
        std::unique_ptr<Components> m;

    public:
        Initializer();
        ~Initializer();

        void Initialize();
        void InjectDependencies1(INetworkSender* networkSender, IPacketPoolManager* packetPoolManager);
        void InjectDependencies2(INetworkSender* networkSender, ISessionAuth* session, IMessageQueue* sendMQ, IProfileCache* profileCache, IInventoryOperations* inventory = nullptr);
        void Start();
        bool CheckReady();
        IPacketDispatcher* GetPacketDispatcher();
        IPingPacketWriter* GetPingPacketWriter();
        IMessageQueue* GetMessageQueue();
        void StopProducers();
        void FinishShutdown();
    };
}
