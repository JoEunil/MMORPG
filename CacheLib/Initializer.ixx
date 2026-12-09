module;

#include <chrono>
#include <string>
#include <utility>

export module Cache.Initializer;
import Cache.Initializer.Declaration;
import Cache.Persistence.Dispatcher;
import Cache.Persistence.Flush;
import Cache.Config;
import Cache.DB.Config;
import Cache.DB.Worker;
import Cache.Storage;
import Cache.Storage.Inventory;
import Cache.Storage.Currency;
import Cache.ProfileCache;
import Cache.InMemoryQueue;
import Cache.MessageDispatcher;
import Cache.ResponseSender;
import Cache.Bazaar.Registration;
import Cache.Bazaar.Handler;
import Cache.CurrencyHandler;
import Cache.DiamondHandler;
import Cache.InventoryHandler;
import Cache.CharacterHandler;
import Cache.WALManager;
export import Core.Interface.IMessagePool;
export import Core.Interface.ICacheResponseWriter;
export import Core.Interface.IDurableLog;
export import Core.Interface.IMessageQueue;
export import Core.Interface.ICachedClock;
export import Core.LoggerGlobal;

// Keep the definition attached to the same module as its shared declaration.
export extern "C++" {
namespace Cache {
	class Initializer {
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
    public:
		explicit Initializer(std::chrono::milliseconds walFsyncInterval = DEFAULT_WAL_FSYNC_INTERVAL,
            std::string walPrefix = "redo")
			: walManager(walFsyncInterval, std::move(walPrefix)) {
		}

        ~Initializer() {
            Shutdown();
        }
        void Initialize(Core::ICachedClock* clock) {
            connectionPoolGame.Initialize();
            connectionPoolBazaar.Initialize();
            dbWorkerGame.Initialize(&connectionPoolGame, GAME_DB_WORKER_THREADPOOL_SIZE);
            dbWorkerBazaar.Initialize(&connectionPoolBazaar, BAZAAR_DB_WORKER_THREADPOOL_SIZE);
            cache_inventory.Initialize(&dbWorkerGame, clock);
            cache_currency.Initialize(&dbWorkerGame, clock);
            cache_profile.Initialize(&dbWorkerGame);
            bazaarRegistration.Initialize(&cache_inventory, &cache_currency, &dbWorkerBazaar);

            flush.Initialize(&connectionPoolGame, &connectionPoolBazaar, &cache_inventory, &cache_currency);
            flush.SetInvFlushedFn([this](uint64_t characterID, uint64_t flushedLsn) {
                walManager.OnInventoryFlushed(characterID, flushedLsn);
                });
            dispatcher.Initialize(&flush, &cache_inventory, &cache_currency, clock);
            walManager.Initialize(&cache_inventory, &connectionPoolGame);

        }

        void InjectDependencies(Core::IMessageQueue* sendMQ, Core::IMessagePool& messagePool,
            const Core::ICacheResponseWriter& responseWriter, Core::IDurableLog* durableLogger = nullptr)
        {
            responses.Initialize(sendMQ, &responseWriter, &messagePool);
            bazaarHandler.Initialize(&responses, &dbWorkerBazaar, &cache_inventory, &bazaarRegistration);
            currencyHandler.Initialize(&responses, &cache_currency);
            diamondHandler.Initialize(&responses, &dbWorkerBazaar);
            inventoryHandler.Initialize(&responses, &cache_inventory);
            characterHandler.Initialize(&responses, &dbWorkerGame, &cache_inventory, &cache_profile);
            messageDispatcher.Initialize(&bazaarHandler, &currencyHandler, &diamondHandler, &inventoryHandler, &characterHandler);
            recvMQ.Initialize(&messageDispatcher, &messagePool, durableLogger);
        }

        void Start() {
            dbWorkerGame.Start();
            dbWorkerBazaar.Start();
            flush.Start();
            walManager.Start();
            dispatcher.Start();
            recvMQ.Start();
        }

        bool CheckReady() {
            if (!dispatcher.IsReady()
                or !flush.IsReady()
                or !recvMQ.IsReady()
                or !cache_inventory.IsReady()
                or !cache_currency.IsReady()
                or !cache_profile.IsReady()
                or !bazaarRegistration.IsReady()
                or !responses.IsReady()
                or !bazaarHandler.IsReady()
                or !currencyHandler.IsReady()
                or !diamondHandler.IsReady()
                or !inventoryHandler.IsReady()
                or !characterHandler.IsReady()
                or !messageDispatcher.IsReady()
                or !dbWorkerGame.IsReady()
                or !dbWorkerBazaar.IsReady()
                or !walManager.IsReady()) {
                return false;
            }
            return true;
        }
        void Shutdown() {
            recvMQ.Stop();
            dbWorkerBazaar.Stop();
            dbWorkerGame.Stop();
            // DB callbacks can mutate inventory/currency (e.g. registration rollback).
            // Finish them before taking the final dirty snapshots.
            dispatcher.Stop();
            flush.Stop();
            walManager.Stop();
        }
        Core::IMessageQueue* GetMessageQueue() {
            return static_cast<Core::IMessageQueue*>(&recvMQ);
        }
        Core::IInventoryOperations* GetInventoryOperations() { return &cache_inventory; }
        Core::IProfileCache* GetProfileCache() {
            return static_cast<Core::IProfileCache*>(&cache_profile);
        }
	};
}
}
