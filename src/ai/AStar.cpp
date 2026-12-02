#include "ai/AStar.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <limits>
#include <queue>
#include <vector>

#include "ai/Passability.h"
#include "world/VerticalLink.h"

namespace zl::ai {
namespace {

constexpr float kInfinity = std::numeric_limits<float>::infinity();

// 快照区域（格坐标 + 全部楼层），节点数组按 [z][y][x] 行主序索引
struct Region {
    int minX = 0;
    int minY = 0;
    int minZ = 0;
    int width = 0;
    int height = 0;
    int floors = 1;

    int IndexOf(int x, int y, int z) const {
        return ((z - minZ) * height + (y - minY)) * width + (x - minX);
    }
};

// Octile 距离：8 向可走时的最短距离（可采纳启发式）；跨层加 z 差惩罚。
float Heuristic(int dx, int dy, int dz, const AStarOptions& options) {
    const int ax = std::abs(dx);
    const int ay = std::abs(dy);
    const int diagonalSteps = std::min(ax, ay);
    const int straightSteps = std::max(ax, ay) - diagonalSteps;
    return static_cast<float>(straightSteps) +
           options.diagonalCost * static_cast<float>(diagonalSteps) +
           std::abs(dz) * options.verticalCost;
}

struct OpenNode {
    float f = 0.0f;
    float h = 0.0f;
    int x = 0;
    int y = 0;
    int z = 0;
};

// 小顶堆比较器：f 小优先；f 相同取 h 小（更贴近目标，减少平铺展开）
struct OpenNodeGreater {
    bool operator()(const OpenNode& a, const OpenNode& b) const {
        if (a.f != b.f) {
            return a.f > b.f;
        }
        return a.h > b.h;
    }
};

}  // namespace

AStarResult PlanPath(const PathSnapshot& snapshot, int sx, int sy, int gx, int gy,
                     const AStarOptions& options) {
    return PlanPath(snapshot, sx, sy, 0, gx, gy, 0, options);
}

AStarResult PlanPath(const PathSnapshot& snapshot, int sx, int sy, int sz, int gx, int gy,
                     int gz, const AStarOptions& options) {
    const auto begin = std::chrono::steady_clock::now();
    AStarResult result;

    const auto finish = [&result, begin](AStarResult::Outcome outcome) {
        result.outcome = outcome;
        const auto end = std::chrono::steady_clock::now();
        result.ms = std::chrono::duration<double, std::milli>(end - begin).count();
        return result;
    };

    // 区域外交互不可能；目标格阻挡 = 调用方未做目标校验（T7 会先纠正到相邻可走格）
    if (!core::IsValidZ(sz) || !core::IsValidZ(gz) ||
        !snapshot.InRegion(sx, sy) || !snapshot.InRegion(gx, gy)) {
        return finish(AStarResult::Outcome::Invalid);
    }
    if (snapshot.IsBlocked(gx, gy, gz)) {
        return finish(AStarResult::Outcome::Unreachable);
    }
    if (sx == gx && sy == gy && sz == gz) {
        return finish(AStarResult::Outcome::Found);
    }

    // 同层查询只分配该层（保持 M4 基线与性能）；跨层时只覆盖起终点之间的
    // 楼层，避免为 500+ 僵尸分配整栋楼的节点数组。
    const int minZ = std::min(sz, gz);
    const int maxZ = std::max(sz, gz);
    const Region region{snapshot.MinGX(), snapshot.MinGY(), minZ,
                        snapshot.MaxGX() - snapshot.MinGX() + 1,
                        snapshot.MaxGY() - snapshot.MinGY() + 1, maxZ - minZ + 1};
    const std::size_t count =
        static_cast<std::size_t>(region.width) *
        static_cast<std::size_t>(region.height) *
        static_cast<std::size_t>(region.floors);
    std::vector<float> gScore(count, kInfinity);
    std::vector<std::int32_t> cameFrom(count, -1);
    std::vector<std::uint8_t> closed(count, 0u);

    std::priority_queue<OpenNode, std::vector<OpenNode>, OpenNodeGreater> open;
    const int startIndex = region.IndexOf(sx, sy, sz);
    const float startH = Heuristic(sx - gx, sy - gy, sz - gz, options);
    gScore[static_cast<std::size_t>(startIndex)] = 0.0f;
    open.push(OpenNode{startH, startH, sx, sy, sz});

    // 8 向：E, SE, S, SW, W, NW, N, NE（后 4 个为对角）
    constexpr int kDx[8] = {1, 1, 0, -1, -1, -1, 0, 1};
    constexpr int kDy[8] = {0, 1, 1, 1, 0, -1, -1, -1};

    while (!open.empty()) {
        const OpenNode node = open.top();
        open.pop();
        const int index = region.IndexOf(node.x, node.y, node.z);
        if (closed[static_cast<std::size_t>(index)] != 0u) {
            continue;  // 惰性删除的过期节点
        }
        closed[static_cast<std::size_t>(index)] = 1u;
        ++result.expanded;

        if (node.x == gx && node.y == gy && node.z == gz) {
            // 回溯（cameFrom 存父节点的 region 索引）
            std::vector<GridCell> reversed;
            int cur = index;
            while (cur != startIndex && cur >= 0) {
                const int zIndex = cur / (region.width * region.height);
                const int rem = cur % (region.width * region.height);
                reversed.push_back(GridCell{region.minX + rem % region.width,
                                            region.minY + rem / region.width,
                                            region.minZ + zIndex});
                cur = cameFrom[static_cast<std::size_t>(cur)];
            }
            std::reverse(reversed.begin(), reversed.end());
            result.cells = std::move(reversed);
            result.cost = gScore[static_cast<std::size_t>(index)];
            return finish(AStarResult::Outcome::Found);
        }

        if (options.maxExpansions > 0 && result.expanded >= options.maxExpansions) {
            return finish(AStarResult::Outcome::BudgetExceeded);
        }

        const float nodeG = gScore[static_cast<std::size_t>(index)];
        // 同层邻居的节点索引只差 dy*width+dx，避免每邻居重复 z 乘加。
        const int rowIndex = (node.y - region.minY) * region.width +
                             (node.x - region.minX);
        for (int dir = 0; dir < 8; ++dir) {
            const int nx = node.x + kDx[dir];
            const int ny = node.y + kDy[dir];
            // 区域外/未填充/阻挡（PathSnapshot 统一判定）
            if (snapshot.IsBlocked(nx, ny, node.z)) {
                continue;
            }
            const bool diagonal = kDx[dir] != 0 && kDy[dir] != 0;
            if (diagonal && (snapshot.IsBlocked(node.x + kDx[dir], node.y, node.z) ||
                             snapshot.IsBlocked(node.x, node.y + kDy[dir], node.z))) {
                continue;  // 禁止穿角：对角移动要求两个正交邻格可走
            }
            const float tentative = nodeG + (diagonal ? options.diagonalCost : 1.0f);
            const int nextIndex =
                (node.z - region.minZ) * region.height * region.width + rowIndex +
                kDy[dir] * region.width + kDx[dir];
            if (tentative >= gScore[static_cast<std::size_t>(nextIndex)]) {
                continue;
            }
            gScore[static_cast<std::size_t>(nextIndex)] = tentative;
            cameFrom[static_cast<std::size_t>(nextIndex)] = index;
            const float h =
                Heuristic(nx - gx, ny - gy, node.z - gz, options);
            open.push(OpenNode{tentative + h, h, nx, ny, node.z});
        }

        // 垂直边只经 link；from↔to 双向，代价 link.cost。
        // 同层地图通常没有 link：跳过哈希查找，保持 M4 基线性能。
        if (snapshot.Links().empty()) {
            continue;
        }
        for (const std::uint32_t linkIndex :
             snapshot.LinkIndicesAt(node.x, node.y, node.z)) {
            const world::VerticalLink& link = snapshot.Links()[linkIndex];
            const bool atFrom = link.from.x == node.x && link.from.y == node.y &&
                                link.from.z == node.z;
            const bool atTo = link.to.x == node.x && link.to.y == node.y &&
                              link.to.z == node.z;
            if (!atFrom && !atTo) {
                continue;
            }
            const world::VerticalLinkEndpoint& target =
                atFrom ? link.to : link.from;
            if (target.z < region.minZ ||
                target.z >= region.minZ + region.floors ||
                !snapshot.InRegion(target.x, target.y) ||
                snapshot.IsBlocked(target.x, target.y, target.z) ||
                snapshot.IsBlocked(node.x, node.y, node.z)) {
                continue;
            }
            const float edgeCost =
                std::isfinite(link.cost) && link.cost > 0.0f
                    ? link.cost
                    : options.verticalCost;
            const float tentative = nodeG + edgeCost;
            const int nextIndex = region.IndexOf(target.x, target.y, target.z);
            if (tentative >= gScore[static_cast<std::size_t>(nextIndex)]) {
                continue;
            }
            gScore[static_cast<std::size_t>(nextIndex)] = tentative;
            cameFrom[static_cast<std::size_t>(nextIndex)] = index;
            const float h = Heuristic(target.x - gx, target.y - gy,
                                      target.z - gz, options);
            open.push(OpenNode{tentative + h, h, target.x, target.y, target.z});
        }
    }

    return finish(AStarResult::Outcome::Unreachable);
}

}  // namespace zl::ai
