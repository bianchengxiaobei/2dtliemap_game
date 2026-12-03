#pragma once

#include <algorithm>
#include <cstdint>

#include "core/Constants.h"

namespace zl::render {

inline constexpr float kFloorBelowAlpha = 0.45f;
inline constexpr float kFloorAboveAlpha = 0.35f;

struct FloorView {
    int playerZ = 0;
    int minZ = 0;
    int maxZ = 0;
    int currentZ = 0;

    bool Contains(int z) const { return z >= minZ && z <= maxZ; }
    bool IsCurrent(int z) const { return z == currentZ; }
};

inline FloorView VisibleFloors(int playerZ, bool indoor, int below, int above,
                               bool basement = false,
                               bool basementEnabled = true) {
    const int highest = core::kMaxZ - 1;
    const int lowest = basementEnabled ? core::kMinZ : 0;
    FloorView view;
    view.playerZ = playerZ;
    view.currentZ = std::clamp(playerZ, lowest, highest);
    const int lower = std::max(0, below);
    if (basement || playerZ < lowest) {
        view.minZ = std::max(lowest, view.currentZ - lower);
        view.maxZ = view.currentZ;
        return view;
    }
    int upper = std::max(0, above);
    if (indoor) {
        upper = std::min(upper, 1);
    }
    // 地下室只在玩家进入后显示；站在地面时不透过 z=0 看到负层。
    view.minZ = std::max(std::max(lowest, 0), view.currentZ - lower);
    view.maxZ = std::min(highest, view.currentZ + upper);
    if (view.minZ > view.maxZ) {
        view.minZ = view.maxZ;
    }
    return view;
}

inline FloorView AllFloors(int playerZ, bool basementEnabled = true) {
    FloorView view;
    view.playerZ = playerZ;
    view.currentZ = std::clamp(playerZ, basementEnabled ? core::kMinZ : 0,
                               core::kMaxZ - 1);
    view.minZ = basementEnabled ? core::kMinZ : 0;
    view.maxZ = core::kMaxZ - 1;
    return view;
}

// M39-T10：用已加载 chunk 的 maxLevel 收窄渲染上限；玩家当前层始终保留，
// 避免 chunk 数据缺失时把玩家自身楼层裁掉。
inline FloorView ClampFloorsToMaxLevel(FloorView view, int maxLevel) {
    if (maxLevel < core::kMinZ) {
        return view;
    }
    const int clamped = std::clamp(maxLevel, core::kMinZ, core::kMaxZ - 1);
    view.maxZ = std::max(view.currentZ, std::min(view.maxZ, clamped));
    view.minZ = std::min(view.minZ, view.maxZ);
    return view;
}

inline float FloorAlphaFor(int z, int playerZ, float belowAlpha = kFloorBelowAlpha,
                           float aboveAlpha = kFloorAboveAlpha) {
    if (z == playerZ) {
        return 1.0f;
    }
    const float alpha = z < playerZ ? belowAlpha : aboveAlpha;
    return std::clamp(alpha, 0.0f, 1.0f);
}

inline std::uint32_t ApplyFloorAlpha(std::uint32_t color, int z, int playerZ,
                                     float belowAlpha = kFloorBelowAlpha,
                                     float aboveAlpha = kFloorAboveAlpha) {
    const std::uint32_t sourceAlpha = color >> 24;
    const std::uint32_t alpha = static_cast<std::uint32_t>(
        static_cast<float>(sourceAlpha) *
            FloorAlphaFor(z, playerZ, belowAlpha, aboveAlpha) +
        0.5f);
    return (std::min(alpha, 255u) << 24) | (color & 0x00FFFFFFu);
}

inline int VisibleWeatherFogLayerCount(const FloorView& view) {
    int count = 0;
    for (int z = 0; z < 2; ++z) {
        if (view.Contains(z)) {
            ++count;
        }
    }
    return count;
}

}  // namespace zl::render
