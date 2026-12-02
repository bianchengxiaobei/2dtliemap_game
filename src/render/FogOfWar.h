#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <vector>

#include "core/Constants.h"
#include "render/LightOcclusion.h"

namespace zl::render {

struct FogCellState {
    bool seen = false;
    bool visible = false;
    float shade = 1.0f;
    float drawShade = 1.0f;
    float light = 0.0f;
};

inline std::uint64_t FogCellKey(int x, int y, int z = 0) {
    const int index = core::IsValidZ(z) ? core::FloorIndex(z) : 0;
    return (static_cast<std::uint64_t>(static_cast<std::uint8_t>(index)) << 56U) |
           (static_cast<std::uint64_t>(static_cast<std::uint32_t>(x) &
                                       0x0FFFFFFFu)
            << 28U) |
           static_cast<std::uint64_t>(static_cast<std::uint32_t>(y) &
                                      0x0FFFFFFFu);
}

enum class FogLayerUpdate {
    Skip,
    MemoryOnly,
    Full,
};

inline FogLayerUpdate FogLayerUpdateFor(int layerZ, int playerZ,
                                        bool layerVisible,
                                        bool verticalFov) {
    if (!layerVisible) {
        return FogLayerUpdate::Skip;
    }
    if (layerZ == playerZ) {
        return FogLayerUpdate::Full;
    }
    return verticalFov ? FogLayerUpdate::MemoryOnly : FogLayerUpdate::Skip;
}

inline bool LightReachesFloor(int lightZ, int floorZ) {
    return lightZ == floorZ;
}

inline bool WeatherFogLayerEnabled(int layerZ, int playerZ,
                                   bool verticalWeatherFog) {
    if (layerZ < 0) {
        return false;
    }
    return verticalWeatherFog || layerZ == playerZ;
}

struct FogLayerState {
    int minX = 0;
    int minY = 0;
    int width = 0;
    int height = 0;
    std::size_t visibleCount = 0;
    std::vector<FogCellState> cells;

    bool Empty() const {
        return width <= 0 || height <= 0 || cells.empty();
    }

    void Clear() {
        minX = 0;
        minY = 0;
        width = 0;
        height = 0;
        visibleCount = 0;
        cells.clear();
    }

    void Reset(int newMinX, int newMinY, int newWidth, int newHeight) {
        minX = newMinX;
        minY = newMinY;
        width = std::max(0, newWidth);
        height = std::max(0, newHeight);
        visibleCount = 0;
        cells.assign(static_cast<std::size_t>(width) *
                         static_cast<std::size_t>(height),
                     {});
    }

    FogCellState* At(int x, int y) {
        if (x < minX || y < minY || x >= minX + width ||
            y >= minY + height) {
            return nullptr;
        }
        const std::size_t index =
            static_cast<std::size_t>(y - minY) *
                static_cast<std::size_t>(width) +
            static_cast<std::size_t>(x - minX);
        return index < cells.size() ? &cells[index] : nullptr;
    }

    const FogCellState* At(int x, int y) const {
        if (x < minX || y < minY || x >= minX + width ||
            y >= minY + height) {
            return nullptr;
        }
        const std::size_t index =
            static_cast<std::size_t>(y - minY) *
                static_cast<std::size_t>(width) +
            static_cast<std::size_t>(x - minX);
        return index < cells.size() ? &cells[index] : nullptr;
    }
};

inline bool FogConeContains(float forwardX, float forwardY, float dx, float dy,
                            float minDot = 0.2f) {
    const float lengthSq = dx * dx + dy * dy;
    if (lengthSq <= 2.0f * 2.0f) {
        return true;
    }
    const float forwardLengthSq = forwardX * forwardX + forwardY * forwardY;
    if (!(forwardLengthSq > 0.0001f)) {
        return true;
    }
    const float invLength = 1.0f / std::sqrt(lengthSq);
    const float invForward = 1.0f / std::sqrt(forwardLengthSq);
    const float dot = (forwardX * dx + forwardY * dy) * invLength * invForward;
    return dot >= std::clamp(minDot, -1.0f, 1.0f);
}

inline float FogShadeFor(bool seen, bool lineOfSight, bool inVisionCone,
                         float ambient) {
    if (!seen) {
        return 1.0f;
    }
    if (!lineOfSight) {
        const float memory = std::clamp(ambient, 0.0f, 1.0f) * 0.5f;
        return std::clamp(1.0f - memory, 0.08f, 0.96f);
    }
    return inVisionCone ? 0.0f : 0.25f;
}

inline bool FogRayVisible(const LightOccluderGrid* grid, float originX,
                          float originY, float targetX, float targetY,
                          bool targetBlocks) {
    const float dx = targetX - originX;
    const float dy = targetY - originY;
    const float distance = std::sqrt(dx * dx + dy * dy);
    if (!(distance > 0.001f) || !std::isfinite(distance)) {
        return true;
    }
    if (grid == nullptr || grid->Empty()) {
        return true;
    }
    const LightRayHit hit = CastLightRay(grid, originX, originY, dx / distance,
                                         dy / distance, distance, 1.0f);
    const float tolerance = targetBlocks ? 0.8f : 0.05f;
    return hit.distance >= distance - tolerance;
}

}  // namespace zl::render
