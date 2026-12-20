module;
#include <cmath>
#include <cstddef>
#include <cstdint>

export module Core.World.Map;
import <algorithm>;
import <array>;
import <limits>;

export namespace Core::WorldMap {
#include "../Data/Generated/WorldMap.inc"

    static_assert(Width > 0 && Height > 0 && TileSize > 0.0f);

    namespace Detail {
        inline bool IsWalkableTile(int x, int y, const decltype(WalkableBits)& bits) {
            if (x < 0 || y < 0 || x >= Width || y >= Height)
                return false;
            const auto index = static_cast<std::size_t>(y) * Width + x;
            return (bits[index / 64] & (uint64_t{1} << (index % 64))) != 0;
        }

        inline bool InBounds(float x, float y) {
            return std::isfinite(x) && std::isfinite(y)
                && x >= OriginX && y >= OriginY
                && static_cast<double>(x) < OriginX + static_cast<double>(Width) * TileSize
                && static_cast<double>(y) < OriginY + static_cast<double>(Height) * TileSize;
        }

        // 닫힌 선분은 끝점을 포함해 내부 격자선 양쪽 타일에 모두 닿는다.
        // 월드 최솟값 바깥 이웃은 무시하고, 최댓값 자체는 범위 밖으로 본다.
        inline bool IsWalkableEndpoint(double x, double y, const decltype(WalkableBits)& bits) {
            const int tileX = static_cast<int>(std::floor(x));
            const int tileY = static_cast<int>(std::floor(y));
            const bool touchesLeft = tileX > 0 && x == tileX;
            const bool touchesBelow = tileY > 0 && y == tileY;
            return IsWalkableTile(tileX, tileY, bits)
                && (!touchesLeft || IsWalkableTile(tileX - 1, tileY, bits))
                && (!touchesBelow || IsWalkableTile(tileX, tileY - 1, bits))
                && (!touchesLeft || !touchesBelow || IsWalkableTile(tileX - 1, tileY - 1, bits));
        }

        inline bool CanTraverse(float fromX, float fromY, float toX, float toY,
            const decltype(WalkableBits)& bits) {
            if (!InBounds(fromX, fromY) || !InBounds(toX, toY))
                return false;
            const double startX = (static_cast<double>(fromX) - OriginX) / TileSize;
            const double startY = (static_cast<double>(fromY) - OriginY) / TileSize;
            const double endX = (static_cast<double>(toX) - OriginX) / TileSize;
            const double endY = (static_cast<double>(toY) - OriginY) / TileSize;
            if (!IsWalkableEndpoint(startX, startY, bits) || !IsWalkableEndpoint(endX, endY, bits))
                return false;

            int x = static_cast<int>(std::floor(startX));
            int y = static_cast<int>(std::floor(startY));
            const double dx = endX - startX;
            const double dy = endY - startY;
            const int stepX = (dx > 0) - (dx < 0);
            const int stepY = (dy > 0) - (dy < 0);
            const double infinity = (std::numeric_limits<double>::infinity)();
            const double deltaX = stepX == 0 ? infinity : 1.0 / std::abs(dx);
            const double deltaY = stepY == 0 ? infinity : 1.0 / std::abs(dy);
            double crossingX = stepX == 0 ? infinity : ((stepX > 0 ? x + 1.0 : x) - startX) / dx;
            double crossingY = stepY == 0 ? infinity : ((stepY > 0 ? y + 1.0 : y) - startY) / dy;
            const bool followsVerticalEdge = stepX == 0 && x > 0 && startX == x;
            const bool followsHorizontalEdge = stepY == 0 && y > 0 && startY == y;

            // 끝점은 따로 검사했으므로 t == 1 이전의 경계만 넘는다.
            while (crossingX < 1.0 || crossingY < 1.0) {
                if (std::abs(crossingX - crossingY) <= 1e-12) {
                    // 대각선 이동은 맞닿은 두 막힌 타일 사이를 지나갈 수 없다.
                    if (!IsWalkableTile(x + stepX, y, bits) || !IsWalkableTile(x, y + stepY, bits))
                        return false;
                    x += stepX;
                    y += stepY;
                    crossingX += deltaX;
                    crossingY += deltaY;
                }
                else if (crossingX < crossingY) {
                    x += stepX;
                    crossingX += deltaX;
                }
                else {
                    y += stepY;
                    crossingY += deltaY;
                }
                if (!IsWalkableTile(x, y, bits)
                    || (followsVerticalEdge && !IsWalkableTile(x - 1, y, bits))
                    || (followsHorizontalEdge && !IsWalkableTile(x, y - 1, bits)))
                    return false;
            }
            return true;
        }
    }

    // 이동 판정용 세밀한 타일은 Zone·Cell AOI 격자와 별개다.
    inline bool IsWalkable(float x, float y) {
        if (!Detail::InBounds(x, y))
            return false;
        return Detail::IsWalkableTile(static_cast<int>(std::floor((static_cast<double>(x) - OriginX) / TileSize)),
            static_cast<int>(std::floor((static_cast<double>(y) - OriginY) / TileSize)), WalkableBits);
    }

    // 타일 경계에 멈춰 있는 위치에도 닫힌 선분의 끝점 규칙을 그대로 적용한다.
    inline bool CanStandAt(float x, float y) {
        if (!Detail::InBounds(x, y))
            return false;
        return Detail::IsWalkableEndpoint((static_cast<double>(x) - OriginX) / TileSize,
            (static_cast<double>(y) - OriginY) / TileSize, WalkableBits);
    }

    inline bool CanTraverse(float fromX, float fromY, float toX, float toY) {
        return Detail::CanTraverse(fromX, fromY, toX, toY, WalkableBits);
    }

    // 경계가 겹치는 구간에서는 바깥 가장자리에 닿을 때까지 현재 Zone이 소유한다.
    inline uint16_t FindTransitionZone(uint16_t sourceZoneID, float x, float y) {
        if (sourceZoneID == 0 || sourceZoneID > Zones.size() || !Detail::InBounds(x, y))
            return 0;
        const auto& source = Zones[sourceZoneID - 1];
        const float minX = source.originX + source.localBounds.x;
        const float minY = source.originY + source.localBounds.y;
        const int dx = (x >= minX + source.localBounds.width) - (x <= minX);
        const int dy = (y >= minY + source.localBounds.height) - (y <= minY);
        const int column = std::clamp(source.column + dx, 0, ZoneColumns - 1);
        const int row = std::clamp(source.row + dy, 0, ZoneRows - 1);
        if (column == source.column && row == source.row)
            return 0;
        for (std::size_t i = 0; i < source.neighborIds.size(); ++i) {
            const auto id = source.neighborIds[i];
            if (id <= 0 || static_cast<std::size_t>(id) > Zones.size())
                continue;
            const auto& neighbor = Zones[id - 1];
            if (neighbor.column == column && neighbor.row == row) {
                if (column != source.column && row != source.row && !source.directCrossings[i])
                    return 0;
                return static_cast<uint16_t>(id);
            }
        }
        return 0;
    }
}
