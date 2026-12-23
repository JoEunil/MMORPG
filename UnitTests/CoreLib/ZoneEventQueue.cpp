#include <gtest/gtest.h>

import <memory>;

import Core.World.Runtime.EventRouter;
import Core.World.Session.ZoneTransfer;
import Core.World.Runtime.Event;
import Core.World.Config;
import Core.Config;

TEST(ZoneEventQueueTest, FullQueueRejectsTransferButDefersProfile) {
    auto queue = std::make_unique<Core::ZoneEventQueue>();
    for (uint32_t index = 0; index < Core::ZONE_QUEUE_SIZE; ++index) {
        Core::ZoneEvent event = Core::ZoneTransferRejectedEvent{};
        ASSERT_EQ(queue->Enqueue(std::move(event)), Base::EnqueueResult::Queued);
    }

    Core::ZoneEvent transfer = Core::ZoneTransferEvent{std::make_shared<Core::ZoneTransfer>()};
    const auto* original = std::get<Core::ZoneTransferEvent>(transfer).transfer.get();
    EXPECT_EQ(queue->Enqueue(std::move(transfer)), Base::EnqueueResult::Rejected);
    ASSERT_EQ(std::get<Core::ZoneTransferEvent>(transfer).transfer.get(), original);

    Core::ZoneEvent profile = Core::ZoneProfileVersionEvent{};
    ASSERT_EQ(queue->EnqueueDeferred(std::move(profile)), Base::EnqueueResult::Queued);
    for (uint32_t index = 1; index < Core::ZONE_DEFER_QUEUE_SIZE; ++index) {
        Core::ZoneEvent update = Core::ZoneProfileVersionEvent{};
        ASSERT_EQ(queue->EnqueueDeferred(std::move(update)), Base::EnqueueResult::Queued);
    }

    Core::ZoneEvent overflow = Core::ZoneProfileVersionEvent{};
    EXPECT_EQ(queue->EnqueueDeferred(std::move(overflow)), Base::EnqueueResult::Rejected);

    uint32_t received = 0, receivedProfiles = 0;
    Core::ZoneEvent event;
    while (queue->Dequeue(event)) {
        ++received;
        if (std::holds_alternative<Core::ZoneProfileVersionEvent>(event)) ++receivedProfiles;
    }
    EXPECT_EQ(received, Core::ZONE_QUEUE_SIZE + Core::ZONE_DEFER_QUEUE_SIZE);
    EXPECT_EQ(receivedProfiles, Core::ZONE_DEFER_QUEUE_SIZE);
    ASSERT_EQ(queue->Enqueue(std::move(transfer)), Base::EnqueueResult::Queued);
    EXPECT_EQ(std::get<Core::ZoneTransferEvent>(transfer).transfer, nullptr);
    ASSERT_TRUE(queue->Dequeue(event));
    EXPECT_EQ(std::get<Core::ZoneTransferEvent>(event).transfer.get(), original);
}

TEST(ZoneEventQueueTest, DisconnectQueueHoldsEveryUser) {
    auto disconnects = std::make_unique<Core::ZoneDisconnectQueue>();
    for (uint64_t sessionID = 1; sessionID <= Core::MAX_USER_CAPACITY; ++sessionID)
        ASSERT_TRUE(disconnects->push(Core::ZoneDisconnectEvent{.sessionID = sessionID, .ownershipEpoch = 7}));

    uint64_t expected = 1;
    Core::ZoneDisconnectEvent disconnect;
    while (disconnects->pop(disconnect)) {
        EXPECT_EQ(disconnect.sessionID, expected++);
        EXPECT_EQ(disconnect.ownershipEpoch, 7u);
    }
    EXPECT_EQ(expected, Core::MAX_USER_CAPACITY + 1ull);
}
