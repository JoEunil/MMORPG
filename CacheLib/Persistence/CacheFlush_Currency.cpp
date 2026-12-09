module;

#include <any>
#include <utility>
#include <vector>

module Cache.Persistence.Flush;
import Cache.Storage;
import Cache.Config;
import Cache.Persistence.FlushCommand;
import Cache.Storage.Inventory;
import Cache.Storage.Currency;
import Cache.DB.Worker;
import Cache.DB.Config;
import Cache.DB.Queries;
import Cache.DB.StatementId;
import Cache.DB.IResultReader;
import Core.LoggerGlobal;

namespace Cache {
    void CacheFlush::FlushCurrency(FlushCommand* command) {
        const CurrencyKey key{ std::any_cast<uint64_t>(command->params[1]) };
        const auto shardIndex = static_cast<uint16_t>(key.characterID & SHARD_SIZE_MASK);
        auto& gold = std::any_cast<uint64_t&>(command->params[0]);
        if (!TryWriteStorage(*command, *cache_currency, key, shardIndex, gold))
            return;

        cache_currency->WriteDone(shardIndex, key, command->generation);
    }
}
