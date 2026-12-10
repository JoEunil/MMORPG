module;

#include <cstdint>

module Cache.Initializer;
import <chrono>;
import <memory>;
import <string>;
import <utility>;

import Cache.Persistence.Dispatcher;
import Cache.Persistence.Flush;
import Cache.DB.Config;
import Cache.DB.Worker;
import Cache.Storage;
import Cache.Storage.Inventory;
import Cache.Storage.Currency;
import Cache.Profile;
import Cache.Message.Queue;
import Cache.Message.Dispatcher;
import Cache.Message.ResponseSender;
import Cache.Bazaar.Registration;
import Cache.Handler.Bazaar;
import Cache.Handler.Currency;
import Cache.Handler.Diamond;
import Cache.Handler.Inventory;
import Cache.Handler.Character;
import Cache.Persistence.WAL;

namespace Cache {
    struct Initializer::Components {
        CacheFlush flush;
        FlushDispatcher dispatcher;
        CacheStorageInventory cache_inventory;
        CacheStorageCurrency cache_currency;
        ProfileCache cache_profile;
        CacheResponseSender responses;
        BazaarHandler bazaarHandler;
        CurrencyHandler currencyHandler;
        DiamondHandler diamondHandler;
        InventoryHandler inventoryHandler;
        CharacterHandler characterHandler;
        MessageDispatcher messageDispatcher;
        InMemoryQueue recvMQ;
        DBConnectionPool<DBConnectionGame> connectionPoolGame;
        DBConnectionPool<DBConnectionBazaar> connectionPoolBazaar;
        DBWorker<DBConnectionGame> dbWorkerGame;
        DBWorker<DBConnectionBazaar> dbWorkerBazaar;
        BazaarRegistration bazaarRegistration;
        WALManager walManager;

        Components(std::chrono::milliseconds walFsyncInterval, std::string walPrefix)
            : walManager(walFsyncInterval, std::move(walPrefix)) {
        }
    };

    Initializer::Initializer(std::chrono::milliseconds walFsyncInterval, std::string walPrefix)
        : m(std::make_unique<Components>(walFsyncInterval, std::move(walPrefix))) {
    }

    Initializer::~Initializer() {
        Shutdown();
    }

    void Initializer::Initialize(Core::ICachedClock* clock) {
        auto& c = *m;
        c.connectionPoolGame.Initialize();
        c.connectionPoolBazaar.Initialize();
        c.dbWorkerGame.Initialize(&c.connectionPoolGame, GAME_DB_WORKER_THREADPOOL_SIZE);
        c.dbWorkerBazaar.Initialize(&c.connectionPoolBazaar, BAZAAR_DB_WORKER_THREADPOOL_SIZE);
        c.cache_inventory.Initialize(&c.dbWorkerGame, clock);
        c.cache_currency.Initialize(&c.dbWorkerGame, clock);
        c.cache_profile.Initialize(&c.dbWorkerGame);
        c.bazaarRegistration.Initialize(&c.cache_inventory, &c.cache_currency, &c.dbWorkerBazaar);

        c.flush.Initialize(&c.connectionPoolGame, &c.connectionPoolBazaar, &c.cache_inventory, &c.cache_currency);
        c.flush.SetInvFlushedFn([&c](uint64_t characterID, uint64_t flushedLsn) {
            c.walManager.OnInventoryFlushed(characterID, flushedLsn);
            });
        c.dispatcher.Initialize(&c.flush, &c.cache_inventory, &c.cache_currency, clock);
        c.walManager.Initialize(&c.cache_inventory, &c.connectionPoolGame);
    }

    void Initializer::InjectDependencies(Core::IMessageQueue* sendMQ, Core::IMessagePool& messagePool,
        const Core::ICacheResponseWriter& responseWriter, Core::IDurableLog* durableLogger)
    {
        auto& c = *m;
        c.responses.Initialize(sendMQ, &responseWriter, &messagePool);
        c.bazaarHandler.Initialize(&c.responses, &c.dbWorkerBazaar, &c.cache_inventory, &c.bazaarRegistration);
        c.currencyHandler.Initialize(&c.responses, &c.cache_currency);
        c.diamondHandler.Initialize(&c.responses, &c.dbWorkerBazaar);
        c.inventoryHandler.Initialize(&c.responses, &c.cache_inventory);
        c.characterHandler.Initialize(&c.responses, &c.dbWorkerGame, &c.cache_inventory, &c.cache_profile);
        c.messageDispatcher.Initialize(&c.bazaarHandler, &c.currencyHandler, &c.diamondHandler, &c.inventoryHandler, &c.characterHandler);
        c.recvMQ.Initialize(&c.messageDispatcher, &messagePool, durableLogger);
    }

    void Initializer::Start() {
        auto& c = *m;
        c.dbWorkerGame.Start();
        c.dbWorkerBazaar.Start();
        c.flush.Start();
        c.walManager.Start();
        c.dispatcher.Start();
        c.recvMQ.Start();
    }

    bool Initializer::CheckReady() {
        auto& c = *m;
        if (!c.dispatcher.IsReady()
            or !c.flush.IsReady()
            or !c.recvMQ.IsReady()
            or !c.cache_inventory.IsReady()
            or !c.cache_currency.IsReady()
            or !c.cache_profile.IsReady()
            or !c.bazaarRegistration.IsReady()
            or !c.responses.IsReady()
            or !c.bazaarHandler.IsReady()
            or !c.currencyHandler.IsReady()
            or !c.diamondHandler.IsReady()
            or !c.inventoryHandler.IsReady()
            or !c.characterHandler.IsReady()
            or !c.messageDispatcher.IsReady()
            or !c.dbWorkerGame.IsReady()
            or !c.dbWorkerBazaar.IsReady()
            or !c.walManager.IsReady()) {
            return false;
        }
        return true;
    }

    void Initializer::Shutdown() {
        auto& c = *m;
        c.recvMQ.Stop();
        c.dbWorkerBazaar.Stop();
        c.dbWorkerGame.Stop();
        // DB callbacks can mutate inventory/currency (e.g. registration rollback).
        // Finish them before taking the final dirty snapshots.
        c.dispatcher.Stop();
        c.flush.Stop();
        c.walManager.Stop();
    }

    Core::IMessageQueue* Initializer::GetMessageQueue() {
        return static_cast<Core::IMessageQueue*>(&m->recvMQ);
    }

    Core::IInventoryOperations* Initializer::GetInventoryOperations() {
        return &m->cache_inventory;
    }

    Core::IProfileCache* Initializer::GetProfileCache() {
        return static_cast<Core::IProfileCache*>(&m->cache_profile);
    }
}
