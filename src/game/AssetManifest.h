#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

namespace zl::game {

// M36-T2：逻辑名级别的可选剖切元数据（与 provider 绑定并列）。
// edges 位：1=N 面，2=W 面；0 表示该资源不可剖。
struct AssetCutawayMeta {
    enum class Style : std::uint8_t {
        Full = 0,
        Top = 1,
        Left = 2,
        Right = 3,
    };

    std::uint8_t edges = 0;
    Style style = Style::Full;

    bool Empty() const { return edges == 0; }
};

// 解析 logical.<name>.cutaway；非法时返回 false（out->edges=0），由调用方告警并忽略。
bool ParseCutawayMeta(const nlohmann::json& node, AssetCutawayMeta* out,
                      std::string* error = nullptr);

// M39-T5：逻辑名级别的可选绘制分流元数据（与 provider 绑定并列）。
// 对齐 PZ SpriteModel：solidfloor / renderLayer==1 进地面批；alwaysDraw 低层保留。
// 未声明时用默认值（false / 0 / false），未知字段忽略。
struct AssetRenderPassMeta {
    bool solidFloor = false;
    int renderLayer = 0;
    bool alwaysDraw = false;
    // M39-T6：附着边（N=1/W=2/S=4/E=8）；S/E 进 renderMinusFloor 第二遍。
    std::uint8_t attachedEdges = 0;
    // M39-T9：墙体光照/剖切特例（PZ NoWallLighting / GarageDoor 近似）。
    bool noWallLighting = false;
    bool garageDoor = false;
};

// 解析 logical.<name> 节点下的可选 solidFloor（兼容 solidfloor）/renderLayer/alwaysDraw/
// attachedN|S|E|W。字段缺失视为默认；类型非法返回 false 并写 error，由调用方告警并忽略。
bool ParseRenderPassMeta(const nlohmann::json& node, AssetRenderPassMeta* out,
                         std::string* error = nullptr);

// 节点是否声明了任一 M39-T5/T6 绘制分流字段（避免调用方漏掉 attached* 键）。
inline bool HasRenderPassMetaFields(const nlohmann::json& node) {
    return node.contains("solidFloor") || node.contains("solidfloor") ||
           node.contains("renderLayer") || node.contains("alwaysDraw") ||
           node.contains("attachedN") || node.contains("attachedS") ||
           node.contains("attachedE") || node.contains("attachedW") ||
           node.contains("noWallLighting") || node.contains("garageDoor");
}

struct AssetManifestMergeStats {
    int manifestsLoaded = 0;
    int manifestsSkipped = 0;
    int bindingsAdded = 0;
    int bindingsSkipped = 0;
};

bool LoadMergedAssetManifest(
    const std::filesystem::path& basePath,
    const std::vector<std::filesystem::path>& modPaths,
    nlohmann::json* out,
    AssetManifestMergeStats* stats = nullptr,
    std::string* error = nullptr);

}  // namespace zl::game
