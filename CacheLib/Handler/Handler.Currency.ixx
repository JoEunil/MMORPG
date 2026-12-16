module;

#include <cstdint>

export module Cache.Handler.Currency;
import Cache.Message.ResponseSender;
import Cache.Storage.Currency;
import Core.Cache.Message.Types;
import Core.LoggerGlobal;

export namespace Cache {

    class CurrencyHandler {
        CacheResponseSender& responses;
        CacheStorageCurrency& cache_currency;

    public:
        CurrencyHandler(CacheResponseSender& sender, CacheStorageCurrency& currency)
            : responses(sender), cache_currency(currency) {
        }
        void Request(uint64_t sessionID, Core::MsgCurrencyReqBody request);
        void Deposit(uint64_t sessionID, Core::MsgCurrencyDepositBody request);
    };
}
