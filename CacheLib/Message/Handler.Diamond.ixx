export module Cache.Handler.Diamond;
import Cache.Initializer;
import Cache.Message.ResponseSender;
import Cache.DB.Config;
import Cache.DB.Worker;
import Core.Cache.Message.Types;
import Core.LoggerGlobal;

export namespace Cache {

    class DiamondHandler {
        CacheResponseSender* responses = nullptr;
        DBWorker<DBConnectionBazaar>* dbWorkerBazaar = nullptr;

        void Initialize(CacheResponseSender* sender, DBWorker<DBConnectionBazaar>* dependency) {
            responses = sender;
            dbWorkerBazaar = dependency;
        }
        bool IsReady() const {
            if (!responses || !dbWorkerBazaar) {
                Core::sysLogger->LogError("DiamondHandler", "dependencies not initialized", {{"func", __func__}});
                return false;
            }
            return true;
        }
        friend class Initializer;
    public:
        void Request(uint64_t sessionID, Core::MsgDiamondReqBody request);
        void Deposit(uint64_t sessionID, Core::MsgDiamondDepositBody request);
    };
}
