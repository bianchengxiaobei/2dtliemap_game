#include "world/VerticalLink.h"

#include <cmath>
#include <cstdlib>

namespace zl::world {
namespace {

bool Fail(std::string* reason, const char* value) {
    if (reason != nullptr) {
        *reason = value;
    }
    return false;
}

}  // namespace

VerticalLinkBounds VerticalLinkBoundsForChunks(int chunkX0, int chunkY0, int chunksX,
                                               int chunksY) {
    VerticalLinkBounds bounds;
    bounds.minX = chunkX0 * core::kChunkSize;
    bounds.minY = chunkY0 * core::kChunkSize;
    bounds.maxX = (chunkX0 + chunksX) * core::kChunkSize;
    bounds.maxY = (chunkY0 + chunksY) * core::kChunkSize;
    return bounds;
}

bool IsValidVerticalLinkId(std::string_view id) {
    if (id.empty() || id.size() > static_cast<std::size_t>(kVerticalLinkIdMaxLength)) {
        return false;
    }
    for (const char ch : id) {
        const bool valid = (ch >= 'A' && ch <= 'Z') || (ch >= 'a' && ch <= 'z') ||
                           (ch >= '0' && ch <= '9') || ch == '_' || ch == '.' || ch == '-';
        if (!valid) {
            return false;
        }
    }
    return true;
}

std::optional<VerticalLinkFacing> ParseVerticalLinkFacing(std::string_view text) {
    if (text == "north") {
        return VerticalLinkFacing::North;
    }
    if (text == "west") {
        return VerticalLinkFacing::West;
    }
    return std::nullopt;
}

const char* ToString(VerticalLinkFacing facing) {
    switch (facing) {
        case VerticalLinkFacing::North:
            return "north";
        case VerticalLinkFacing::West:
            return "west";
    }
    return "unknown";
}

bool ValidateVerticalLink(const VerticalLink& link, const VerticalLinkBounds& bounds,
                          std::string* reason) {
    if (!IsValidVerticalLinkId(link.id)) {
        return Fail(reason, "invalid_id");
    }

    if (link.facing != VerticalLinkFacing::North &&
        link.facing != VerticalLinkFacing::West) {
        return Fail(reason, "invalid_facing");
    }

    if (!core::IsValidZ(link.from.z)) {
        return Fail(reason, "from_z");
    }
    if (!core::IsValidZ(link.to.z)) {
        return Fail(reason, "to_z");
    }

    if (link.from.x < bounds.minX || link.from.x >= bounds.maxX ||
        link.from.y < bounds.minY || link.from.y >= bounds.maxY) {
        return Fail(reason, "from_bounds");
    }
    if (link.to.x < bounds.minX || link.to.x >= bounds.maxX ||
        link.to.y < bounds.minY || link.to.y >= bounds.maxY) {
        return Fail(reason, "to_bounds");
    }

    const long long dx = static_cast<long long>(link.from.x) - link.to.x;
    const long long dy = static_cast<long long>(link.from.y) - link.to.y;
    if (std::llabs(dx) + std::llabs(dy) != 1) {
        return Fail(reason, "adjacency");
    }
    const int dz = link.to.z - link.from.z;
    if (dz != 1 && dz != -1) {
        return Fail(reason, "floor_delta");
    }

    if (!std::isfinite(link.triggerRadius) ||
        link.triggerRadius < kVerticalLinkMinTriggerRadius ||
        link.triggerRadius > kVerticalLinkMaxTriggerRadius) {
        return Fail(reason, "trigger_radius");
    }
    if (!std::isfinite(link.cost) || link.cost < kVerticalLinkMinCost ||
        link.cost > kVerticalLinkMaxCost) {
        return Fail(reason, "cost");
    }
    if (!std::isfinite(link.durationSeconds) ||
        link.durationSeconds < kVerticalLinkMinDurationSeconds ||
        link.durationSeconds > kVerticalLinkMaxDurationSeconds) {
        return Fail(reason, "duration");
    }

    if (reason != nullptr) {
        reason->clear();
    }
    return true;
}

}  // namespace zl::world
