module;

#include <cstdint>

export module Cache.Handler.Diamond;
import Cache.Message.ResponseSender;
import Cache.DB.Config;
import Cache.DB.Connection;
import Cache.DB.IWorker;
import Core.Cache.Message.Types;
import Core.LoggerGlobal;

export namespace Cache {
    class DiamondHandler {
        CacheResponseSender& responses;
        IDBWorker<DBConnectionBazaar>& dbWorkerBazaar;

    public:
        DiamondHandler(CacheResponseSender& sender, IDBWorker<DBConnectionBazaar>& worker)
            : responses(sender), dbWorkerBazaar(worker) {
        }
        void Request(uint64_t sessionID, Core::MsgDiamondReqBody request);
        void Deposit(uint64_t sessionID, Core::MsgDiamondDepositBody request);
    };
}
