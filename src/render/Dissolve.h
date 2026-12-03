#pragma once

// M39-T10：上层溶解（IsDissolvedSquare）的纯逻辑。
// 对齐 PZ 的“无建筑归属的上层格在玩家下方/邻格有自建地板、楼梯、solidFloor 时
// 溶解”行为；有地面房间归属的屋顶仍由 RoofCull 的 T5 规则处理。
// 不复制 PZ 的 playerIsDissolvedFlags/750ms 常量；锁与调用节奏由上层决定。

#include "render/DrawList.h"

namespace zl::render {

struct DissolveProbe {
    bool solidFloor = false;              // 上层格自身是 solidFloor
    bool playerBuiltFloor = false;        // 上层格自身/正下方是玩家自建地板
    bool stairsBelow = false;             // 正下方或 N/W/NW 邻格有楼梯
    bool neighborPlayerBuiltFloor = false;  // N/W/NW 邻格有玩家自建地板
};

// 只有“无地面房间归属”的上层才走孤儿溶解；露台/相邻建筑有 roofOwnerRoom 时保留，
// 避免 T5 的屋顶归属规则被误伤。
inline bool ShouldDissolveOrphan(const DrawItem& item, const DissolveProbe& probe,
                                 bool floorDissolve, bool dissolveOrphanStructures) {
    if (!floorDissolve || item.z <= 0 || item.roofOwnerRoom >= 0) {
        return false;
    }
    if (item.stairs) {
        return true;
    }
    if (!dissolveOrphanStructures) {
        return false;
    }
    return probe.solidFloor || probe.playerBuiltFloor || probe.stairsBelow ||
           probe.neighborPlayerBuiltFloor;
}

}  // namespace zl::render
