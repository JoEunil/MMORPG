module;
#include <memory>

export module Core.Initializer;

export import Core.Interface.INetworkSender;
export import Core.Interface.IPacketPoolManager;
export import Core.Interface.ISessionAuth;
export import Core.Interface.IMessageQueue;
export import Core.Interface.IProfileCache;
export import Core.Interface.IInventoryOperations;
export import Core.Interface.IPacketDispatcher;
export import Core.Interface.IPingPacketWriter;
export import Core.LoggerGlobal;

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
