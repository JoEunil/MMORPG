module;
#include <cstdint>

export module Core.World.Character.State;
import <limits>;
import <vector>;
import <array>;

export import :ItemUse;
import Core.Data.Item;
import Core.Data.Growth;
import Core.World.Character.Equipment;

export namespace Core {
    struct SkillSlotEntry {
        uint16_t skillID;
        uint32_t skillCoolDownTick;
    };

    // enum class는 정수로 암묵 변환되지 않아서, 비트 연산을 할 때마다 캐스팅 필요.
    namespace CharacterDirty {
        inline constexpr uint32_t Hp = 1u << 0;
        inline constexpr uint32_t Mp = 1u << 1;
        inline constexpr uint32_t MaxHp = 1u << 2;
        inline constexpr uint32_t MaxMp = 1u << 3;
        inline constexpr uint32_t Exp = 1u << 4;
        inline constexpr uint32_t Level = 1u << 5;
        inline constexpr uint32_t Dir = 1u << 6;
        inline constexpr uint32_t X = 1u << 7;
        inline constexpr uint32_t Y = 1u << 8;
        inline constexpr uint32_t ProfileVersion = 1u << 9;
        inline constexpr uint32_t All = (1u << 10) - 1;
    }

    struct CharacterState {
        // 필드 id는 Core.Packet.Types의 CharacterField 참고
        uint32_t zoneInternalID = 0; // zone 내부에서 사용하는 id
        uint32_t profileId = 0;      // 공개 프로필 키. 이름은 여기 담지 않는다.
        uint32_t profileVersion = 0; // rename 시 증가하며 delta로 전파된다.
        int hp = 0;
        int mp = 0;
        int maxHp = 0;
        int maxMp = 0;
        uint32_t exp = 0;
        uint16_t level = 0;
        uint8_t dir = 0;
        float x = 0.0f, y = 0.0f;

        // --  내부 정보
        float moveBudget = 0.0f; // 남은 이동 허용 거리. 틱마다 보충되고 이동 시 소비된다.
        uint8_t cellX = 0;
        uint8_t cellY = 0;
        uint16_t cellIdx = 0;

        uint16_t attack = 0; // Base attack is persisted without equipment bonuses.
        Equipment equipment;
        uint16_t EffectiveAttack(const Data::ItemTable& items) const { return equipment.EffectiveAttack(attack, items); }
        uint64_t DamageAfterDefense(uint64_t damage, const Data::ItemTable& items) const {
            return equipment.DamageAfterDefense(damage, items);
        }
        uint8_t skillSlotCnt = 0;
        std::vector<SkillSlotEntry> skillSlot;

        ItemUseState itemUse;
        uint32_t parryWindowTicks = 0;
        uint32_t parryCooldownTicks = 0;
        uint16_t lastZone = 0;
        uint32_t dirtyBit = 0; // CharacterDirty bits changed since the last delta

        uint64_t sessionID = 0;
        uint64_t characterID = 0;

        bool UpdateProfileVersion(uint32_t profileID, uint32_t version) noexcept {
            if (profileId != profileID || profileVersion >= version)
                return false;
            profileVersion = version;
            return true;
        }

        void AddExperience(uint32_t reward, const Data::GrowthTable& growthTable) {
            const uint64_t totalExp = static_cast<uint64_t>(exp) + reward;
            const uint32_t newExp = totalExp > std::numeric_limits<uint32_t>::max()
                ? std::numeric_limits<uint32_t>::max() : static_cast<uint32_t>(totalExp);
            if (exp != newExp) {
                exp = newExp;
                dirtyBit |= CharacterDirty::Exp;
            }

            // Only newly earned levels grant HP; saved levels and HP are never recalculated.
            for (const auto& growth : growthTable) {
                if (growth.level <= level)
                    continue;
                if (growth.level > Data::growthMaxLevel || exp < growth.requiredTotalExp)
                    break;

                level = growth.level;
                dirtyBit |= CharacterDirty::Level;
                const int64_t increasedMaxHp = static_cast<int64_t>(maxHp) + growth.maxHpIncrease;
                const int newMaxHp = increasedMaxHp > std::numeric_limits<int32_t>::max()
                    ? std::numeric_limits<int32_t>::max() : static_cast<int>(increasedMaxHp);
                const int64_t actualIncrease = static_cast<int64_t>(newMaxHp) - maxHp;
                if (actualIncrease > 0) {
                    maxHp = newMaxHp;
                    dirtyBit |= CharacterDirty::MaxHp;
                    if (hp > 0) {
                        const int64_t increasedHp = static_cast<int64_t>(hp) + actualIncrease;
                        const int newHp = increasedHp > std::numeric_limits<int32_t>::max()
                            ? std::numeric_limits<int32_t>::max() : static_cast<int>(increasedHp);
                        if (hp != newHp) {
                            hp = newHp;
                            dirtyBit |= CharacterDirty::Hp;
                        }
                    }
                }
            }
        }
    };
}
