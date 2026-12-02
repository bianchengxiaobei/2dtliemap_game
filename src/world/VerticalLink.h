#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

#include "core/Constants.h"

namespace zl::world {

// M38-T2：map.json 的 verticalLinks 纯数据契约。
// 一端是低层格，另一端是相邻一格的高层格；楼梯本身双向，facing 只决定外观。
inline constexpr int kVerticalLinkIdMaxLength = 64;
inline constexpr float kVerticalLinkDefaultTriggerRadius = 0.35f;
inline constexpr float kVerticalLinkMinTriggerRadius = 0.15f;
inline constexpr float kVerticalLinkMaxTriggerRadius = 0.45f;
inline constexpr float kVerticalLinkDefaultCost = 1.6f;
inline constexpr float kVerticalLinkMinCost = 1.0f;
inline constexpr float kVerticalLinkMaxCost = 4.0f;
inline constexpr float kVerticalLinkDefaultDurationSeconds = 0.7f;
inline constexpr float kVerticalLinkMinDurationSeconds = 0.25f;
inline constexpr float kVerticalLinkMaxDurationSeconds = 2.0f;

enum class VerticalLinkFacing : std::uint8_t {
    North = 0,
    West = 1,
};

struct VerticalLinkEndpoint {
    int x = 0;
    int y = 0;
    int z = 0;
};

struct VerticalLink {
    std::string id;
    VerticalLinkEndpoint from;
    VerticalLinkEndpoint to;
    VerticalLinkFacing facing = VerticalLinkFacing::North;
    float triggerRadius = kVerticalLinkDefaultTriggerRadius;
    float cost = kVerticalLinkDefaultCost;
    float durationSeconds = kVerticalLinkDefaultDurationSeconds;
};

// 世界格边界（max 为 exclusive）。
struct VerticalLinkBounds {
    int minX = 0;
    int minY = 0;
    int maxX = 0;
    int maxY = 0;
};

VerticalLinkBounds VerticalLinkBoundsForChunks(int chunkX0, int chunkY0, int chunksX,
                                               int chunksY);

bool IsValidVerticalLinkId(std::string_view id);
std::optional<VerticalLinkFacing> ParseVerticalLinkFacing(std::string_view text);
const char* ToString(VerticalLinkFacing facing);

// 只校验数据本身；两端地板/阻挡需要 chunk Loaded 后由 VerticalLinkRegistry 检查。
bool ValidateVerticalLink(const VerticalLink& link, const VerticalLinkBounds& bounds,
                          std::string* reason = nullptr);

}  // namespace zl::world
