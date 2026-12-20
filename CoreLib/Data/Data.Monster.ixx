module;
#include <cstddef>
#include <cstdint>

export module Core.Data.Monster;
import <filesystem>;
import <stdexcept>;
import <vector>;

export namespace Data {
    inline constexpr int MAX_STEPS_PER_PHASE = 16;
    inline constexpr int MAX_PHASES = 8;

    enum class MonsterArchetype : uint8_t { Regular, Strong, Boss };
    inline constexpr std::size_t MONSTER_ARCHETYPE_COUNT = 3;

    struct SkillStep {
        uint16_t skillID;
        uint32_t delayTicks; // 스킬 사용 후 다음 스텝까지 기다리는 틱 수
    };

    struct Phase {
        float hpThreshold;       // HP 비율이 이 값보다 낮아지면 이 phase로 들어간다. 첫 phase의 값은 쓰지 않는다.
        uint32_t hpThresholdAbs; // maxHp로 미리 계산해 둔 HP 기준값
        uint16_t stepCnt;        // 2의 거듭제곱. 스텝 인덱스를 비트 마스크로 계산한다.
        SkillStep steps[MAX_STEPS_PER_PHASE];
        void ComputeThreshold(uint32_t maxHp) {
            hpThresholdAbs = static_cast<uint32_t>(maxHp * hpThreshold);
        }
    };

    struct Reward {
        uint32_t exp = 0;
        uint64_t gold = 0;
    };

    struct MonsterData {
        uint16_t id;              // MonsterArchetype 값
        uint32_t maxHp;
        uint32_t attack;
        uint32_t respawn;
        uint32_t aggroTimeOut;    // 교전이 없을 때 어그로를 푸는 틱 수
        float moveSpeed;
        float chaseDistance;      // 교전을 시작한 위치에서 추격을 멈추는 거리

        uint8_t phasesCnt;
        Phase phases[MAX_PHASES]{}; // phase가 1개면 일반 몬스터

        Reward reward;

        MonsterData(uint16_t id, uint32_t maxHp, uint32_t attack, uint32_t respawn, uint32_t aggroTimeOut,
            float moveSpeed, float chaseDistance, const std::vector<Phase>& phaseList, Reward reward)
            : id(id), maxHp(maxHp), attack(attack), respawn(respawn), aggroTimeOut(aggroTimeOut),
              moveSpeed(moveSpeed), chaseDistance(chaseDistance),
              phasesCnt(static_cast<uint8_t>(phaseList.size())), reward(reward) {
            if (phaseList.empty() || phaseList.size() > MAX_PHASES)
                throw std::invalid_argument("invalid monster phase count");
            for (std::size_t index = 0; index < phaseList.size(); ++index) {
                phases[index] = phaseList[index];
                phases[index].ComputeThreshold(maxHp);
            }
        }
    };

    void ValidateMonsterData(const MonsterData& monster, std::size_t monsterSkillCount, const std::filesystem::path& source);
    std::vector<MonsterData> LoadMonsterData(const std::filesystem::path& directory, std::size_t monsterSkillCount);
}
