module;

#include <cstdint>

export module Cache.CurrencyHandler;
import Cache.Initializer.Declaration;
import Cache.ResponseSender;
import Cache.Storage.Currency;
export import Core.Cache.MessageTypes;
export import Core.LoggerGlobal;

export namespace Cache {

    class CurrencyHandler {
        CacheResponseSender* responses = nullptr;
        CacheStorageCurrency* cache_currency = nullptr;

        void Initialize(CacheResponseSender* sender, CacheStorageCurrency* dependency) {
            responses = sender;
            cache_currency = dependency;
        }
        bool IsReady() const {
            if (!responses || !cache_currency) {
                Core::sysLogger->LogError("CurrencyHandler", "dependencies not initialized", {{"func", __func__}});
                return false;
            }
            return true;
        }
        friend class Initializer;
    public:
        void Request(uint64_t sessionID, Core::MsgCurrencyReqBody request);
        void Deposit(uint64_t sessionID, Core::MsgCurrencyDepositBody request);
    };
}
