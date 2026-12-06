#pragma once
#include <cstdint>
#include "../../Data/MonsterData.h"
#include "../../Data/SkillData.h"

namespace Core {
    enum class MonsterBehavior : uint8_t {
        Wandering,
        Returning,
        Chasing,
        Attacking,
        Dead,
    };

    namespace MonsterDirty {
        inline constexpr uint8_t Hp = 1u << 0;
        inline constexpr uint8_t X = 1u << 1;
        inline constexpr uint8_t Y = 1u << 2;
        inline constexpr uint8_t Dir = 1u << 3;
        inline constexpr uint8_t All = (1u << 4) - 1;
    }

    struct MonsterState {
        uint16_t internalID;
        const Data::MonsterData* data;  // static data pointer
        // 필드 id는 PacketTypes.h의 MonsterField 참고
        int hp;
        float x, y;
        uint8_t dir;
        uint32_t attacked;
        uint8_t dirtyBit = 0; 


        float spawnX, spawnY;
        MonsterBehavior behavior = MonsterBehavior::Wandering;
        uint32_t aggro; // 어그로 대상의 zoneInternalID
        uint32_t aggroTick; // At 50 ms per zone tick, timeout 100 is 5 seconds.
        float aggroX, aggroY;
        uint8_t cellX;
        uint8_t cellY;
        uint32_t respawnTick;
        uint64_t tick;
        uint16_t skillStep;
        uint8_t phase;
        uint32_t wanderSeed;
        float wanderTargetX, wanderTargetY;
        uint8_t wanderPauseTicks;
        
    private:
        void ResetForSpawn() {
            hp = data->maxHp;
            x = spawnX;
            y = spawnY;
            aggro = 0;
            aggroTick = 0;
            aggroX = x;
            aggroY = y;
            behavior = MonsterBehavior::Wandering;
            respawnTick = data->respawn;
            attacked = 0;
            tick = 0;
            skillStep = 0;
            phase = 0;
            wanderSeed = 0x9E3779B9u ^ (static_cast<uint32_t>(internalID) + 1u) * 0x85EBCA6Bu ^
                (static_cast<uint32_t>(cellX) << 16) ^ cellY;
            if (wanderSeed == 0)
                wanderSeed = 0xA341316Cu;
            wanderTargetX = x;
            wanderTargetY = y;
            wanderPauseTicks = 0;
        }

    public:
        void Initialize(uint16_t monsterID, uint16_t id, float posX, float posY, uint8_t spawnCellX, uint8_t spawnCellY) {
            Initialize(Data::monsters[monsterID], id, posX, posY, spawnCellX, spawnCellY);
        }

        void Initialize(const Data::MonsterData& monsterData, uint16_t id, float posX, float posY, uint8_t spawnCellX, uint8_t spawnCellY) {
            data = &monsterData;
            internalID = id;
            spawnX = posX;
            spawnY = posY;
            cellX = spawnCellX;
            cellY = spawnCellY;
            ResetForSpawn();
            dir = 2;
            dirtyBit = 0;
        }

        void SetAggro(uint32_t targetID) {
            if (aggro == 0) {
                aggroX = x;
                aggroY = y;
            }
            aggro = targetID;
            aggroTick = 0;
        }

        void Respawn() {
            ResetForSpawn();
            dir = 1;
            dirtyBit = MonsterDirty::All;
        }
    };
}
