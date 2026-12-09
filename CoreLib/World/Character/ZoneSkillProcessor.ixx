module;
#include <cstdint>
#include <functional>
#include <optional>
#include <utility>
#include <vector>

export module Core.World.Character.ZoneSkillProcessor;

export import Core.World.Storage.ZoneCharacterStorage;
export import Core.LoggerGlobal;
import Core.Data.SkillData;
import Core.World.Storage.ZoneMonsterStorage;
import Core.Cache.CacheCommandSender;
import Core.Response.Interface.IServerResponseQueue;
import Core.Packet.PacketWriter;
import Core.CorePerfCollector;
import Core.World.Monster.MonsterState;

export namespace Core {
    // Friend classes below are defined outside this module and stay attached to the global module.
    extern "C++" class MonsterBehaviorFixture;

    class ZoneSkillProcessor {
        const ZoneArea& area;
        ZoneCells& cells;
        ZoneCharacterStorage& characters;
        ZoneMonsterStorage& monsters;
        std::vector<std::pair<uint64_t, uint16_t>>& cheatList;
        const uint16_t zoneID;
        inline static const CacheCommandSender* cacheCommands = nullptr;
        inline static IServerResponseQueue* responses = nullptr;
        inline static PacketWriter* writer = nullptr;
        inline static CorePerfCollector* perfCollector = nullptr;
        friend class MonsterBehaviorFixture;

        enum class CharacterHitResult { Damaged, Parried };

        void AdvanceCharacterTimers();
        void AdvanceActiveSkillTimers();
        static void RecordSkillAction(const ActiveSkill& skill, Cell& cell);
        static bool AdvanceToNextPhase(ActiveSkill& skill, const Data::SkillData& skillData);
        void ApplyHitToMonster(CharacterState& caster, MonsterState& target, const ActiveSkill& skill, const Data::SkillData& skillData);
        CharacterHitResult ApplyHitToCharacter(MonsterState& caster, CharacterState& character, const ActiveSkill& skill, const Data::SkillData& skillData);
        bool TryResolveSkillCaster(ActiveSkill& skill, std::optional<std::reference_wrapper<CharacterState>>& caster);
        void ApplyPlayerHit(CharacterState& caster, const ActiveSkill& skill, const Data::SkillData& skillData, int idx);
        void ApplyAreaHitToMonsters(CharacterState& caster, const ActiveSkill& skill, const Data::SkillData& skillData, int idx);
        MonsterState* FindNearestMonsterInRange(const ActiveSkill& skill, const Data::SkillPhase& phase, int idx);
        void ApplyMonsterHit(const ActiveSkill& skill, const Data::SkillData& skillData, int idx);
        void ApplyAreaHitToCharacters(MonsterState& caster, const ActiveSkill& skill, const Data::SkillData& skillData, int idx);
        CharacterState* FindNearestCharacterInRange(const ActiveSkill& skill, const Data::SkillPhase& phase, int idx);
        void GrantMonsterReward(const CharacterState& character, uint64_t gold);

        void PopSkill(int idx, std::vector<ActiveSkill>& list);
        void ProcessCellActiveSkills(Cell& cell);
        void ApplyHit(std::optional<std::reference_wrapper<CharacterState>> caster, ActiveSkill& skill, int idx);

    public:
        ZoneSkillProcessor(const ZoneArea& zoneArea, ZoneCells& zoneCells, ZoneCharacterStorage& characterStorage,
            ZoneMonsterStorage& monsterStorage, std::vector<std::pair<uint64_t, uint16_t>>& cheats, uint16_t id)
            : area(zoneArea), cells(zoneCells), characters(characterStorage), monsters(monsterStorage), cheatList(cheats), zoneID(id) {}
        static void Initialize(const CacheCommandSender& commands, IServerResponseQueue& responseQueue,
            PacketWriter* packetWriter, CorePerfCollector* collector) {
            cacheCommands = &commands; responses = &responseQueue; writer = packetWriter; perfCollector = collector;
        }
        static bool IsReady() {
            if (cacheCommands == nullptr) {
                sysLogger->LogError("ZoneSkillProcessor", "cache command sender not initialized", {{"func", __func__}});
                return false;
            }
            if (responses == nullptr) {
                sysLogger->LogError("ZoneSkillProcessor", "response queue not initialized", {{"func", __func__}});
                return false;
            }
            if (writer == nullptr) {
                sysLogger->LogError("ZoneSkillProcessor", "writer not initialized", {{"func", __func__}});
                return false;
            }
            if (perfCollector == nullptr) {
                sysLogger->LogError("ZoneSkillProcessor", "perfCollector not initialized", {{"func", __func__}});
                return false;
            }
            return true;
        }

        void Skill(uint64_t sessionID, uint8_t skillSlot, float aimAngle);
        void AdvanceTimers();
        void ApplySkill();
        void RegisterMonsterSkill(MonsterState& monster, uint16_t skillID);
    };
}
