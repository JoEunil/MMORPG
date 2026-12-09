module;
#include <memory>

export module Core.Initializer;
import Core.Initializer.Declaration;

export import Core.Cache.CacheCommandSender;
export import Core.Response.ServerResponseWorker;
export import Core.Cache.InMemoryQueue;
export import Core.Cache.MessagePool;
export import Core.Cache.CacheResponseHandler;
export import Core.Cache.MessageWriter;
export import Core.World.ZoneState;
export import Core.Packet.PacketWriter;
export import Core.Interface.INetworkSender;
export import Core.Interface.IMessageQueue;
export import Core.World.Session.SessionManager;
export import Core.World.Snapshot.BroadcastThreadPool;
export import Core.World.Runtime.ZoneEventRouter;
export import Core.World.Runtime.ZoneHandler;
export import Core.World.Runtime.ZoneEventHandler;
export import Core.NonSimulation.NonSimulationDispatcher;
export import Core.NonSimulation.SessionLifecycleHandler;
export import Core.NonSimulation.WorldEntryHandler;
export import Core.NonSimulation.BazaarRequestHandler;
export import Core.NonSimulation.ZoneRequestHandler;
export import Core.NonSimulation.PlayerDataRequestHandler;
export import Core.NonSimulation.ChatRequestHandler;
export import Core.NonSimulation.NonSimulationThreadPool;
export import Core.Packet.PacketDispatcher;
export import Core.World.Session.LobbyZone;
export import Core.Interface.IPingPacketWriter;
export import Core.NonSimulation.ChatThreadPool;
export import Core.Interface.IProfileCache;
export import Core.Interface.IInventoryOperations;
export import Core.Cache.DurableLogger;
export import Core.CorePerfCollector;
export import Core.LoggerGlobal;

