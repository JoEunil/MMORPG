module;

module Core.Initializer;
import <memory>;

import Core.Data;
import Core.Cache.CommandSender;
import Core.Response.Worker;
import Core.Cache.Queue;
import Core.Cache.Message.Pool;
import Core.Cache.ResponseHandler;
import Core.Cache.Message.Writer;
import Core.World.ZoneState;
import Core.Packet.Writer;
import Core.World.Session.Manager;
import Core.World.Snapshot.BroadcastThreadPool;
import Core.World.Runtime.EventRouter;
import Core.World.Runtime.Handler;
import Core.World.Runtime.EventHandler;
import Core.NonSimulation.Dispatcher;
import Core.NonSimulation.Handler.SessionLifecycle;
import Core.NonSimulation.Handler.WorldEntry;
import Core.NonSimulation.Handler.Bazaar;
import Core.NonSimulation.Handler.Zone;
import Core.NonSimulation.Handler.PlayerData;
import Core.NonSimulation.Handler.Chat;
import Core.NonSimulation.ThreadPool;
import Core.Packet.Dispatcher;
import Core.World.Session.LobbyZone;
import Core.Chat;
import Core.PerfCollector;
import Core.World.Character.State;

namespace Core {
    // 제약: 선언 순서대로 생성하고 역순으로 소멸한다. 메시지 풀과 인터페이스로 전달하는 멤버는 받는 멤버보다 먼저 선언한다.
    //       broadcastPool, responses, zoneHandler, nonSimulationDispatcher는 자신을 받는 멤버보다 늦게 생성된다.
    //       생성 전 객체를 인터페이스 참조로 바꾸면 정의되지 않은 동작이므로, 받는 쪽은 구현 타입의 참조로 저장한다.
    struct Initializer::Components {
        CoreMessagePool msgPool;
        PacketWriter writer;
        MessageWriter messageWriter;
        CacheCommandSender cacheCommandSender;
        CorePerfCollector perfCollector;
        ChatThreadPool chat;
        SessionManager sessionManager;
        LobbyZone lobbyZone;
        NonSimulationThreadPool nonSimulationThreadPool;
        ZoneStateDependencies zoneDependencies;
        ZoneEventRouter zoneEventRouter;
        BroadcastThreadPool broadcastPool;
        ServerResponseWorker responses;
        ZoneEventHandler zoneEventHandler;
        ZoneHandler zoneHandler;
        SessionLifecycleHandler sessionLifecycleHandler;
        WorldEntryHandler worldEntryHandler;
        BazaarRequestHandler bazaarHandler;
        ZoneRequestHandler zoneRequestHandler;
        PlayerDataRequestHandler playerDataHandler;
        ChatRequestHandler chatRequestsHandler;
        NonSimulationDispatcher nonSimulationDispatcher;
        PacketDispatcher packetDispatcher;
        CacheResponseHandler cacheResponseHandler;
        InMemoryQueue recvMQ;

        Components(INetworkSender& networkSender, IPacketPoolManager& packetPoolManager, ISessionAuth& auth,
            IMessageQueue& sendMQ, const Data::GameData& data, IProfileCache* profileCache, IInventoryOperations* inventory)
            : writer(packetPoolManager, data.hunting)
            , cacheCommandSender(sendMQ, messageWriter)
            , chat(networkSender, writer, perfCollector)
            , sessionManager(chat)
            , lobbyZone(sessionManager)
            , nonSimulationThreadPool(nonSimulationDispatcher)
            , zoneDependencies{
                .broadcast = broadcastPool,
                .writer = writer,
                .cheatReporter = sessionManager,
                .sessionTransfers = sessionManager,
                .perfCollector = perfCollector,
                .cacheCommands = cacheCommandSender,
                .responses = responses,
                .inventory = inventory,
                .data = data
            }
            , zoneEventRouter(zoneDependencies, zoneHandler, nonSimulationThreadPool)
            , broadcastPool(networkSender, zoneEventRouter, perfCollector, writer)
            , responses(networkSender, zoneEventRouter)
            , zoneEventHandler(sessionManager, lobbyZone, zoneEventRouter, zoneEventRouter, cacheCommandSender, responses, writer)
            , zoneHandler(sessionManager, responses, writer, zoneEventRouter, zoneEventHandler)
            , sessionLifecycleHandler(sessionManager, lobbyZone, zoneEventRouter, cacheCommandSender, responses, writer)
            , worldEntryHandler(responses, writer, auth, cacheCommandSender, sessionManager)
            , bazaarHandler(responses, writer, cacheCommandSender, sessionManager)
            , zoneRequestHandler(responses, writer, sessionManager, lobbyZone, zoneEventRouter, zoneEventRouter)
            , playerDataHandler(responses, writer, cacheCommandSender, sessionManager, profileCache)
            , chatRequestsHandler(sessionManager, chat)
            , nonSimulationDispatcher(worldEntryHandler, bazaarHandler, zoneRequestHandler, playerDataHandler, chatRequestsHandler, sessionLifecycleHandler)
            , packetDispatcher(nonSimulationThreadPool, zoneEventRouter, sessionManager)
            , cacheResponseHandler(responses, writer, lobbyZone, sessionManager, zoneEventRouter)
            , recvMQ(cacheResponseHandler, msgPool) {}
    };

    Initializer::Initializer(INetworkSender& networkSender, IPacketPoolManager& packetPoolManager, ISessionAuth& auth,
        IMessageQueue& sendMQ, const Data::GameData& data, IProfileCache* profileCache, IInventoryOperations* inventory)
        : m(std::make_unique<Components>(networkSender, packetPoolManager, auth, sendMQ, data, profileCache, inventory)) {}

    Initializer::~Initializer() {
        StopProducers();
        FinishShutdown();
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

    IPacketDispatcher* Initializer::GetPacketDispatcher() {
        return &m->packetDispatcher;
    }

    IPingPacketWriter* Initializer::GetPingPacketWriter() {
        return &m->writer;
    }

    IMessageQueue* Initializer::GetMessageQueue() {
        return &m->recvMQ;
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
