module;
#include <memory>

module Core.Initializer;

import Core.Cache.CacheCommandSender;
import Core.Response.ServerResponseWorker;
import Core.Cache.InMemoryQueue;
import Core.Cache.MessagePool;
import Core.Cache.CacheResponseHandler;
import Core.Cache.MessageWriter;
import Core.World.ZoneState;
import Core.Packet.PacketWriter;
import Core.World.Session.SessionManager;
import Core.World.Snapshot.BroadcastThreadPool;
import Core.World.Runtime.ZoneEventRouter;
import Core.World.Runtime.ZoneHandler;
import Core.World.Runtime.ZoneEventHandler;
import Core.NonSimulation.NonSimulationDispatcher;
import Core.NonSimulation.SessionLifecycleHandler;
import Core.NonSimulation.WorldEntryHandler;
import Core.NonSimulation.BazaarRequestHandler;
import Core.NonSimulation.ZoneRequestHandler;
import Core.NonSimulation.PlayerDataRequestHandler;
import Core.NonSimulation.ChatRequestHandler;
import Core.NonSimulation.NonSimulationThreadPool;
import Core.Packet.PacketDispatcher;
import Core.World.Session.LobbyZone;
import Core.NonSimulation.ChatThreadPool;
import Core.CorePerfCollector;
import Core.World.Character.CharacterState;

namespace Core {
    struct Initializer::Components {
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
    };

    Initializer::Initializer() : m(std::make_unique<Components>()) {
    }

    Initializer::~Initializer() {
        StopProducers();
        FinishShutdown();
    }

    void Initializer::Initialize() {
    }

    void Initializer::InjectDependencies1(INetworkSender* networkSender, IPacketPoolManager* packetPoolManager) {
        auto& c = *m;
        c.perfCollector.Initialize();
        c.broadcastPool.Initialize(networkSender, c.zoneEventRouter, &c.perfCollector, &c.writer);
        c.lobbyZone.Initialize(&c.sessionManager);
        c.nonSimulationThreadPool.Initialize(&c.nonSimulationDispatcher);
        c.writer.Initialize(packetPoolManager);
        c.responses.Initialize(*networkSender, c.zoneEventRouter);
        c.cacheResponseHandler.Initialize(c.responses, c.writer, &c.lobbyZone, &c.sessionManager, c.zoneEventRouter);
        c.recvMQ.Initialize(&c.cacheResponseHandler, &c.msgPool);
        c.chat.Initialize(networkSender, &c.writer, &c.perfCollector);
    }

    void Initializer::InjectDependencies2(INetworkSender* networkSender, ISessionAuth* session, IMessageQueue* sendMQ, IProfileCache* profileCache, IInventoryOperations* inventory) {
        auto& c = *m;
        c.cacheCommandSender.Initialize(sendMQ, &c.messageWriter, &c.msgPool);
        c.zoneEventRouter.Initialize(c.zoneHandler, c.perfCollector, c.nonSimulationThreadPool);
        c.sessionManager.Initialize(c.chat);
        c.packetDispatcher.Initialize(c.nonSimulationThreadPool, c.zoneEventRouter, c.sessionManager);
        ZoneState::Initialize(&c.broadcastPool, &c.writer, c.sessionManager, c.sessionManager, &c.perfCollector, c.cacheCommandSender, c.responses, inventory);
        c.zoneEventHandler.Initialize(c.sessionManager, c.lobbyZone, c.zoneEventRouter, c.zoneEventRouter, c.cacheCommandSender, c.responses, c.writer);
        c.zoneHandler.Initialize(&c.sessionManager, c.responses, c.writer, c.zoneEventRouter, c.zoneEventRouter, c.zoneEventHandler);
        c.sessionLifecycleHandler.Initialize(c.sessionManager, c.lobbyZone, c.zoneEventRouter, c.cacheCommandSender, c.responses, c.writer);
        c.worldEntryHandler.Initialize(&c.responses, &c.writer, session, &c.cacheCommandSender, &c.sessionManager);
        c.bazaarHandler.Initialize(&c.responses, &c.writer, &c.cacheCommandSender, &c.sessionManager);
        c.zoneRequestHandler.Initialize(&c.responses, &c.writer, &c.sessionManager, &c.lobbyZone, &c.zoneEventRouter, &c.zoneEventRouter);
        c.playerDataHandler.Initialize(&c.responses, &c.writer, &c.cacheCommandSender, &c.sessionManager, profileCache);
        c.chatRequestsHandler.Initialize(&c.sessionManager, &c.chat);
        c.nonSimulationDispatcher.Initialize(c.worldEntryHandler, c.bazaarHandler, c.zoneRequestHandler, c.playerDataHandler, c.chatRequestsHandler, c.sessionLifecycleHandler);
    }

    void Initializer::Start() {
        auto& c = *m;
        c.responses.Start();
        c.recvMQ.Start();
        c.nonSimulationThreadPool.Start();
        c.broadcastPool.Start();
        c.chat.Start();
        c.perfCollector.Start();
        c.zoneEventRouter.Start();
    }

    bool Initializer::CheckReady() {
        auto& c = *m;
        if (!c.writer.IsReady()
            or !c.msgPool.IsReady()
            or !c.responses.IsReady()
            or !c.cacheResponseHandler.IsReady()
            or !c.recvMQ.IsReady()
            or !c.zoneEventHandler.IsReady()
            or !c.zoneHandler.IsReady()
            or !c.sessionLifecycleHandler.IsReady()
            or !c.worldEntryHandler.IsReady()
            or !c.bazaarHandler.IsReady()
            or !c.zoneRequestHandler.IsReady()
            or !c.playerDataHandler.IsReady()
            or !c.chatRequestsHandler.IsReady()
            or !c.nonSimulationDispatcher.IsReady()
            or !c.nonSimulationThreadPool.IsReady()
            or !ZoneState::IsReady()
            or !c.broadcastPool.IsReady()
            or !c.zoneEventRouter.IsReady()
            or !c.packetDispatcher.IsReady()
            or !c.lobbyZone.IsReady()
            or !c.cacheCommandSender.IsReady()
            or !c.sessionManager.IsReady()
            or !c.chat.IsReady()
            or !c.perfCollector.IsReady()) {
            return false;
        }
        return true;
    }

    IPacketDispatcher* Initializer::GetPacketDispatcher() {
        return static_cast<IPacketDispatcher*>(&m->packetDispatcher);
    }

    IPingPacketWriter* Initializer::GetPingPacketWriter() {
        return &m->writer;
    }

    IMessageQueue* Initializer::GetMessageQueue() {
        return static_cast<IMessageQueue*>(&m->recvMQ);
    }

    void Initializer::StopProducers() {
        auto& c = *m;
        c.nonSimulationThreadPool.Stop();
        c.zoneEventRouter.Stop();
        c.broadcastPool.Stop();
        c.chat.Stop();
        c.perfCollector.Stop();
    }

    void Initializer::FinishShutdown() {
        auto& c = *m;
        c.recvMQ.Stop();
        c.responses.Stop();
        CharacterState character;
        while (c.lobbyZone.TakeCharacter(character))
            c.cacheCommandSender.EnqueueCharacterStateUpdate(character.sessionID, character);
        for (const auto& transfer : c.sessionManager.Shutdown())
            c.cacheCommandSender.EnqueueCharacterStateUpdate(transfer->character.sessionID, transfer->character);
    }
}
