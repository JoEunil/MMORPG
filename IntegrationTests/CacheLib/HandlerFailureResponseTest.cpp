#include <gtest/gtest.h>

#include <cstdint>
#include <cstring>
import <functional>;
import <optional>;
import <vector>;

import Base.Queue.BackPressurePolicy;
import Cache.DB.Connection;
import Cache.DB.IWorker;
import Cache.Handler.Character;
import Cache.Handler.Diamond;
import Cache.Message.ResponseSender;
import Cache.Profile;
import Cache.Storage.Inventory;
import Core.Cache.Message.Types;
import Core.Cache.Message.Writer;
import Core.Data;
import Core.Interface.ICachedClock;
import Core.Interface.IMessage;
import Core.Interface.IMessageQueue;

namespace TestSupport {
    const Data::GameData& GetGameData();
}

namespace {
    constexpr uint64_t SESSION_ID = 1;
    constexpr uint64_t CHARACTER_ID = 2;
    constexpr uint32_t REQUEST_ID = 3;

    // failure가 없으면 접수를 거절하고, 있으면 접수한 뒤 그 이유로 실패를 알린다.
    template<typename Connection>
    class FailingWorker final : public Cache::IDBWorker<Connection> {
    public:
        using typename Cache::IDBWorker<Connection>::Work;
        std::optional<Cache::DBFailureReason> failure;

        Cache::DBEnqueueResult Enqueue(Work, std::function<void(Cache::DBFailureReason)> onFailure) override {
            if (!failure)
                return Cache::DBEnqueueResult::Rejected;
            if (onFailure)
                onFailure(*failure);
            return Cache::DBEnqueueResult::Queued;
        }
    };

    class RecordingQueue final : public Core::IMessageQueue {
    public:
        Base::EnqueueResult EnqueueMessage(const Core::IMessage* message) override {
            messages.emplace_back(message->GetBuffer(), message->GetBuffer() + message->GetLength());
            return Base::EnqueueResult::Queued;
        }

        template<typename Body>
        std::optional<Core::MsgStruct<Body>> OnlyResponse() const {
            if (messages.size() != 1 || messages.front().size() != sizeof(Core::MsgStruct<Body>))
                return std::nullopt;
            Core::MsgStruct<Body> response;
            std::memcpy(&response, messages.front().data(), sizeof(response));
            return response;
        }

        std::vector<std::vector<std::byte>> messages;
    };

    class FixedClock final : public Core::ICachedClock {
    public:
        uint64_t GetTimeMS() const override { return 0; }
    };

    class HandlerFailureResponseTest : public ::testing::TestWithParam<std::optional<Cache::DBFailureReason>> {
    protected:
        void SetUp() override {
            gameWorker.failure = GetParam();
            bazaarWorker.failure = GetParam();
        }

        FailingWorker<Cache::DBConnectionGame> gameWorker;
        FailingWorker<Cache::DBConnectionBazaar> bazaarWorker;
        RecordingQueue queue;
        Core::MessageWriter writer;
        Cache::CacheResponseSender responses{queue, writer};
    };
}

TEST_P(HandlerFailureResponseTest, CharacterListRepliesOnce) {
    FixedClock clock;
    Cache::CacheStorageInventory inventory(gameWorker, clock, TestSupport::GetGameData().items);
    Cache::ProfileCache profiles(gameWorker);
    Cache::CharacterHandler handler(responses, gameWorker, inventory, profiles);

    handler.List(SESSION_ID, Core::MsgCharacterListReqBody{});

    const auto response = queue.OnlyResponse<Core::MsgCharacterListResBody>();
    ASSERT_TRUE(response);
    EXPECT_EQ(response->header.sessionID, SESSION_ID);
    EXPECT_EQ(response->header.messageType, Core::MSG_CHARACTER_LIST_RES);
    EXPECT_EQ(response->body.resStatus, 0);
    EXPECT_EQ(response->body.count, 0);
}

TEST_P(HandlerFailureResponseTest, DiamondRequestRepliesOnceWithRequestIdentity) {
    Cache::DiamondHandler handler(responses, bazaarWorker);

    handler.Request(SESSION_ID, Core::MsgDiamondReqBody{.characterID = CHARACTER_ID, .requestID = REQUEST_ID});

    const auto response = queue.OnlyResponse<Core::MsgDiamondResBody>();
    ASSERT_TRUE(response);
    EXPECT_EQ(response->header.sessionID, SESSION_ID);
    EXPECT_EQ(response->header.messageType, Core::MSG_DIAMOND_RES);
    EXPECT_EQ(response->body.resStatus, 0);
    EXPECT_EQ(response->body.requestID, REQUEST_ID);
    EXPECT_EQ(response->body.characterID, CHARACTER_ID);
}

TEST_P(HandlerFailureResponseTest, DiamondDepositSeparatesUnknownResultFromFailure) {
    Cache::DiamondHandler handler(responses, bazaarWorker);

    handler.Deposit(SESSION_ID, Core::MsgDiamondDepositBody{.characterID = CHARACTER_ID, .diamond = 100});

    const auto response = queue.OnlyResponse<Core::MsgDiamondDepositResBody>();
    ASSERT_TRUE(response);
    EXPECT_EQ(response->header.sessionID, SESSION_ID);
    EXPECT_EQ(response->header.messageType, Core::MSG_DIAMOND_DEPOSIT_RES);
    EXPECT_EQ(response->body.resStatus, GetParam() == Cache::DBFailureReason::ExecutionUnknown ? 5 : 0);
}

INSTANTIATE_TEST_SUITE_P(DatabaseFailures, HandlerFailureResponseTest, ::testing::Values(
    std::nullopt, Cache::DBFailureReason::NotStarted, Cache::DBFailureReason::ExecutionUnknown));
