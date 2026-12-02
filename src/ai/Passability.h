#pragma once

#include <array>
#include <cstdint>
#include <functional>
#include <unordered_map>
#include <vector>

#include "core/Constants.h"
#include "world/VerticalLink.h"

namespace zl::world {
class Chunk;
}

namespace zl::ai {

// M4-T6/M38-T5：单 chunk 的逐层通行位图——A* 的缓存粒度。
// floors[floorIndex][ly] 的 bit lx = 1 表示阻挡；z=0 兼容旧 rows 视图。
// 数据与物理静态体同源（SquareObject::blocksMovement）；chunk 加载时构建、
// 卸载时删除（"局部重建"：只在 chunk 生命周期边界变化，不做整图重建）。
struct ChunkPassability {
    std::array<std::array<std::uint16_t, static_cast<std::size_t>(core::kChunkSize)>,
               static_cast<std::size_t>(core::kFloorCount)>
        floors{};
    // 旧 2D 调用方兼容：等价于 floors[0]；SetBlocked 会同步维护。
    std::array<std::uint16_t, static_cast<std::size_t>(core::kChunkSize)> rows{};

    bool IsBlocked(int lx, int ly) const { return IsBlocked(lx, ly, 0); }

    bool IsBlocked(int lx, int ly, int z) const {
        if (!core::IsValidZ(z) || lx < 0 || ly < 0 ||
            lx >= core::kChunkSize || ly >= core::kChunkSize) {
            return true;
        }
        const auto& floor = floors[static_cast<std::size_t>(core::FloorIndex(z))];
        return ((floor[static_cast<std::size_t>(ly)] >> lx) & 1u) != 0;
    }

    void SetBlocked(int lx, int ly) { SetBlocked(lx, ly, 0); }

    void SetBlocked(int lx, int ly, int z) {
        if (!core::IsValidZ(z) || lx < 0 || ly < 0 ||
            lx >= core::kChunkSize || ly >= core::kChunkSize) {
            return;
        }
        floors[static_cast<std::size_t>(core::FloorIndex(z))]
              [static_cast<std::size_t>(ly)] |=
            static_cast<std::uint16_t>(1u << lx);
        if (z == 0) {
            rows[static_cast<std::size_t>(ly)] |=
                static_cast<std::uint16_t>(1u << lx);
        }
    }
};

// 从已加载 chunk 生成位图（主线程调用；z≠0 层不参与地面寻路）
ChunkPassability BuildChunkPassability(const world::Chunk& chunk);

// 只读快照：后台线程 A* 的唯一数据源（构造后不再修改，可跨线程共享）。
// 覆盖 [minCX, maxCX]×[minCY, maxCY] 的 chunk 矩形；未 SetChunk 的 chunk
// 与区域外一律视为阻挡（未知区不可通行）。M38-T5 起保存逐层位图与区间内
// VerticalLink 副本；A* 线程不再访问 world 或 registry。
class PathSnapshot {
public:
    PathSnapshot(int minCX, int minCY, int maxCX, int maxCY);

    void SetChunk(int cx, int cy, const ChunkPassability& bits);
    void SetLinks(std::vector<world::VerticalLink> links);

    int MinCX() const { return m_minCX; }
    int MinCY() const { return m_minCY; }
    int MaxCX() const { return m_maxCX; }
    int MaxCY() const { return m_maxCY; }
    int MinGX() const { return m_minCX * core::kChunkSize; }
    int MinGY() const { return m_minCY * core::kChunkSize; }
    int MaxGX() const { return (m_maxCX + 1) * core::kChunkSize - 1; }
    int MaxGY() const { return (m_maxCY + 1) * core::kChunkSize - 1; }

    bool InRegion(int gx, int gy) const {
        return gx >= MinGX() && gx <= MaxGX() && gy >= MinGY() && gy <= MaxGY();
    }
    bool IsBlocked(int gx, int gy) const { return IsBlocked(gx, gy, 0); }
    bool IsBlocked(int gx, int gy, int z) const;

    const std::vector<world::VerticalLink>& Links() const { return m_links; }
    // 端点上的所有双向链接（A* 内部用索引避免复制；测试/诊断可用 LinksAt）。
    const std::vector<std::uint32_t>& LinkIndicesAt(int gx, int gy, int z) const;
    std::vector<const world::VerticalLink*> LinksAt(int gx, int gy, int z) const;

private:
    struct CellKey {
        int x = 0;
        int y = 0;
        int z = 0;
        bool operator==(const CellKey& other) const {
            return x == other.x && y == other.y && z == other.z;
        }
    };
    struct CellKeyHash {
        std::size_t operator()(const CellKey& key) const {
            const std::uint64_t x = static_cast<std::uint32_t>(key.x);
            const std::uint64_t y = static_cast<std::uint32_t>(key.y);
            const std::uint64_t z = static_cast<std::uint32_t>(key.z);
            std::uint64_t h = x * 0x9E3779B97F4A7C15ull;
            h ^= y * 0xC2B2AE3D27D4EB4Full;
            h ^= z * 0x165667B19E3779F9ull;
            h ^= h >> 33;
            h *= 0xFF51AFD7ED558CCDull;
            h ^= h >> 33;
            return static_cast<std::size_t>(h);
        }
    };

    int m_minCX = 0;
    int m_minCY = 0;
    int m_maxCX = 0;
    int m_maxCY = 0;
    int m_widthChunks = 0;
    std::vector<std::uint16_t> m_rows;  // [chunk][floor][ly] 的行位图
    std::vector<std::uint8_t> m_filled; // 每 chunk 是否已填充（0 = 全阻挡）
    std::vector<world::VerticalLink> m_links;
    std::unordered_map<CellKey, std::vector<std::uint32_t>, CellKeyHash>
        m_linkIndices;
};

// M4-T7：螺旋环搜索——返回距 (x,y) 最近的"可走"格（含自身，r=0 起逐环外扩；
// 环内按 dy、dx 升序扫描，结果确定）。maxRadius 内找不到返回 false。
// walkable 由调用方给定（点击移动：目标格校验时用 !IsSolidSquare）。
bool FindNearestWalkable(int x, int y, int maxRadius,
                         const std::function<bool(int, int)>& walkable, int* outX, int* outY);

// M38-T5：同层螺旋搜索的 z 版本；z 固定，不跨层校正。
bool FindNearestWalkable3D(
    int x, int y, int z, int maxRadius,
    const std::function<bool(int, int, int)>& walkable, int* outX, int* outY);

}  // namespace zl::ai
