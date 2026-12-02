#include "game/VerticalTraversal.h"

#include <algorithm>
#include <cmath>

#include "game/VerticalLinkRegistry.h"
#include "game/WorldQueries.h"

namespace zl::game {
namespace {

constexpr float kDirectionDotThreshold = 0.5f;
constexpr float kDefaultValueEpsilon = 0.0001f;

float EndpointDistanceSq(const ecs::Position& position,
                         const world::VerticalLinkEndpoint& endpoint) {
    const float dx = position.x - (static_cast<float>(endpoint.x) + 0.5f);
    const float dy = position.y - (static_cast<float>(endpoint.y) + 0.5f);
    return dx * dx + dy * dy;
}

float EffectiveTriggerRadius(const world::VerticalLink& link, float fallback) {
    if (std::abs(link.triggerRadius - world::kVerticalLinkDefaultTriggerRadius) <=
            kDefaultValueEpsilon &&
        fallback > 0.0f) {
        return fallback;
    }
    return link.triggerRadius;
}

float EffectiveDuration(const world::VerticalLink& link,
                        const VerticalTraversalStartInput& input) {
    if (std::abs(link.durationSeconds -
                 world::kVerticalLinkDefaultDurationSeconds) <=
            kDefaultValueEpsilon &&
        input.transitionSeconds > 0.0f) {
        return input.transitionSeconds;
    }
    return link.durationSeconds;
}

}  // namespace

std::optional<world::VerticalLinkEndpoint> ResolveVerticalClickGoal(
    const VerticalLinkRegistry& links, int cellX, int cellY, int z) {
    const world::VerticalLink* link = links.FindActiveAt(cellX, cellY, z);
    if (link == nullptr) {
        return std::nullopt;
    }
    const bool atFrom = link->from.x == cellX && link->from.y == cellY &&
                        link->from.z == z;
    const bool atTo = link->to.x == cellX && link->to.y == cellY &&
                      link->to.z == z;
    if (!atFrom && !atTo) {
        return std::nullopt;
    }
    const world::VerticalLinkEndpoint& other = atFrom ? link->to : link->from;
    if (!core::IsValidZ(other.z) || other.z == z) {
        return std::nullopt;
    }
    return other;
}

std::optional<VerticalTraversalStart> TryStartVerticalTraversal(
    const VerticalLinkRegistry& links, world::World& world,
    const ecs::Position& position, const VerticalTraversalStartInput& input,
    std::string* reason) {
    const auto fail = [reason](const char* text) {
        if (reason != nullptr) {
            *reason = text;
        }
        return std::nullopt;
    };

    if (!input.stairsEnabled) {
        return fail("stairs_disabled");
    }
    if (!core::IsValidZ(position.z)) {
        return fail("invalid_z");
    }

    const int cellX = static_cast<int>(std::floor(position.x));
    const int cellY = static_cast<int>(std::floor(position.y));
    const world::VerticalLink* link = links.FindActiveAt(cellX, cellY, position.z);
    if (link == nullptr) {
        return fail("no_active_link");
    }

    const bool atFrom = link->from.x == cellX && link->from.y == cellY &&
                        link->from.z == position.z;
    const bool atTo = link->to.x == cellX && link->to.y == cellY &&
                      link->to.z == position.z;
    if (!atFrom && !atTo) {
        return fail("not_endpoint");
    }

    const world::VerticalLinkEndpoint& source = atFrom ? link->from : link->to;
    const world::VerticalLinkEndpoint& target = atFrom ? link->to : link->from;
    const float triggerRadius = EffectiveTriggerRadius(*link, input.triggerRadius);
    if (!std::isfinite(triggerRadius) || triggerRadius <= 0.0f) {
        return fail("bad_trigger_radius");
    }
    if (EndpointDistanceSq(position, source) > triggerRadius * triggerRadius) {
        return fail("out_of_trigger_radius");
    }

    if (!input.force) {
        if (!input.autoStairs) {
            return fail("manual_required");
        }
        const float moveLength =
            std::hypot(input.moveX, input.moveY);
        if (!std::isfinite(moveLength) || moveLength <= kDefaultValueEpsilon) {
            return fail("no_input");
        }
        const float targetDx = static_cast<float>(target.x - source.x);
        const float targetDy = static_cast<float>(target.y - source.y);
        const float targetLength = std::hypot(targetDx, targetDy);
        if (targetLength <= kDefaultValueEpsilon) {
            return fail("empty_link");
        }
        const float dot =
            (input.moveX * targetDx + input.moveY * targetDy) /
            (moveLength * targetLength);
        if (dot < kDirectionDotThreshold) {
            return fail("wrong_direction");
        }
    }

    if (IsSquareBlocked(world, target.x, target.y, target.z)) {
        return fail("target_blocked");
    }

    const float duration = EffectiveDuration(*link, input);
    if (!std::isfinite(duration) || duration <= 0.0f) {
        return fail("bad_duration");
    }

    if (reason != nullptr) {
        reason->clear();
    }
    VerticalTraversalStart result;
    result.link = link;
    result.reversed = atTo;
    result.triggerRadius = triggerRadius;
    result.duration = duration;
    return result;
}

float VerticalTraversalProgress(const ecs::VerticalTraversal& traversal) {
    if (!traversal.active || traversal.duration <= 0.0f) {
        return traversal.active ? 1.0f : 0.0f;
    }
    return std::clamp(traversal.progress / traversal.duration, 0.0f, 1.0f);
}

namespace {

float SmoothStep(float value) {
    const float t = std::clamp(value, 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

float VisualX(const ecs::VerticalTraversal& traversal, float smooth) {
    return traversal.fromX + (traversal.toX - traversal.fromX) * smooth;
}

}  // namespace

float VerticalVisualX(const ecs::VerticalTraversal& traversal) {
    return VisualX(traversal, SmoothStep(VerticalTraversalProgress(traversal)));
}

float VerticalVisualY(const ecs::VerticalTraversal& traversal) {
    const float smooth =
        SmoothStep(VerticalTraversalProgress(traversal));
    return traversal.fromY + (traversal.toY - traversal.fromY) * smooth;
}

float VerticalVisualZ(const ecs::VerticalTraversal& traversal) {
    const float smooth =
        SmoothStep(VerticalTraversalProgress(traversal));
    return static_cast<float>(traversal.fromZ) +
           static_cast<float>(traversal.toZ - traversal.fromZ) * smooth;
}

}  // namespace zl::game
