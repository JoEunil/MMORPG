module;
#include <cmath>
#include <utility>
#include <cstdint>

module Core.World.Character.ZoneMovementProcessor;

import Core.World.Storage.ZoneCharacterStorage;
import Core.World.WorldConfig;
import Core.LoggerGlobal;
import Core.World.WorldMap;
import Core.World.Character.CharacterState;

namespace Core {
    // 틱마다 이동 예산을 보충한다. Move()가 이 예산에서 이동 거리를 차감하므로,
    // 한 틱에 입력이 몇 개 들어오든 총 이동량이 경과 시간을 넘지 못한다.
    // CAP으로 이월을 제한해 오래 정지했다가 한 번에 순간이동하는 것을 막는다.
    void ZoneMovementProcessor::ReplenishMoveBudget() {
        for (auto& character : characters.All()) {
            character.moveBudget += MOVE_BUDGET_PER_TICK;
            if (character.moveBudget > MOVE_BUDGET_CAP)
                character.moveBudget = MOVE_BUDGET_CAP;
        }
    }

    void ZoneMovementProcessor::Move(uint64_t sessionID, uint8_t dir, float x, float y) {
        auto* found = characters.Find(sessionID);
        if (!found) {
            return;
        }
        auto& character = *found;

        //clamp
        if (dir > 3 || !std::isfinite(x) || !std::isfinite(y)) {
            cheatList.emplace_back(sessionID, 1);
            return;
        }

        // 방향은 좌표와 무관하게 반영 (제자리에서 바라보는 방향만 바꾸는 경우)
        if (character.dir != dir) {
            character.dir = dir;
            character.dirtyBit |= CharacterDirty::Dir;
        }

        // zone 경계로 클램프. 경계를 넘는 입력은 치트가 아니라 정상 흐름에서도 발생하므로 거부하지 않고 잘라낸다.
        // 클램프는 거리를 줄이기만 하므로 아래 예산 검사를 우회할 수 없다.
        if (x < area.x_min)
            x = area.x_min;
        else if (x > area.x_max)
            x = area.x_max;
        if (y < area.y_min)
            y = area.y_min;
        else if (y > area.y_max)
            y = area.y_max;

        const float dx = x - character.x;
        const float dy = y - character.y;
        const float distSq = dx * dx + dy * dy;
        if (distSq == 0.0f)
            return; // 이동 없음

        float dist = std::sqrt(distSq);
        const float budget = character.moveBudget + MOVE_BUDGET_EPSILON;
        if (dist > budget) {
            // 초과분은 거부하지 않고 예산만큼만 이동시킨다.
            // 거부한다면 간격이 MOVE_BUDGET_CAP을 넘는 순간 이후 모든 이동이 영구히 거부된다.
            const float scale = budget / dist;
            x = character.x + dx * scale;
            y = character.y + dy * scale;
            dist = budget;

            // 다만 어떤 타이밍으로도 나올 수 없는 거리는 조작으로 본다.
            // 틱 지연으로 생기는 일시적 초과는 여기 걸리지 않는다.
            if (distSq > MOVE_BUDGET_CAP * MOVE_BUDGET_CAP) {
                gameLogger->LogInfo("ZoneMovementProcessor", "move exceeds budget", {{"func", __func__}, {"sessionID", sessionID}, {"dist", std::sqrt(distSq)}, {"budget", character.moveBudget}});
                cheatList.emplace_back(sessionID, 1);
            }
        }

        // A blocked map step is normal input, not a cheat, and spends no movement budget.
        // Check the budget-clamped segment, not just its endpoint (thin walls cannot be skipped).
        if (!WorldMap::CanTraverse(character.x, character.y, x, y))
            return;

        character.moveBudget -= dist;
        if (character.moveBudget < 0.0f)
            character.moveBudget = 0.0f;

        const bool movedX = (x != character.x);
        const bool movedY = (y != character.y);
        character.x = x;
        character.y = y;
        if (movedX)
            character.dirtyBit |= CharacterDirty::X;
        if (movedY)
            character.dirtyBit |= CharacterDirty::Y;

        auto [newX, newY] = GetCell(character.x, character.y, area);

        // cell 변경 발생할 경우만
        if (newX != character.cellX || newY != character.cellY) {
            characters.RemoveFromCell(character);
            characters.AddToCell(character, newX, newY);
        }
    }

    void ZoneMovementProcessor::RestoreMovement(uint64_t sessionID, float x, float y, uint8_t dir, float moveBudget, uint32_t dirtyBit) {
        auto* found = characters.Find(sessionID);
        if (!found)
            return;
        auto& character = *found;
        if (character.x != x || character.y != y) {
            characters.RemoveFromCell(character);
            character.x = x;
            character.y = y;
            auto [cellX, cellY] = GetCell(x, y, area);
            characters.AddToCell(character, static_cast<uint8_t>(cellX), static_cast<uint8_t>(cellY));
        }
        character.dir = dir;
        character.moveBudget = moveBudget;
        character.dirtyBit = dirtyBit;
    }

}
