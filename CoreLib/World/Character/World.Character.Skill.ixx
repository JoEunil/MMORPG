module;
#include <cstdint>

export module Core.World.Character.Skill;
import <functional>;
import <optional>;
import <utility>;
import <vector>;

import Core.World.Storage.Character;
import Core.LoggerGlobal;
import Core.Data.Skill;
import Core.Data.Growth;
import Core.Data.Item;
import Core.World.Storage.Monster;
import Core.Cache.CommandSender;
import Core.Response.Worker;
import Core.Packet.Writer;
import Core.PerfCollector;
import Core.World.Monster.State;
import Core.World.Cell;
import Core.World.Character.State;

export namespace Core {
    class ZoneSkillProcessor {
        const ZoneArea& area;
        ZoneCells& cells;
        ZoneCharacterStorage& characters;
        ZoneMonsterStorage& monsters;
        std::vector<std::pair<uint64_t, uint16_t>>& cheatList;
        const uint16_t zoneID;
        const CacheCommandSender& cacheCommands;
        ServerResponseWorker& responses;
        PacketWriter& writer;
        CorePerfCollector& perfCollector;
        const Data::SkillTable& skills;
        const Data::GrowthTable& growthTable;
        const Data::ItemTable& items;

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
            ZoneMonsterStorage& monsterStorage, std::vector<std::pair<uint64_t, uint16_t>>& cheats, uint16_t id,
            const CacheCommandSender& cacheCommands, ServerResponseWorker& responses, PacketWriter& writer,
            CorePerfCollector& perfCollector, const Data::SkillTable& skills,
            const Data::GrowthTable& growthTable, const Data::ItemTable& items)
            : area(zoneArea), cells(zoneCells), characters(characterStorage), monsters(monsterStorage), cheatList(cheats),
              zoneID(id), cacheCommands(cacheCommands), responses(responses), writer(writer), perfCollector(perfCollector),
              skills(skills), growthTable(growthTable), items(items) {}

        void Skill(uint64_t sessionID, uint8_t skillSlot, float aimAngle);
        void AdvanceTimers();
        void ApplySkill();
        void RegisterMonsterSkill(MonsterState& monster, uint16_t skillID);
    };
}
