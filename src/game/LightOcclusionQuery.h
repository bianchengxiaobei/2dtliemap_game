#pragma once

// M37-T7/T8/T9：把世界墙层转换为光源局部遮挡图与窗光锚点。
// 墙格/关闭门阻挡；manifest 声明 window 的墙格可透光，按配置衰减。
// 只读世界静态层，不写存档/复制，不参与玩法感知（感知仍走 LightPerception）。

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <vector>

#include "game/AssetProvider.h"
#include "game/WorldQueries.h"
#include "render/LightOcclusion.h"
#include "world/GridSquare.h"
#include "world/World.h"

namespace zl::game {

inline render::LightCellOccluder LightOccluderAt(world::World& world,
                                                const AssetProvider& assets,
                                                int wx, int wy, int z) {
    const world::ChunkCoord cc = world::ChunkOf(wx, wy);
    const world::Chunk* chunk = FindChunkInWorld(world, cc.cx, cc.cy);
    if (chunk == nullptr || chunk->State() != world::ChunkState::Loaded) {
        return render::LightCellOccluder::Wall;
    }
    const world::SquareLocal local = world::SquareLocalOf(wx, wy);
    const world::GridSquare& square = chunk->Square(local.lx, local.ly, z);
    render::LightCellOccluder window = render::LightCellOccluder::Clear;
    for (const world::SquareObject& object : square.Layer(world::SquareLayer::Wall)) {
        if (assets.IsWindow(object.sprite)) {
            const render::LightCellOccluder kind =
                render::LightWindowOccluderForName(object.sprite);
            if (window == render::LightCellOccluder::Clear) {
                window = kind;
            } else if (window != kind) {
                window = render::LightCellOccluder::Window;
            }
            continue;
        }
        if (object.blocksMovement) {
            return render::LightCellOccluder::Wall;
        }
    }
    return window;
}

inline int WindowLightRoomIdAt(world::World& world, int wx, int wy, int z) {
    const world::ChunkCoord cc = world::ChunkOf(wx, wy);
    const world::Chunk* chunk = FindChunkInWorld(world, cc.cx, cc.cy);
    if (chunk == nullptr || chunk->State() != world::ChunkState::Loaded) {
        return -1;
    }
    const world::SquareLocal local = world::SquareLocalOf(wx, wy);
    return chunk->Square(local.lx, local.ly, z).RoomId();
}

inline std::vector<render::WindowLightAnchor> CollectWindowLightAnchors(
    world::World& world, const AssetProvider& assets, int minX, int minY,
    int maxX, int maxY, int z) {
    std::vector<render::WindowLightAnchor> anchors;
    if (maxX < minX || maxY < minY) {
        return anchors;
    }
    for (int wy = minY; wy <= maxY; ++wy) {
        for (int wx = minX; wx <= maxX; ++wx) {
            const world::ChunkCoord cc = world::ChunkOf(wx, wy);
            const world::Chunk* chunk = FindChunkInWorld(world, cc.cx, cc.cy);
            if (chunk == nullptr || chunk->State() != world::ChunkState::Loaded) {
                continue;
            }
            const world::SquareLocal local = world::SquareLocalOf(wx, wy);
            const world::GridSquare& square = chunk->Square(local.lx, local.ly, z);
            bool north = false;
            bool west = false;
            bool blocked = false;
            for (const world::SquareObject& object : square.Layer(world::SquareLayer::Wall)) {
                if (assets.IsWindow(object.sprite)) {
                    const render::LightCellOccluder kind =
                        render::LightWindowOccluderForName(object.sprite);
                    north = north || kind == render::LightCellOccluder::WindowNorth;
                    west = west || kind == render::LightCellOccluder::WindowWest;
                    continue;
                }
                blocked = blocked || object.blocksMovement;
            }
            if (blocked) {
                continue;
            }
            if (north) {
                if (WindowLightRoomIdAt(world, wx, wy - 1, z) >= 0) {
                    anchors.push_back({static_cast<float>(wx) + 0.5f,
                                       static_cast<float>(wy) + 0.5f, z, 0.0f,
                                       -1.0f, true});
                }
                if (WindowLightRoomIdAt(world, wx, wy + 1, z) >= 0) {
                    anchors.push_back({static_cast<float>(wx) + 0.5f,
                                       static_cast<float>(wy) + 0.5f, z, 0.0f,
                                       1.0f, true});
                }
            }
            if (west) {
                if (WindowLightRoomIdAt(world, wx - 1, wy, z) >= 0) {
                    anchors.push_back({static_cast<float>(wx) + 0.5f,
                                       static_cast<float>(wy) + 0.5f, z, -1.0f,
                                       0.0f, false});
                }
                if (WindowLightRoomIdAt(world, wx + 1, wy, z) >= 0) {
                    anchors.push_back({static_cast<float>(wx) + 0.5f,
                                       static_cast<float>(wy) + 0.5f, z, 1.0f,
                                       0.0f, false});
                }
            }
        }
    }
    return anchors;
}

// M39-T1：按矩形范围一次性构建逐格遮挡图，供逐格光照批量复用。
inline render::LightOccluderGrid BuildLightOccluderGridForBounds(
    world::World& world, const AssetProvider& assets, int minX, int minY,
    int maxX, int maxY, int z) {
    render::LightOccluderGrid grid;
    if (maxX < minX || maxY < minY) {
        return grid;
    }
    grid.Init(minX, minY, maxX - minX + 1, maxY - minY + 1);
    for (int wy = minY; wy <= maxY; ++wy) {
        for (int wx = minX; wx <= maxX; ++wx) {
            grid.SetCell(wx, wy, LightOccluderAt(world, assets, wx, wy, z));
        }
    }
    return grid;
}

inline render::LightOccluderGrid BuildLightOccluderGrid(
    world::World& world, const AssetProvider& assets, float centerX,
    float centerY, int z, float radius, float maxRadius = 32.0f) {
    render::LightOccluderGrid grid;
    if (!(radius > 0.0f) || !std::isfinite(radius)) {
        return grid;
    }
    radius = std::min(radius, std::max(1.0f, maxRadius));
    const int minX = static_cast<int>(std::floor(centerX - radius)) - 1;
    const int maxX = static_cast<int>(std::ceil(centerX + radius)) + 1;
    const int minY = static_cast<int>(std::floor(centerY - radius)) - 1;
    const int maxY = static_cast<int>(std::ceil(centerY + radius)) + 1;
    grid.Init(minX, minY, maxX - minX + 1, maxY - minY + 1);
    for (int wy = minY; wy <= maxY; ++wy) {
        for (int wx = minX; wx <= maxX; ++wx) {
            grid.SetCell(wx, wy, LightOccluderAt(world, assets, wx, wy, z));
        }
    }
    return grid;
}

}  // namespace zl::game
