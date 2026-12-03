#pragma once

#include <array>
#include <cstdint>
#include <string_view>

#include <bgfx/bgfx.h>

#include "render/IsoMath.h"
#include "world/GridSquare.h"

namespace zl::render {

// M39-T5/T6：PZ 的绘制分组（IsoGridSquare.renderFloor / renderMinusFloor）。
//   Floor      = solidfloor 或 renderLayer==1 的地面精灵，进 stage0 地面批；
//   MinusFloor = 贴地装饰（本项目先覆盖 Mark 层），在同 z 的普通对象/实体之前；
//   Deferred   = 倒地/尸体（PZ bOnFloor/prone），在普通角色之前；
//   Normal     = 墙/家具/物品/站立角色，保持原画家序；
//   SouthEast  = 附着南/东墙的对象，在普通角色之后（PZ renderMinusFloor 第二遍）。
enum class RenderPass : std::uint8_t {
    Floor = 0,
    MinusFloor = 1,
    Deferred = 2,
    Normal = 3,
    SouthEast = 4,
};

// M39-T6：manifest attachedN/S/E/W 位（N=1、W=2，与 cutaway 一致；S=4、E=8）。
inline constexpr std::uint8_t kAttachedNorth = 1u;
inline constexpr std::uint8_t kAttachedWest = 2u;
inline constexpr std::uint8_t kAttachedSouth = 4u;
inline constexpr std::uint8_t kAttachedEast = 8u;

inline bool AttachedOnSouthOrEast(std::uint8_t edges) {
    return (edges & (kAttachedSouth | kAttachedEast)) != 0u;
}

// 逻辑名后缀推断（本项目约定）：_h=水平墙/北边，_v=垂直墙/西边。
// 例如 wall.window_h / object.door_open_v；命中后仍以 manifest attached* 为准。
inline std::uint8_t InferAttachedEdgesFromLogicalName(std::string_view name) {
    if (name.size() >= 2) {
        const std::string_view suffix = name.substr(name.size() - 2);
        if (suffix == "_h") {
            return kAttachedNorth;
        }
        if (suffix == "_v") {
            return kAttachedWest;
        }
    }
    return 0;
}

// 分类纯函数（manifest 的 solidFloor/renderLayer/attached* 由调用方查好传入）。
// renderMinusFloor=false 时完全退回 M38：仅 Floor 层进地面批，Mark/S·E 不再单独分组。
inline RenderPass ClassifyWorldRenderPass(int layer, bool solidFloor, int renderLayer,
                                          std::uint8_t attachedEdges,
                                          bool renderMinusFloor,
                                          bool southEastWallPass) {
    const int floorLayer = static_cast<int>(world::SquareLayer::Floor);
    const int markLayer = static_cast<int>(world::SquareLayer::Mark);
    if (!renderMinusFloor) {
        return layer == floorLayer ? RenderPass::Floor : RenderPass::Normal;
    }
    if (layer == floorLayer || solidFloor || renderLayer == 1) {
        return RenderPass::Floor;
    }
    if (southEastWallPass && AttachedOnSouthOrEast(attachedEdges)) {
        return RenderPass::SouthEast;
    }
    if (layer == markLayer) {
        return RenderPass::MinusFloor;
    }
    return RenderPass::Normal;
}

// PZ `z < maxZ && !alwaysDraw` 的近似：只在开启 renderMinusFloor 且垂直剔除时，
// 跳过玩家当前层以下的对象（地面精灵例外）；alwaysDraw 结构保留。
inline bool SkipLowerFloorObject(RenderPass pass, int z, int currentZ, bool alwaysDraw,
                                 bool enabled) {
    return enabled && pass != RenderPass::Floor && z < currentZ && !alwaysDraw;
}

// M4-T2：painter 绘制项抽成公共类型（世界对象 + ECS 实体共用一份列表与排序）。
// 收集两段（对齐 PZ SpriteRenderer 批处理思路）：
//    stage 0 = z=0 地面批（互不遮挡，按纹理分批，1~3 个 drawcall）；
//    stage 1 = 其余一切（含实体高度精灵），全局画家序。
struct DrawItem {
    bgfx::TextureHandle texture = BGFX_INVALID_HANDLE;
    SpriteRect rect;
    float u0 = 0.0f;
    float v0 = 0.0f;
    float u1 = 0.0f;
    float v1 = 0.0f;
    uint32_t color = 0xffffffff;
    int stage = 0;  // 0=地面批，1=对象批
    int z = 0;
    int floorRelative = 0;
    bool currentFloor = false;
    int diag = 0;  // x + y（画家序主轴）
    int gx = 0;
    int layer = 0;            // 同格绘制层序（世界层 0..kSquareLayerCount-1，实体在更上层）
    RenderPass renderPass = RenderPass::Normal;  // M39-T5/T6：地面/贴地/延迟/普通/东南
    std::uint8_t attachedEdges = 0;  // M39-T6：附着边（N=1/W=2/S=4/E=8）
    bool deferred = false;           // M39-T6：倒地/尸体延迟通道
    bool alwaysDraw = false;  // M39-T5：manifest 声明；低层剔除时保留
    uint64_t tieBreaker = 0;  // 同格同层决胜（实体用 StableId，保证确定性；世界对象为 0）
    // M14-T10：该对象所属地面格（z=0）的房间 ID；室内剖切只用它匹配当前房间，
    // 不参与排序，也不写入存档/复制负载。
    int roomId = -1;
    // M36-T5：z≥1 世界对象（楼板/墙等）与它们归属的 z=0 地面房间。
    // 屋顶归属用于只隐藏玩家所在/被遮挡建筑的上层，避免误删相邻建筑/露台。
    bool isRoof = false;
    int roofOwnerRoom = -1;
    // M36-T6：manifest 声明为植被（树/高草）；遮挡玩家时压平/淡化，不回写世界。
    bool foliage = false;
    // M39-T9：PZ IsCutawaySquare 的 thumpable/fencing 与墙体光照特例。
    bool playerBuilt = false;
    bool thumpable = false;
    bool fencing = false;
    bool noWallLighting = false;
    bool garageDoor = false;
    // M39-T10：solidFloor / 楼梯 / 玩家自建地板用于上层溶解。
    bool solidFloor = false;
    bool stairs = false;
    // M39-T12：角色/载具阴影标记（渲染期可选椭圆阴影）。
    bool character = false;
    bool vehicle = false;
    // M14-T10 对齐 PZ：墙体已按 cutaway 遮罩裁切（只保留顶部），
    // 不再参与整块淡出，渲染收尾阶段据此跳过。
    bool cutawayTrimmed = false;
    // M36-T2：manifest 声明的可剖边（1=N，2=W）与风格（0=full/1=top/2=left/3=right）。
    // 0 表示该资源不可剖（门/栅栏/木结构等），不参与方向裁切。
    std::uint8_t cutawayEdges = 0;
    std::uint8_t cutawayStyle = 0;
    // M39-T2：地板逐顶点光照（仅运行时；顺序对应 DrawQuadGradient 的 TL/TR/BL/BR）。
    // vertexLit=false 时继续用 color 走 DrawSprite，保证旧路径逐字节回退。
    bool vertexLit = false;
    std::array<std::uint32_t, 4> cornerColor{0xffffffffu, 0xffffffffu,
                                             0xffffffffu, 0xffffffffu};
};

// 全局画家序（唯一排序入口）：stage → z → pass → diag → gx → layer → tieBreaker
// M12-T3：stage 0 全是 z=0 地面块，互不遮挡；先按纹理聚簇，减少多图集下的状态切换。
// M39-T5：pass 让贴地装饰（MinusFloor）在同 z 的普通对象/实体之前，避免盖住脚部。
inline bool DrawItemLess(const DrawItem& a, const DrawItem& b) {
    if (a.stage != b.stage) {
        return a.stage < b.stage;
    }
    if (a.stage == 0 && a.texture.idx != b.texture.idx) {
        return a.texture.idx < b.texture.idx;
    }
    if (a.z != b.z) {
        return a.z < b.z;
    }
    if (a.renderPass != b.renderPass) {
        return a.renderPass < b.renderPass;
    }
    if (a.diag != b.diag) {
        return a.diag < b.diag;
    }
    if (a.gx != b.gx) {
        return a.gx < b.gx;
    }
    if (a.layer != b.layer) {
        return a.layer < b.layer;
    }
    return a.tieBreaker < b.tieBreaker;
}

// 稳定哈希（变体选取；同输入每帧恒定 → 不闪烁）。
// 世界对象用 (wx, wy, 层枚举)；实体用 StableId（移动不换帧）。
inline uint32_t HashPick(int x, int y, uint32_t salt) {
    uint32_t h = static_cast<uint32_t>(x) * 73856093u ^ static_cast<uint32_t>(y) * 19349663u ^
                 salt * 83492791u;
    h ^= h >> 13;
    h *= 0x5bd1e995u;
    h ^= h >> 15;
    return h;
}

inline uint32_t HashPick(uint64_t key, uint32_t salt) {
    uint64_t h = key * 0x9E3779B97F4A7C15ull + salt * 0xC2B2AE3D27D4EB4Full;
    h ^= h >> 33;
    h *= 0xFF51AFD7ED558CCDull;
    h ^= h >> 33;
    return static_cast<uint32_t>(h);
}

}  // namespace zl::render
