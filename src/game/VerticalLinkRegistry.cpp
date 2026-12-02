#include "game/VerticalLinkRegistry.h"

#include "core/Log.h"
#include "world/Cell.h"
#include "world/Chunk.h"
#include "world/World.h"
#include "world/WorldCoords.h"

namespace zl::game {
namespace {

constexpr const char* kLogModule = "world";

const world::Chunk* LoadedChunkAt(world::World& world, int chunkX, int chunkY) {
    const world::CellCoord cellCoord{world::FloorDiv(chunkX, core::kChunksPerCell),
                                     world::FloorDiv(chunkY, core::kChunksPerCell)};
    world::Cell* cell = world.GetCell(cellCoord.cx, cellCoord.cy);
    if (cell == nullptr) {
        return nullptr;
    }
    const world::ChunkLocal local = world::ChunkLocalOf(chunkX, chunkY);
    const world::Chunk* chunk = cell->GetChunk(local.lcx, local.lcy);
    if (chunk == nullptr || chunk->State() != world::ChunkState::Loaded) {
        return nullptr;
    }
    return chunk;
}

}  // namespace

std::string VerticalLinkRegistry::EndpointKey(int x, int y, int z) {
    return std::to_string(x) + "," + std::to_string(y) + "," + std::to_string(z);
}

void VerticalLinkRegistry::Configure(std::vector<world::VerticalLink> links, bool enabled) {
    m_enabled = enabled;
    m_links = std::move(links);
    m_entries.clear();
    m_entries.reserve(m_links.size());
    m_byId.clear();
    m_byEndpoint.clear();
    m_stats = {};

    for (std::size_t i = 0; i < m_links.size(); ++i) {
        Entry entry;
        entry.link = m_links[i];
        m_entries.push_back(std::move(entry));
        m_byId.emplace(m_links[i].id, i);
        m_byEndpoint[EndpointKey(m_links[i].from.x, m_links[i].from.y, m_links[i].from.z)]
            .push_back(i);
        m_byEndpoint[EndpointKey(m_links[i].to.x, m_links[i].to.y, m_links[i].to.z)]
            .push_back(i);
    }
    m_stats.configured = static_cast<int>(m_links.size());
}

bool VerticalLinkRegistry::EndpointStandable(world::World& world,
                                             const world::VerticalLinkEndpoint& endpoint,
                                             std::string* reason) {
    const world::Chunk* chunk =
        LoadedChunkAt(world, world::ChunkOf(endpoint.x, endpoint.y).cx,
                      world::ChunkOf(endpoint.x, endpoint.y).cy);
    if (chunk == nullptr) {
        *reason = "not_loaded";
        return false;
    }
    const world::SquareLocal local = world::SquareLocalOf(endpoint.x, endpoint.y);
    const world::GridSquare& square = chunk->Square(local.lx, local.ly, endpoint.z);
    if (!square.HasFloor()) {
        *reason = "no_floor";
        return false;
    }
    for (int layer = 0; layer < world::kSquareLayerCount; ++layer) {
        for (const world::SquareObject& object :
             square.Layer(static_cast<world::SquareLayer>(layer))) {
            if (object.blocksMovement) {
                *reason = "blocked";
                return false;
            }
        }
    }
    reason->clear();
    return true;
}

void VerticalLinkRegistry::Refresh(world::World& world) {
    Stats stats;
    stats.configured = static_cast<int>(m_entries.size());

    for (Entry& entry : m_entries) {
        const LinkState previous = entry.state;
        entry.reason.clear();

        if (!m_enabled) {
            entry.state = LinkState::Disabled;
            entry.reason = "disabled";
        } else {
            std::string reason;
            const world::Chunk* fromChunk =
                LoadedChunkAt(world, world::ChunkOf(entry.link.from.x, entry.link.from.y).cx,
                              world::ChunkOf(entry.link.from.x, entry.link.from.y).cy);
            const world::Chunk* toChunk =
                LoadedChunkAt(world, world::ChunkOf(entry.link.to.x, entry.link.to.y).cx,
                              world::ChunkOf(entry.link.to.x, entry.link.to.y).cy);
            if (fromChunk == nullptr || toChunk == nullptr) {
                entry.state = LinkState::Pending;
                entry.reason = "chunk_not_loaded";
            } else if (!EndpointStandable(world, entry.link.from, &reason) ||
                       !EndpointStandable(world, entry.link.to, &reason)) {
                entry.state = LinkState::Disabled;
                entry.reason = std::move(reason);
            } else {
                entry.state = LinkState::Active;
            }
        }

        switch (entry.state) {
            case LinkState::Pending:
                ++stats.pending;
                break;
            case LinkState::Active:
                ++stats.active;
                break;
            case LinkState::Disabled:
                ++stats.disabled;
                break;
            case LinkState::Unknown:
                break;
        }

        if (entry.state != previous) {
            if (entry.state == LinkState::Active) {
                ZL_INFO(kLogModule, "verticalLink 启用: {}（{}→{}）", entry.link.id,
                        entry.link.from.z, entry.link.to.z);
            } else if (entry.state == LinkState::Disabled && m_enabled) {
                ZL_WARN(kLogModule, "verticalLink 禁用: {}（{}）", entry.link.id, entry.reason);
            }
        }
    }
    m_stats = stats;
}

const world::VerticalLink* VerticalLinkRegistry::FindById(std::string_view id) const {
    const auto it = m_byId.find(std::string(id));
    if (it == m_byId.end()) {
        return nullptr;
    }
    return &m_links[it->second];
}

const world::VerticalLink* VerticalLinkRegistry::FindActiveAt(int x, int y, int z) const {
    const auto it = m_byEndpoint.find(EndpointKey(x, y, z));
    if (it == m_byEndpoint.end()) {
        return nullptr;
    }
    for (const std::size_t index : it->second) {
        if (m_entries[index].state == LinkState::Active) {
            return &m_links[index];
        }
    }
    return nullptr;
}

bool VerticalLinkRegistry::IsActive(std::string_view id) const {
    const auto it = m_byId.find(std::string(id));
    return it != m_byId.end() && m_entries[it->second].state == LinkState::Active;
}

}  // namespace zl::game
