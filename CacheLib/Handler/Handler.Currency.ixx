module;

#include <cstdint>

export module Cache.Handler.Currency;
import Cache.Initializer;
import Cache.Message.ResponseSender;
import Cache.Storage.Currency;
import Core.Cache.Message.Types;
import Core.LoggerGlobal;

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
