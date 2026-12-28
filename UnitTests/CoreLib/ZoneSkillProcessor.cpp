#include <WinSock2.h>
#include <gtest/gtest.h>

#include <cstdint>
import <memory>;
import <utility>;
import <vector>;

import Base.Queue.BackPressurePolicy;
import Core.Cache.CommandSender;
import Core.Cache.Message.Writer;
import Core.Data;
import Core.Interface.IMessage;
import Core.Interface.IMessageQueue;
import Core.Interface.INetworkSender;
import Core.Interface.IPacket;
import Core.Interface.IPacketPoolManager;
import Core.Packet.Writer;
import Core.PerfCollector;
import Core.Response.Worker;
import Core.World.Cell;
import Core.World.Character.Skill;
import Core.World.Character.State;
import Core.World.Config;
import Core.World.Monster.State;
import Core.World.Runtime.EventRouter.IZoneRequestQueue;
import Core.World.Storage.Character;
import Core.World.Storage.Monster;

namespace TestSupport {
    const Data::GameData& GetGameData();
}

namespace {
    constexpr uint64_t SESSION_ID = 1;
    constexpr uint16_t AREA_SKILL_ID = 1;
    constexpr int INITIAL_MP = 1000;
    constexpr int MONSTER_HP = 1'000'000;

    class MessageQueueStub final : public Core::IMessageQueue {
    public:
        Base::EnqueueResult EnqueueMessage(const Core::IMessage*) override { return Base::EnqueueResult::Rejected; }
    };

    class NetworkSenderStub final : public Core::INetworkSender {
    public:
        void SendData(uint64_t, std::shared_ptr<Core::IPacket>) override {}
        void SendDataChunks(uint64_t, std::shared_ptr<Core::IPacket>, std::shared_ptr<const Core::PacketChunks>) override {}
        void SendDataUnique(uint64_t, std::unique_ptr<Core::IPacket, Core::PacketDeleter>) override {}
        void CloseAfterSend(uint64_t) override {}
    };

    class ZoneRequestQueueStub final : public Core::IZoneRequestQueue {
    public:
        bool TryEnqueueLobbyEntry(const Core::ZoneSessionContext&) override { return false; }
        bool TryEnqueueRespawn(const Core::ZoneSessionContext&) override { return false; }
        bool TryEnqueueBootstrap(const Core::ZoneSessionContext&) override { return false; }
        bool TryEnqueueProfileVersion(uint16_t, const Core::ProfileVersionUpdate&) override { return false; }
        bool TryEnqueueDisconnect(const Core::ZoneSessionContext&) override { return false; }
    };

    class PacketPoolStub final : public Core::IPacketPoolManager {
    public:
        std::shared_ptr<Core::IPacket> Acquire(Core::PacketPoolType) override { return nullptr; }
        std::unique_ptr<Core::IPacket, Core::PacketDeleter> AcquireUnique(Core::PacketPoolType) override { return nullptr; }
    };

    class ZoneSkillProcessorTest : public ::testing::Test {
    protected:
        void SetUp() override {
            Core::ZoneInit(area, Core::TOWN_ZONE_ID);
            Core::CellInit(cells, area);
        }

        Core::CharacterState& AddCharacter(int hp) {
            Core::CharacterState character{};
            character.sessionID = SESSION_ID;
            character.zoneInternalID = 1;
            character.hp = hp;
            character.mp = INITIAL_MP;
            character.attack = 10;
            character.x = Core::TOWN_SPAWN_X;
            character.y = Core::TOWN_SPAWN_Y;
            character.skillSlotCnt = 1;
            character.skillSlot = {{.skillID = AREA_SKILL_ID, .skillCoolDownTick = 0}};
            EXPECT_TRUE(characters.Register(std::move(character)));
            return characters.AtSession(SESSION_ID);
        }

        const Core::MonsterState& AddMonsterNextToCharacter() {
            auto& monster = monsters.Emplace();
            monster.hp = MONSTER_HP;
            monster.x = Core::TOWN_SPAWN_X + 1.0f;
            monster.y = Core::TOWN_SPAWN_Y;
            const auto [cellX, cellY] = Core::GetCell(monster.x, monster.y, area);
            monster.cellX = cellX;
            monster.cellY = cellY;
            monsters.LinkToCell(monster.internalID);
            return monster;
        }

        const Core::Cell& CellOf(const Core::CharacterState& character) const {
            return cells[character.cellY][character.cellX];
        }

        // 준비 동작을 처리하고, 타격 Phase를 처리할 틱의 직전까지 진행한다.
        void CastAndCharge() {
            skills.Skill(SESSION_ID, 0, 0.0f);
            skills.ApplySkill();
            const auto& phases = data.skills.player[AREA_SKILL_ID].phases;
            for (uint32_t tick = 0; tick < phases[1].tick; ++tick)
                skills.AdvanceTimers();
        }

        const Data::GameData& data = TestSupport::GetGameData();
        Core::ZoneCells cells{};
        Core::ZoneArea area{};
        Core::ZoneCharacterStorage characters{cells, area};
        Core::ZoneMonsterStorage monsters{cells, area};
        std::vector<std::pair<uint64_t, uint16_t>> cheats;

        MessageQueueStub messageQueue;
        Core::MessageWriter messageWriter;
        Core::CacheCommandSender cacheCommands{messageQueue, messageWriter};
        NetworkSenderStub networkSender;
        ZoneRequestQueueStub zoneRequests;
        Core::ServerResponseWorker responses{networkSender, zoneRequests};
        PacketPoolStub packetPools;
        Core::PacketWriter packetWriter{packetPools, data.hunting};
        Core::CorePerfCollector perfCollector;
        Core::ZoneSkillProcessor skills{area, cells, characters, monsters, cheats, Core::TOWN_ZONE_ID,
            cacheCommands, responses, packetWriter, perfCollector, data.skills, data.growth, data.items};
    };
}

TEST_F(ZoneSkillProcessorTest, IgnoresCastFromDeadCharacter) {
    const auto& character = AddCharacter(0);

    skills.Skill(SESSION_ID, 0, 0.0f);

    EXPECT_TRUE(CellOf(character).activeSkills.empty());
    EXPECT_EQ(character.mp, INITIAL_MP);
    EXPECT_EQ(character.skillSlot[0].skillCoolDownTick, 0u);
    EXPECT_TRUE(cheats.empty());
}

TEST_F(ZoneSkillProcessorTest, HitsMonsterWhenCasterSurvivesCharging) {
    AddCharacter(1);
    const auto& monster = AddMonsterNextToCharacter();

    CastAndCharge();
    skills.ApplySkill();

    EXPECT_LT(monster.hp, MONSTER_HP);
}

TEST_F(ZoneSkillProcessorTest, CancelsActiveSkillWhenCasterDiesWhileCharging) {
    auto& character = AddCharacter(1);
    const auto& monster = AddMonsterNextToCharacter();

    CastAndCharge();
    ASSERT_EQ(CellOf(character).activeSkills.size(), 1u);
    const auto actionCount = CellOf(character).actionResults.size();
    character.hp = 0;
    skills.ApplySkill();

    EXPECT_EQ(monster.hp, MONSTER_HP);
    EXPECT_TRUE(CellOf(character).activeSkills.empty());
    EXPECT_EQ(CellOf(character).actionResults.size(), actionCount);
}