export namespace Core {
    // Keep the definition attached to the same module as its shared declaration.
    extern "C++" class Initializer {
        CoreMessagePool msgPool;
        InMemoryQueue recvMQ;
        CacheResponseHandler cacheResponseHandler;
        PacketWriter writer;
        MessageWriter messageWriter;
        CacheCommandSender cacheCommandSender;
        ZoneEventHandler zoneEventHandler;
        ZoneHandler zoneHandler;
        ZoneEventRouter zoneEventRouter;
        ChatThreadPool chat;
        SessionManager sessionManager;
        BroadcastThreadPool broadcastPool;
        ServerResponseWorker responses;
        SessionLifecycleHandler sessionLifecycleHandler;
        WorldEntryHandler worldEntryHandler;
        BazaarRequestHandler bazaarHandler;
        ZoneRequestHandler zoneRequestHandler;
        PlayerDataRequestHandler playerDataHandler;
        ChatRequestHandler chatRequestsHandler;
        NonSimulationDispatcher nonSimulationDispatcher;
        NonSimulationThreadPool nonSimulationThreadPool;
        PacketDispatcher packetDispatcher;
        LobbyZone lobbyZone;
        CorePerfCollector perfCollector;

    public:
        void Initialize() {
        }
        ~Initializer() {
            StopProducers();
            FinishShutdown();
        }
        
        void InjectDependencies1(INetworkSender* networkSender, IPacketPoolManager* packetPoolManager) {
            perfCollector.Initialize();
            broadcastPool.Initialize(networkSender, zoneEventRouter, &perfCollector, &writer);
            lobbyZone.Initialize(& sessionManager);
            nonSimulationThreadPool.Initialize(&nonSimulationDispatcher);
            writer.Initialize(packetPoolManager);
            responses.Initialize(*networkSender, zoneEventRouter);
            cacheResponseHandler.Initialize(responses, writer, &lobbyZone, &sessionManager, zoneEventRouter);
            recvMQ.Initialize(&cacheResponseHandler, &msgPool);
            chat.Initialize(networkSender, &writer, &perfCollector);
        }
        
        void InjectDependencies2(INetworkSender* networkSender, ISessionAuth* session, IMessageQueue* sendMQ, IProfileCache* profileCache, IInventoryOperations* inventory = nullptr) {
            cacheCommandSender.Initialize(sendMQ, &messageWriter, &msgPool);
            zoneEventRouter.Initialize(zoneHandler, perfCollector, nonSimulationThreadPool);
            sessionManager.Initialize(chat);
            packetDispatcher.Initialize(nonSimulationThreadPool, zoneEventRouter, sessionManager);
            ZoneState::Initialize(&broadcastPool, &writer, sessionManager, sessionManager, &perfCollector, cacheCommandSender, responses, inventory);
            zoneEventHandler.Initialize(sessionManager, lobbyZone, zoneEventRouter, zoneEventRouter, cacheCommandSender, responses, writer);
            zoneHandler.Initialize(&sessionManager, responses, writer, zoneEventRouter, zoneEventRouter, zoneEventHandler);
            sessionLifecycleHandler.Initialize(sessionManager, lobbyZone, zoneEventRouter, cacheCommandSender, responses, writer);
            worldEntryHandler.Initialize(&responses, &writer, session, &cacheCommandSender, &sessionManager);
            bazaarHandler.Initialize(&responses, &writer, &cacheCommandSender, &sessionManager);
            zoneRequestHandler.Initialize(&responses, &writer, &sessionManager, &lobbyZone, &zoneEventRouter, &zoneEventRouter);
            playerDataHandler.Initialize(&responses, &writer, &cacheCommandSender, &sessionManager, profileCache);
            chatRequestsHandler.Initialize(&sessionManager, &chat);
            nonSimulationDispatcher.Initialize(worldEntryHandler, bazaarHandler, zoneRequestHandler, playerDataHandler, chatRequestsHandler, sessionLifecycleHandler);
        }

        void Start() {
            responses.Start();
            recvMQ.Start();
            nonSimulationThreadPool.Start();
            broadcastPool.Start();
            chat.Start();
            perfCollector.Start();
            zoneEventRouter.Start();
        }

        bool CheckReady() {
            if (!writer.IsReady()
                or !msgPool.IsReady()
                or !responses.IsReady()
                or !cacheResponseHandler.IsReady()
                or !recvMQ.IsReady()
                or !zoneEventHandler.IsReady()
                or !zoneHandler.IsReady()
                or !sessionLifecycleHandler.IsReady()
                or !worldEntryHandler.IsReady()
                or !bazaarHandler.IsReady()
                or !zoneRequestHandler.IsReady()
                or !playerDataHandler.IsReady()
                or !chatRequestsHandler.IsReady()
                or !nonSimulationDispatcher.IsReady()
                or !nonSimulationThreadPool.IsReady()
                or !ZoneState::IsReady()
                or !broadcastPool.IsReady()
                or !zoneEventRouter.IsReady()
                or !packetDispatcher.IsReady()
                or !lobbyZone.IsReady()
                or !cacheCommandSender.IsReady()
                or !sessionManager.IsReady()
                or !chat.IsReady()
                or !perfCollector.IsReady()) {
                return false;
            }
            return true;
        }

        IPacketDispatcher* GetPacketDispatcher() {
            return static_cast<IPacketDispatcher*>(&packetDispatcher);
        }

        IPingPacketWriter* GetPingPacketWriter() {
            return &writer;
        }

        IMessageQueue* GetMessageQueue() {
            return static_cast<IMessageQueue*>(&recvMQ);
        }

        void StopProducers() {
            nonSimulationThreadPool.Stop();
            zoneEventRouter.Stop();
            broadcastPool.Stop();
            chat.Stop();
            perfCollector.Stop();
        }
        void FinishShutdown() {
            recvMQ.Stop();
            responses.Stop();
            CharacterState character;
            while (lobbyZone.TakeCharacter(character))
                cacheCommandSender.EnqueueCharacterStateUpdate(character.sessionID, character);
            for (const auto& transfer : sessionManager.Shutdown())
                cacheCommandSender.EnqueueCharacterStateUpdate(transfer->character.sessionID, transfer->character);
        }
    };
}
