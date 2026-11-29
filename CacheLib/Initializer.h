#pragma once

#include "Persistence/FlushDispatcher.h"
#include "Persistence/CacheFlush.h"
#include "Config.h"
#include <CoreLib/Interface/IMessagePool.h>
#include <CoreLib/Interface/ICacheResponseWriter.h>
#include <CoreLib/Interface/IDurableLog.h>
#include "DB/DBConfig.h"
#include "DB/DBConnectionPool.h"
#include "Storage/CacheStorage.h"
#include "Storage/CacheStorageInventory.h"
#include "Storage/CacheStorageCurrency.h"
#include "Storage/ProfileCache.h"
#include "Message/InMemoryQueue.h"
#include "Message/MessageDispatcher.h"
#include "Message/CacheResponseSender.h"
#include "Bazaar/BazaarRegistration.h"
#include "Message/BazaarHandler.h"
#include "Message/CurrencyHandler.h"
#include "Message/DiamondHandler.h"
#include "Message/InventoryHandler.h"
#include "Message/CharacterHandler.h"
#include "DB/DBWorker.h"
#include "Persistence/WALManager.h"

#include <CoreLib/Interface/IMessageQueue.h>
#include <CoreLib/Interface/ICachedClock.h>
#include <CoreLib/LoggerGlobal.h>

class ProfileCacheTest;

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

        // 테스트에서 Load/Unload/Rename까지 직접 두드리기 위한 concrete getter. friend으로만 접근.
        ProfileCache* GetProfileCacheImpl() {
            return &cache_profile;
        }
        friend class ::ProfileCacheTest;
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
