#pragma once

namespace zl::ecs {
class EcsWorld;
}

namespace zl::physics {
class PhysicsWorld;
}

namespace zl::world {
class World;
}

namespace zl::game {

class VerticalLinkRegistry;

class VerticalTraversalSystem {
public:
    struct Context {
        VerticalLinkRegistry* links = nullptr;
        world::World* world = nullptr;
        physics::PhysicsWorld* physics = nullptr;
        bool stairsEnabled = true;
        bool autoStairs = true;
        float triggerRadius = 0.35f;
        float transitionSeconds = 0.7f;
    };

    void Update(ecs::EcsWorld& world, float dt, const Context& context);
};

}  // namespace zl::game
