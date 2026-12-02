#pragma once

#include <functional>

namespace zl::ecs {
class EcsWorld;
}

namespace zl::characters {

// M4-T3：Velocity → 位移（docs/00 §6.1 固定链：PhysicsSyncSystem 之前）。
// 有 RigidBody 的实体：把 Velocity 写给物理体（积分在 Bullet step 内完成，
// PhysicsSyncSystem 回读位置）；无 RigidBody：直接积分 Position（简单/无物理实体）。
class MovementSystem {
public:
    // M38-T3：目标格是否有可站立地板（x,y,z）。未配置时保持旧行为。
    // 仅用于楼层边缘保护；墙/家具碰撞仍由 Bullet 和 A* 负责。
    using WalkableQuery = std::function<bool(int, int, int)>;

    void SetWalkableQuery(WalkableQuery query);

    void Update(ecs::EcsWorld& world, float dt);

private:
    WalkableQuery m_walkable;
};

}  // namespace zl::characters
