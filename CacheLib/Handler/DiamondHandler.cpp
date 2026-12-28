module;

#include <cstdint>

module Cache.Handler.Diamond;
import Cache.Message.ResponseSender;
import Cache.DB.Connection;
import Cache.DB.IWorker;
import Cache.DB.StatementId;

namespace Cache {
    void DiamondHandler::Request(uint64_t sessionID, Core::MsgDiamondReqBody request) {
        const auto finish = [this, sessionID](const Core::MsgDiamondResBody& response) {
            if (responses.Send(Core::MsgHeader{.sessionID = sessionID, .messageType = Core::MSG_DIAMOND_RES}, response) == CacheResponseSender::Result::Rejected)
                Core::errorLogger->LogError("DiamondHandler", "diamond response queue rejected", {{"func", __func__}, {"sessionID", sessionID}});
        };
        const auto failed = [finish, request] {
            finish(Core::MsgDiamondResBody{.requestID = request.requestID, .characterID = request.characterID});
        };
        const auto outcome = dbWorkerBazaar.Enqueue([finish, sessionID, request](DBConnectionBazaar* conn) {
            auto res = conn->ExecuteSelect(StatementId::SelectDiamond, request.characterID);
            Core::MsgDiamondResBody response{.requestID = request.requestID, .characterID = request.characterID};
            if (res && res->next()) {
                response.resStatus = 1;
                response.diamond = res->getUInt64("diamond");
                response.totalEarned = res->getUInt64("total_earned");
                response.totalSpent = res->getUInt64("total_spent");
            } else {
                Core::gameLogger->LogInfo("DiamondHandler", "diamond read failed", {{"func", __func__}, {"sessionID", sessionID}, {"char_id", request.characterID}});
            }
            finish(response);
        }, failed);
        if (outcome != DBEnqueueResult::Queued)
            failed();
    }

    void DiamondHandler::Deposit(uint64_t sessionID, Core::MsgDiamondDepositBody request) {
        const auto finish = [this, sessionID](const Core::MsgDiamondDepositResBody& response) {
            if (responses.Send(Core::MsgHeader{.sessionID = sessionID, .messageType = Core::MSG_DIAMOND_DEPOSIT_RES}, response) == CacheResponseSender::Result::Rejected)
                Core::errorLogger->LogError("DiamondHandler", "diamond deposit response queue rejected", {{"func", __func__}, {"sessionID", sessionID}});
        };
        const auto failed = [finish](DBFailureReason reason) {
            finish(Core::MsgDiamondDepositResBody{.resStatus = static_cast<uint8_t>(reason == DBFailureReason::ExecutionUnknown ? 5 : 0)});
        };
        const auto outcome = dbWorkerBazaar.Enqueue([finish, sessionID, request](DBConnectionBazaar* conn) {
            const int affected = conn->ExecuteUpdate(StatementId::DepositDiamond, request.diamond, request.diamond, request.characterID);
            Core::MsgDiamondDepositResBody response{};
            if (affected <= 0) {
                Core::gameLogger->LogInfo("DiamondHandler", "diamond deposit failed", {{"func", __func__}, {"sessionID", sessionID}, {"char_id", request.characterID}});
                finish(response);
                return;
            }

            auto res = conn->ExecuteSelect(StatementId::SelectDiamond, request.characterID);
            if (!res || !res->next()) {
                response.resStatus = 2;
            } else {
                response.resStatus = 1;
                response.diamond = res->getUInt64("diamond");
            }
            finish(response);
        }, failed);
        if (outcome != DBEnqueueResult::Queued)
            failed(DBFailureReason::NotStarted);
    }
}
