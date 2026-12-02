#include "characters/systems/MovementSystem.h"

#include <algorithm>
#include <cmath>
#include <utility>

#include <btBulletDynamicsCommon.h>

#include "characters/components/CharacterComponents.h"
#include "characters/components/CombatComponents.h"
#include "ecs/EcsWorld.h"
#include "ecs/components/CommonComponents.h"
#include "ecs/components/PhysicsComponents.h"

namespace zl::characters {

void MovementSystem::SetWalkableQuery(WalkableQuery query) {
    m_walkable = std::move(query);
}

void MovementSystem::Update(ecs::EcsWorld& world, float dt) {
    entt::registry& registry = world.Registry();
    registry.view<ecs::Position, ecs::Velocity>().each(
        [&](const ecs::Entity e, ecs::Position& position, ecs::Velocity& velocity) {
            // M4-T4：有 MoveIntent（输入/AI 意图）时先落到 Velocity——意图本 tick 生效
            if (const auto* intent = registry.try_get<ecs::MoveIntent>(e); intent != nullptr) {
                velocity.x = intent->x;
                velocity.y = intent->y;
            }
            if (registry.all_of<ecs::PlayerTag>(e)) {
                if (const auto* needs = registry.try_get<ecs::Needs>(e); needs != nullptr) {
                    const float scale = std::clamp(needs->moveScale, 0.05f, 1.0f);
                    velocity.x *= scale;
                    velocity.y *= scale;
                }
                if (const auto* pain = registry.try_get<ecs::Pain>(e); pain != nullptr) {
                    const float scale = std::clamp(pain->moveScale, 0.05f, 1.0f);
                    velocity.x *= scale;
                    velocity.y *= scale;
                }
                if (const auto* armor = registry.try_get<ecs::DamageResist>(e);
                    armor != nullptr) {
                    const float scale = std::clamp(armor->moveScale, 0.5f, 1.0f);
                    velocity.x *= scale;
                    velocity.y *= scale;
                }
                if (const auto* climate = registry.try_get<ecs::Climate>(e);
                    climate != nullptr) {
                    const float scale = std::clamp(climate->moveScale, 0.05f, 1.0f);
                    velocity.x *= scale;
                    velocity.y *= scale;
                }
                if (const auto* stealth = registry.try_get<ecs::StealthState>(e);
                    stealth != nullptr && stealth->crouched) {
                    const float scale =
                        std::isfinite(stealth->speedScale)
                            ? std::clamp(stealth->speedScale, 0.1f, 1.0f)
                            : 1.0f;
                    velocity.x *= scale;
                    velocity.y *= scale;
                }
            }
            // M38-T3：楼层边缘保护。目标格没有可站立地板时按轴停步，
            // 避免角色只靠墙/碰撞体而走出楼板。未配置查询时行为不变。
            if (m_walkable && dt > 0.0f &&
                (velocity.x != 0.0f || velocity.y != 0.0f)) {
                const int cellX = static_cast<int>(std::floor(position.x));
                const int cellY = static_cast<int>(std::floor(position.y));
                const int nextX =
                    static_cast<int>(std::floor(position.x + velocity.x * dt));
                const int nextY =
                    static_cast<int>(std::floor(position.y + velocity.y * dt));
                if (!m_walkable(nextX, nextY, position.z)) {
                    const bool canMoveX = m_walkable(nextX, cellY, position.z);
                    const bool canMoveY = m_walkable(cellX, nextY, position.z);
                    if (!canMoveX) {
                        velocity.x = 0.0f;
                    }
                    if (!canMoveY) {
                        velocity.y = 0.0f;
                    }
                }
            }

            const auto* rigid = registry.try_get<ecs::RigidBody>(e);
            if (rigid != nullptr && rigid->body != nullptr) {
                // 物理实体：速度交给 Bullet（XY 平面；z 锁死不参与运动）
                rigid->body->activate();
                rigid->body->setLinearVelocity(btVector3(velocity.x, velocity.y, 0.0f));
            } else {
                // 无物理实体：简单积分
                position.x += velocity.x * dt;
                position.y += velocity.y * dt;
            }
        });
}

}  // namespace zl::characters
