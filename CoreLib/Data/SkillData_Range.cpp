module;
#include <cstdint>
#include <cmath>

module Core.Data.Skill;
import <numbers>;

namespace Data {
    bool SkillRange::InRangeAngle(float aimAngle, float cx, float cy, float mx, float my) const {
        if (!std::isfinite(aimAngle) || aimAngle < 0 || aimAngle >= 360)
            return false;
        if (type != SkillRangeType::Rectangle)
            return InRange(0, cx, cy, mx, my);
        const float radians = aimAngle * (std::numbers::pi_v<float> / 180.0f);
        float forwardX = std::sin(radians), forwardY = std::cos(radians);
        // 삼각함수 오차가 조금 남아도 축 방향 경계는 정확히 유지한다.
        if (std::abs(forwardX) < 0.000001f)
            forwardX = 0;
        if (std::abs(forwardY) < 0.000001f)
            forwardY = 0;
        const float dx = mx - cx, dy = my - cy;
        const float along = dx * forwardX + dy * forwardY;
        const float across = dx * forwardY - dy * forwardX;
        return along >= 0 && along <= length && std::abs(across) <= width * 0.5f;
    }

    bool SkillRange::InRange(uint8_t dir, float cx, float cy, float mx, float my) const
    {
        float dx = mx - cx;
        float dy = my - cy;

        switch (type)
        {
        case SkillRangeType::Circle:
        {
            float r2 = radius * radius;
            return (dx * dx + dy * dy) <= r2;
        }

        case SkillRangeType::Rectangle:
        {
            float halfWidth = width * 0.5f;

            switch (dir)
            {
            case 0:
                return (dx >= -halfWidth && dx <= halfWidth && dy >= 0 && dy <= length);
            case 1:
                return (dx >= -halfWidth && dx <= halfWidth && dy <= 0 && dy >= -length);
            case 2: 
                return (dy >= -halfWidth && dy <= halfWidth && dx <= 0 && dx >= -length);
            case 3: 
                return (dy >= -halfWidth && dy <= halfWidth && dx >= 0 && dx <= length);
            }
            return false;
        }
        case SkillRangeType::VerticalSectors:
        case SkillRangeType::HorizontalSectors:
        {
            float r2 = radius * radius;
            if ((dx * dx + dy * dy) > r2)
                return false;

            float angle = std::atan2(dy, dx) * 180.0f / std::numbers::pi_v<float>;
            if (angle < 0)
                angle += 360.0f;

            // UP, Down
            if (type == SkillRangeType::VerticalSectors)
                return (angle >= 210 && angle <= 330) || (angle >= 30 && angle <= 150);
            // RIGHT, Left
            return (angle >= 330 || angle <= 30) || (angle >= 150 && angle <= 210);
        }

        case SkillRangeType::SquareRing:
        {
            float halfOuter = outerSideLength * 0.5f;
            float halfInner = innerSideLength * 0.5f;

            // 바깥 사각형 범위 벗어나면
            if (!(dx >= -halfOuter && dx <= halfOuter && dy <= halfOuter && dy >= -halfOuter))
                return false;
            // 안쪽 빈 공간에 존재하면
            if (dx >= -halfInner && dx <= halfInner && dy <= halfInner && dy >= -halfInner)
                return false;
            return true;
        }

        default:
            return false;
        }
    }
}
