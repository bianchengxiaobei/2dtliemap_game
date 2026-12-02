#include "game/VerticalTraversalSystem.h"

#include <algorithm>
#include <cmath>

#include <btBulletDynamicsCommon.h>

#include "ai/components/AiComponents.h"
#include "characters/components/CharacterComponents.h"
#include "characters/components/CombatComponents.h"
#include "core/Log.h"
#include "ecs/EcsWorld.h"
#include "ecs/components/CommonComponents.h"
#include "ecs/components/PhysicsComponents.h"
#include "game/VerticalLinkRegistry.h"
#include "game/VerticalTraversal.h"
#include "game/WorldQueries.h"
#include "physics/PhysicsWorld.h"
#include "world/World.h"

namespace zl::game {
namespace {

constexpr const char* kLogModule = "world";
constexpr float kCompletionCooldownSeconds = 0.35f;

bool IsDyingOrDead(entt::registry& registry, ecs::Entity entity) {
    if (registry.any_of<ecs::Dying>(entity)) {
        return true;
    }
    const auto* health = registry.try_get<ecs::Health>(entity);
    return health != nullptr && health->current <= 0.0f;
}

bool IsInterrupted(entt::registry& registry, ecs::Entity entity) {
    if (IsDyingOrDead(registry, entity)) {
        return true;
    }
    const auto* hit = registry.try_get<ecs::HitReaction>(entity);
    return hit != nullptr && hit->staggerLeft > 0.0f;
}

void ClearMovement(entt::registry& registry, ecs::Entity entity) {
    if (auto* intent = registry.try_get<ecs::MoveIntent>(entity);
        intent != nullptr) {
        intent->x = 0.0f;
        intent->y = 0.0f;
    }
    if (auto* velocity = registry.try_get<ecs::Velocity>(entity);
        velocity != nullptr) {
        velocity->x = 0.0f;
        velocity->y = 0.0f;
    }
    if (auto* rigid = registry.try_get<ecs::RigidBody>(entity);
        rigid != nullptr && rigid->body != nullptr) {
        rigid->body->setLinearVelocity(btVector3(0.0f, 0.0f, 0.0f));
    }
}

void CancelPath(entt::registry& registry, ecs::Entity entity) {
    if (auto* request = registry.try_get<ecs::PathRequest>(entity);
        request != nullptr) {
        request->newRequest = false;
        request->queryId = 0;
        request->state = ecs::PathStatus::None;
    }
    if (auto* follow = registry.try_get<ecs::PathFollow>(entity);
        follow != nullptr) {
        follow->waypoints.clear();
        follow->index = 0;
        follow->status = ecs::PathStatus::None;
    }
}

void FinishTraversal(ecs::EcsWorld& world, ecs::Entity entity,
                     ecs::VerticalTraversal& traversal, bool atTarget,
                     const VerticalTraversalSystem::Context& context,
                     const char* reason) {
    entt::registry& registry = world.Registry();
    bool useTarget = atTarget;
    if (useTarget && context.world != nullptr) {
        const int targetX = static_cast<int>(std::floor(traversal.toX));
        const int targetY = static_cast<int>(std::floor(traversal.toY));
        if (IsSquareBlocked(*context.world, targetX, targetY, traversal.toZ)) {
            useTarget = false;
        }
    }

    const float x = useTarget ? traversal.toX : traversal.fromX;
    const float y = useTarget ? traversal.toY : traversal.fromY;
    const int z = useTarget ? traversal.toZ : traversal.fromZ;
    if (auto* position = registry.try_get<ecs::Position>(entity);
        position != nullptr) {
        position->x = x;
        position->y = y;
        position->z = z;
    }
    if (context.physics != nullptr) {
        if (auto* rigid = registry.try_get<ecs::RigidBody>(entity);
            rigid != nullptr && rigid->body != nullptr) {
            context.physics->TeleportBody(rigid->body, x, y, z);
        }
    }
    ClearMovement(registry, entity);
    if (!traversal.resumePath || reason != nullptr) {
        CancelPath(registry, entity);
    }
    traversal.active = false;
    traversal.progress = 0.0f;
    traversal.cooldown = kCompletionCooldownSeconds;
    traversal.resumePath = false;
    ZL_INFO(kLogModule, "楼梯过渡完成：{} 落点 z={}，格 ({:.1f}, {:.1f}){}",
            traversal.linkId, z, static_cast<double>(x), static_cast<double>(y),
            useTarget ? "" : "（回退起点）");
    if (reason != nullptr && *reason != '\0') {
        ZL_WARN(kLogModule, "楼梯过渡中断：{}（{}）", traversal.linkId, reason);
    }
}

}  // namespace

void VerticalTraversalSystem::Update(ecs::EcsWorld& ecs, float dt,
                                     const Context& context) {
    entt::registry& registry = ecs.Registry();
    const float step = std::max(0.0f, dt);

    registry.view<ecs::Position, ecs::VerticalTraversal>().each(
        [&](const ecs::Entity entity, ecs::Position&,
            ecs::VerticalTraversal& traversal) {
            if (!traversal.active) {
                traversal.cooldown = std::max(0.0f, traversal.cooldown - step);
                return;
            }

            ClearMovement(registry, entity);
            traversal.progress += step;
            const bool blocked = registry.any_of<ecs::VerticalTraversalBlocked>(entity);
            const bool interrupted = IsInterrupted(registry, entity);
            if (blocked || interrupted) {
                const bool nearTarget =
                    VerticalTraversalProgress(traversal) >= 0.5f;
                FinishTraversal(ecs, entity, traversal, nearTarget, context,
                                blocked ? "blocked"
                                        : IsDyingOrDead(registry, entity) ? "dead"
                                                                          : "hit");
                return;
            }
            if (traversal.duration <= 0.0f ||
                traversal.progress >= traversal.duration) {
                FinishTraversal(ecs, entity, traversal, true, context, nullptr);
            }
        });

    if (context.links == nullptr || context.world == nullptr ||
        !context.stairsEnabled) {
        return;
    }

    // M38-T5：PathFollow 在下一 waypoint 跨层时写强制请求；这里不要求
    // PlayerTag/MoveIntent，AI 与玩家共用同一权威过渡。请求失败只清 pending，
    // PathFollow 下一 tick 会在到达端点后重试。
    registry.view<ecs::Position, ecs::VerticalTraversalRequest>().each(
        [&](const ecs::Entity entity, const ecs::Position& position,
            ecs::VerticalTraversalRequest& request) {
            if (!request.pending) {
                return;
            }
            auto* traversal = registry.try_get<ecs::VerticalTraversal>(entity);
            if (traversal != nullptr &&
                (traversal->active || traversal->cooldown > 0.0f)) {
                return;
            }
            if (registry.any_of<ecs::VerticalTraversalBlocked,
                                ecs::VehicleOccupant>(entity) ||
                IsInterrupted(registry, entity)) {
                request.pending = false;
                request.resumePath = false;
                return;
            }

            VerticalTraversalStartInput input;
            input.force = true;
            input.autoStairs = context.autoStairs;
            input.stairsEnabled = context.stairsEnabled;
            input.triggerRadius = context.triggerRadius;
            input.transitionSeconds = context.transitionSeconds;
            const std::optional<VerticalTraversalStart> start =
                TryStartVerticalTraversal(*context.links, *context.world,
                                           position, input);
            request.pending = false;
            if (!start.has_value()) {
                request.resumePath = false;
                return;
            }

            ecs::VerticalTraversal& active =
                traversal != nullptr
                    ? *traversal
                    : registry.emplace<ecs::VerticalTraversal>(entity);
            const world::VerticalLinkEndpoint& from =
                start->reversed ? start->link->to : start->link->from;
            const world::VerticalLinkEndpoint& to =
                start->reversed ? start->link->from : start->link->to;
            active.linkId = start->link->id;
            active.fromX = static_cast<float>(from.x) + 0.5f;
            active.fromY = static_cast<float>(from.y) + 0.5f;
            active.toX = static_cast<float>(to.x) + 0.5f;
            active.toY = static_cast<float>(to.y) + 0.5f;
            active.fromZ = from.z;
            active.toZ = to.z;
            active.progress = 0.0f;
            active.duration = start->duration;
            active.cooldown = 0.0f;
            active.active = true;
            active.resumePath = request.resumePath;
            request.resumePath = false;

            ClearMovement(registry, entity);
            if (!active.resumePath) {
                CancelPath(registry, entity);
            }
            ZL_INFO(kLogModule, "楼梯过渡开始：{}（{}→{}，{:.0f}ms，寻路续行={}）",
                    active.linkId, active.fromZ, active.toZ,
                    static_cast<double>(active.duration * 1000.0f),
                    active.resumePath ? "是" : "否");
        });

    registry.view<ecs::PlayerTag, ecs::Position, ecs::MoveIntent>().each(
        [&](const ecs::Entity entity, const ecs::Position& position,
            ecs::MoveIntent& intent) {
            auto* traversal = registry.try_get<ecs::VerticalTraversal>(entity);
            if (traversal != nullptr &&
                (traversal->active || traversal->cooldown > 0.0f)) {
                return;
            }
            if (registry.any_of<ecs::VerticalTraversalBlocked,
                                ecs::VehicleOccupant>(entity) ||
                IsInterrupted(registry, entity)) {
                return;
            }

            bool force = false;
            if (auto* request =
                    registry.try_get<ecs::VerticalTraversalRequest>(entity);
                request != nullptr) {
                force = request->pending;
                request->pending = false;
            }
            if (!context.autoStairs && !force) {
                return;
            }

            VerticalTraversalStartInput input;
            input.moveX = intent.x;
            input.moveY = intent.y;
            input.force = force;
            input.autoStairs = context.autoStairs;
            input.stairsEnabled = context.stairsEnabled;
            input.triggerRadius = context.triggerRadius;
            input.transitionSeconds = context.transitionSeconds;
            const std::optional<VerticalTraversalStart> start =
                TryStartVerticalTraversal(*context.links, *context.world,
                                           position, input);
            if (!start.has_value()) {
                return;
            }

            ecs::VerticalTraversal& active =
                traversal != nullptr
                    ? *traversal
                    : registry.emplace<ecs::VerticalTraversal>(entity);
            const world::VerticalLinkEndpoint& from =
                start->reversed ? start->link->to : start->link->from;
            const world::VerticalLinkEndpoint& to =
                start->reversed ? start->link->from : start->link->to;
            active.linkId = start->link->id;
            active.fromX = static_cast<float>(from.x) + 0.5f;
            active.fromY = static_cast<float>(from.y) + 0.5f;
            active.toX = static_cast<float>(to.x) + 0.5f;
            active.toY = static_cast<float>(to.y) + 0.5f;
            active.fromZ = from.z;
            active.toZ = to.z;
            active.progress = 0.0f;
            active.duration = start->duration;
            active.cooldown = 0.0f;
            active.active = true;
            active.resumePath = false;

            ClearMovement(registry, entity);
            CancelPath(registry, entity);
            ZL_INFO(kLogModule, "楼梯过渡开始：{}（{}→{}，{:.0f}ms）",
                    active.linkId, active.fromZ, active.toZ,
                    static_cast<double>(active.duration * 1000.0f));
        });
}

}  // namespace zl::game
