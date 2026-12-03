#pragma once

// M39-T8：逐格相机遮挡剔除的纯逻辑（对齐 PZ IsoCell.CullFullyOccludedSquares 的
// “完全落在前墙阴影里就不画”主路径）。
//
// 本项目没有 PZ 的 visionMatrix，改用逐格雾结果近似：
//   hasFog  = 该层有本帧雾数据（未更新的层保守不剔除）
//   visible = 本帧视线可达
//   seen    = 曾经见过（保留记忆几何，避免缺块）
//   cutaway = 该格正在剖切/被揭示，不能剔除
// 只有“有雾数据 + 当前不可见 + 从未见过 + 非剖切”才视为完全遮挡。

namespace zl::render {

inline bool SquareFullyOccluded(bool hasFog, bool visible, bool seen, bool cutaway) {
    return hasFog && !visible && !seen && !cutaway;
}

}  // namespace zl::render
