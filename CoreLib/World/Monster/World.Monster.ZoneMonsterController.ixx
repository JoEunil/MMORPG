module;
#include <cstdint>

export module Core.World.Monster.ZoneMonsterController;

import Core.World.Storage.ZoneCharacterStorage;
import Core.World.Storage.ZoneMonsterStorage;
import Core.World.Character.ZoneSkillProcessor;
import Core.World.Snapshot.MonsterDeltaTracker;
import Core.World.Monster.MonsterState;
import Core.World.Cell;
import Core.World.Character.CharacterState;

export namespace Core {
    class ZoneMonsterController {
        const ZoneArea& area;
        ZoneCells& cells;
        ZoneCharacterStorage& characters;
        ZoneMonsterStorage& monsters;
        ZoneSkillProcessor& skills;
        MonsterDeltaTracker& monsterDeltas;
        const uint16_t zoneID;

        enum class MonsterOutcome : uint8_t { None, ReturnStepDone, ChaseAborted, RespawnDue };

        // True permits behavior execution; Chasing/Attacking then always have a non-null target.
        bool EvaluateTransitions(MonsterState& monster, CharacterState*& target);
        MonsterOutcome RunBehavior(MonsterState& monster, CharacterState* target);
        void ApplyOutcome(MonsterState& monster, MonsterOutcome outcome);
        void RespawnMonster(MonsterState& monster);

        void MoveMonsterHome(MonsterState& monster);
        void UseMonsterSkill(MonsterState& monster);
        void SetMonsterPosition(MonsterState& monster, float x, float y);

    public:
        ZoneMonsterController(const ZoneArea& zoneArea, ZoneCells& zoneCells, ZoneCharacterStorage& characterStorage,
            ZoneMonsterStorage& monsterStorage, ZoneSkillProcessor& skillProcessor, MonsterDeltaTracker& tracker, uint16_t id)
            : area(zoneArea), cells(zoneCells), characters(characterStorage), monsters(monsterStorage), skills(skillProcessor),
              monsterDeltas(tracker), zoneID(id) {}

        void InitializeMonster();
        void UpdateMonster();
        bool MoveMonster(MonsterState& monster, float x, float y);
        MonsterOutcome MoveToward(MonsterState& monster, CharacterState& character);
        void MoveAround(MonsterState& monster);
    };
}
