#include "ai/Passability.h"

#include <algorithm>
#include <cstdlib>

#include "world/Chunk.h"
#include "world/GridSquare.h"
#include "world/WorldCoords.h"

namespace zl::ai {
namespace {

// M38-T5：z>0 必须有可站立面；楼梯对象只作为端点例外（与 WorldQueries 同语义）。
bool HasStandableFloorForAi(const world::GridSquare& square, int z) {
    if (z == 0 || square.HasFloor()) {
        return true;
    }
    for (int layer = 0; layer < world::kSquareLayerCount; ++layer) {
        for (const world::SquareObject& object :
             square.Layer(static_cast<world::SquareLayer>(layer))) {
            if (object.sprite.starts_with("object.stairs_")) {
                return true;
            }
        }
    }
    return false;
}

bool SquareBlocks(const world::GridSquare& square) {
    for (int layer = 0; layer < world::kSquareLayerCount; ++layer) {
        for (const world::SquareObject& object :
             square.Layer(static_cast<world::SquareLayer>(layer))) {
            if (object.blocksMovement) {
                return true;
            }
        }
    }
    return false;
}

}  // namespace

ChunkPassability BuildChunkPassability(const world::Chunk& chunk) {
    ChunkPassability out;
    for (int z = core::kMinZ; z < core::kMaxZ; ++z) {
        for (int ly = 0; ly < core::kChunkSize; ++ly) {
            for (int lx = 0; lx < core::kChunkSize; ++lx) {
                const world::GridSquare& square = chunk.Square(lx, ly, z);
                if (!HasStandableFloorForAi(square, z) || SquareBlocks(square)) {
                    out.SetBlocked(lx, ly, z);
                }
            }
        }
    }
    return out;
}

PathSnapshot::PathSnapshot(int minCX, int minCY, int maxCX, int maxCY)
    : m_minCX(minCX), m_minCY(minCY), m_maxCX(maxCX), m_maxCY(maxCY),
      m_widthChunks(maxCX - minCX + 1) {
    const std::size_t chunks = static_cast<std::size_t>(m_widthChunks) *
                               static_cast<std::size_t>(maxCY - minCY + 1);
    m_rows.assign(chunks * core::kFloorCount * core::kChunkSize, 0u);
    m_filled.assign(chunks, 0u);
}

void PathSnapshot::SetChunk(int cx, int cy, const ChunkPassability& bits) {
    if (cx < m_minCX || cx > m_maxCX || cy < m_minCY || cy > m_maxCY) {
        return;
    }
    const std::size_t chunkIndex =
        static_cast<std::size_t>((cy - m_minCY) * m_widthChunks + (cx - m_minCX));
    m_filled[chunkIndex] = 1u;
    for (int z = core::kMinZ; z < core::kMaxZ; ++z) {
        const std::size_t floorBase =
            (chunkIndex * core::kFloorCount +
             static_cast<std::size_t>(core::FloorIndex(z))) *
            core::kChunkSize;
        const auto& floor =
            bits.floors[static_cast<std::size_t>(core::FloorIndex(z))];
        for (int ly = 0; ly < core::kChunkSize; ++ly) {
            m_rows[floorBase + static_cast<std::size_t>(ly)] =
                floor[static_cast<std::size_t>(ly)];
        }
    }
}

void PathSnapshot::SetLinks(std::vector<world::VerticalLink> links) {
    m_links = std::move(links);
    m_linkIndices.clear();
    for (std::size_t i = 0; i < m_links.size(); ++i) {
        const world::VerticalLink& link = m_links[i];
        if (!InRegion(link.from.x, link.from.y) ||
            !InRegion(link.to.x, link.to.y)) {
            continue;
        }
        const std::uint32_t index = static_cast<std::uint32_t>(i);
        m_linkIndices[CellKey{link.from.x, link.from.y, link.from.z}].push_back(index);
        m_linkIndices[CellKey{link.to.x, link.to.y, link.to.z}].push_back(index);
    }
}

bool PathSnapshot::IsBlocked(int gx, int gy, int z) const {
    if (!core::IsValidZ(z)) {
        return true;
    }
    const world::ChunkCoord chunk = world::ChunkOf(gx, gy);
    if (chunk.cx < m_minCX || chunk.cx > m_maxCX || chunk.cy < m_minCY ||
        chunk.cy > m_maxCY) {
        return true;
    }
    const std::size_t chunkIndex =
        static_cast<std::size_t>((chunk.cy - m_minCY) * m_widthChunks +
                                 (chunk.cx - m_minCX));
    if (m_filled[chunkIndex] == 0u) {
        return true;
    }
    const world::SquareLocal local = world::SquareLocalOf(gx, gy);
    const std::size_t base =
        (chunkIndex * core::kFloorCount +
         static_cast<std::size_t>(core::FloorIndex(z))) *
        core::kChunkSize;
    const std::uint16_t row = m_rows[base + static_cast<std::size_t>(local.ly)];
    return ((row >> local.lx) & 1u) != 0;
}

const std::vector<std::uint32_t>& PathSnapshot::LinkIndicesAt(int gx, int gy,
                                                              int z) const {
    static const std::vector<std::uint32_t> kEmpty;
    const auto it = m_linkIndices.find(CellKey{gx, gy, z});
    return it == m_linkIndices.end() ? kEmpty : it->second;
}

std::vector<const world::VerticalLink*> PathSnapshot::LinksAt(int gx, int gy,
                                                              int z) const {
    std::vector<const world::VerticalLink*> result;
    for (const std::uint32_t index : LinkIndicesAt(gx, gy, z)) {
        result.push_back(&m_links[index]);
    }
    return result;
}

bool FindNearestWalkable(int x, int y, int maxRadius,
                         const std::function<bool(int, int)>& walkable, int* outX, int* outY) {
    for (int radius = 0; radius <= maxRadius; ++radius) {
        for (int dy = -radius; dy <= radius; ++dy) {
            for (int dx = -radius; dx <= radius; ++dx) {
                if (std::max(std::abs(dx), std::abs(dy)) != radius) {
                    continue;
                }
                if (walkable(x + dx, y + dy)) {
                    *outX = x + dx;
                    *outY = y + dy;
                    return true;
                }
            }
        }
    }
    return false;
}

bool FindNearestWalkable3D(
    int x, int y, int z, int maxRadius,
    const std::function<bool(int, int, int)>& walkable, int* outX, int* outY) {
    for (int radius = 0; radius <= maxRadius; ++radius) {
        for (int dy = -radius; dy <= radius; ++dy) {
            for (int dx = -radius; dx <= radius; ++dx) {
                if (std::max(std::abs(dx), std::abs(dy)) != radius) {
                    continue;
                }
                if (walkable(x + dx, y + dy, z)) {
                    *outX = x + dx;
                    *outY = y + dy;
                    return true;
                }
            }
        }
    }
    return false;
}

}  // namespace zl::ai
