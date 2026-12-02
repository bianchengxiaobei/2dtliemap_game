#pragma once

#include <optional>
#include <string>

#include "characters/components/CharacterComponents.h"
#include "ecs/components/CommonComponents.h"
#include "world/VerticalLink.h"

namespace zl::world {
class World;
}

namespace zl::game {

class VerticalLinkRegistry;

struct VerticalTraversalStartInput {
    float moveX = 0.0f;
    float moveY = 0.0f;
    bool force = false;
    bool autoStairs = true;
    bool stairsEnabled = true;
    float triggerRadius = 0.35f;
    float transitionSeconds = 0.7f;
};

struct VerticalTraversalStart {
    const world::VerticalLink* link = nullptr;
    bool reversed = false;
    float triggerRadius = 0.0f;
    float duration = 0.0f;
};

std::optional<VerticalTraversalStart> TryStartVerticalTraversal(
    const VerticalLinkRegistry& links, world::World& world,
    const ecs::Position& position, const VerticalTraversalStartInput& input,
    std::string* reason = nullptr);

// M38-T5：点击楼梯端点时返回链接另一端；普通格返回 nullopt。
std::optional<world::VerticalLinkEndpoint> ResolveVerticalClickGoal(
    const VerticalLinkRegistry& links, int cellX, int cellY, int z);

float VerticalTraversalProgress(const ecs::VerticalTraversal& traversal);
float VerticalVisualX(const ecs::VerticalTraversal& traversal);
float VerticalVisualY(const ecs::VerticalTraversal& traversal);
float VerticalVisualZ(const ecs::VerticalTraversal& traversal);

}  // namespace zl::game
