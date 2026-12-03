#pragma once

// M39-T7：房间可见性 alpha 的纯逻辑（对齐 PZ IsoGridSquare.renderFloorInternal /
// renderMinusFloor 的“看不到 + 房间不同 + 可见度低 → 压暗”分支）。
//
// 本项目用 FogCellState 的 current LOS + drawShade 近似 PZ 的 bCouldSee / darkMulti：
//   couldSee   = fog->visible（本帧视线可达）
//   visibility = 1 - drawShade（1=完全可见，0=记忆/黑雾）
// 玩家在室外且格属于“会遮挡玩家的建筑”时，PZ 反而保留地面（建筑墙被剖开，
// 避免室内出现空洞），因此 buildingOccludes=true 时不做房间隐藏。

#include <cstdint>

namespace zl::render {

inline bool RoomVisibilityHides(int itemRoom, int playerRoom, int z, bool couldSee,
                                float visibility, bool buildingOccludes,
                                float hideBelow) {
    if (z != 0 || itemRoom < 0 || itemRoom == playerRoom) {
        return false;
    }
    if (buildingOccludes || couldSee) {
        return false;
    }
    return visibility < hideBelow;
}

}  // namespace zl::render
