#include <doctest/doctest.h>

#include <cstdint>
#include <filesystem>
#include <string>

#include "characters/components/CharacterComponents.h"
#include "ecs/components/CommonComponents.h"
#include "game/FireComponents.h"
#include "game/HomesteadComponents.h"
#include "game/WorldSimulation.h"
#include "items/ItemComponents.h"
#include "server/ServerHost.h"
#include "world/ChunkManager.h"

namespace {

class ScopedWorkingDirectory {
public:
    explicit ScopedWorkingDirectory(const std::filesystem::path& path)
        : m_old(std::filesystem::current_path()) {
        std::filesystem::current_path(path);
    }
    ~ScopedWorkingDirectory() {
        std::error_code error;
        std::filesystem::current_path(m_old, error);
    }

    ScopedWorkingDirectory(const ScopedWorkingDirectory&) = delete;
    ScopedWorkingDirectory& operator=(const ScopedWorkingDirectory&) = delete;

private:
    std::filesystem::path m_old;
};

}  // namespace

TEST_CASE("M13 ServerHost：无窗口初始化并推进权威模拟") {
    const std::filesystem::path root{ZL_SOURCE_DIR};
    REQUIRE(std::filesystem::exists(root / "config" / "game.json"));
    ScopedWorkingDirectory cwd(root);

    zl::server::ServerHost::Options options;
    options.configPath = (root / "config" / "game.json").string();
    options.spawnDemoPopulation = false;
    options.spawnLocalPlayer = true;
    options.playerTargetX = 70.0f;
    options.playerTargetY = 24.0f;

    zl::server::ServerHost host;
    std::string error;
    REQUIRE_MESSAGE(host.Init(options, &error), error);
    CHECK(host.Running());
    CHECK(host.TickCount() == 0);
    CHECK(host.Simulation().Ecs().Systems().Count() > 10);

    for (int i = 0; i < 1800 && host.Simulation().Player() == entt::null; ++i) {
        host.RunForTicks(1);
    }
    const zl::ecs::Entity player = host.Simulation().Player();
    REQUIRE(static_cast<bool>(player != entt::null));
    CHECK(host.Simulation().Ecs().Alive(player));
    CHECK(host.Simulation().Chunks().GetStats().loadedChunks > 0);

    auto& registry = host.Simulation().Ecs().Registry();
    REQUIRE(registry.all_of<zl::ecs::NetworkOwner>(player));
    const std::uint64_t playerStableId = host.Simulation().Ecs().IdOf(player).id;
    CHECK(registry.get<zl::ecs::NetworkOwner>(player).stableId == playerStableId);
    auto& input = registry.get<zl::ecs::MoveInput>(player);
    input.x = 1.0f;
    input.y = 0.0f;
    host.RunForTicks(4);
    const auto& velocity = registry.get<zl::ecs::Velocity>(player);
    CHECK((velocity.x != 0.0f || velocity.y != 0.0f));

    // M37-T4：服务器夜间写入每玩家光照感知快照；手持光源提高暴露和有效视距。
    const auto* darkLight = registry.try_get<zl::ecs::LightExposure>(player);
    REQUIRE(darkLight != nullptr);
    const float darkSightScale = darkLight->sightScale;
    CHECK(darkSightScale < 0.8f);
    CHECK(darkLight->exposure == doctest::Approx(0.0f));

    // 泛光灯/火光按距离增加暴露；移除后回到暗处。
    const zl::ecs::Entity floodlight = host.Simulation().Ecs().Create();
    registry.emplace<zl::ecs::Position>(floodlight, zl::ecs::Position{70.5f, 24.5f, 0});
    registry.emplace<zl::ecs::Floodlight>(floodlight, zl::ecs::Floodlight{true, true});
    host.RunForTicks(1);
    const auto* floodLit = registry.try_get<zl::ecs::LightExposure>(player);
    REQUIRE(floodLit != nullptr);
    CHECK(floodLit->exposure > 0.3f);
    CHECK(floodLit->sightScale > darkSightScale);
    registry.destroy(floodlight);
    host.RunForTicks(1);
    CHECK(registry.get<zl::ecs::LightExposure>(player).exposure ==
          doctest::Approx(0.0f));

    const zl::ecs::Entity fire = host.Simulation().Ecs().Create();
    registry.emplace<zl::ecs::Position>(fire, zl::ecs::Position{70.5f, 24.5f, 0});
    registry.emplace<zl::ecs::FireAnchor>(fire, zl::ecs::FireAnchor{70, 24, 0});
    auto& fireSource = registry.emplace<zl::ecs::FireSource>(fire);
    fireSource.phase = zl::ecs::FirePhase::Burning;
    fireSource.heatRadius = 3.0f;
    host.RunForTicks(1);
    const auto* fireLit = registry.try_get<zl::ecs::LightExposure>(player);
    REQUIRE(fireLit != nullptr);
    CHECK(fireLit->exposure > 0.05f);
    CHECK(fireLit->sightScale > darkSightScale);
    registry.destroy(fire);
    host.RunForTicks(1);

    zl::ecs::Equipment equipment;
    equipment.slots[static_cast<std::size_t>(zl::ecs::EquipSlot::PrimaryHand)] =
        zl::ecs::ItemInstance{"flashlight", 1, 0.8f, 1};
    registry.emplace_or_replace<zl::ecs::Equipment>(player, equipment);
    host.RunForTicks(1);
    const auto* lit = registry.try_get<zl::ecs::LightExposure>(player);
    REQUIRE(lit != nullptr);
    CHECK(lit->exposure > 0.5f);
    CHECK(lit->sightScale > darkSightScale);

    std::string loadError;
    CHECK_FALSE(host.Simulation().LoadSave("missing-save-for-test", &loadError));

    const std::uint64_t ticks = host.TickCount();
    CHECK(ticks > 0);
    host.Shutdown();
    CHECK_FALSE(host.Running());

    zl::server::ServerHost invalid;
    CHECK_FALSE(invalid.Init(
        [] {
            zl::server::ServerHost::Options bad;
            bad.configPath = "config/no_such_server_config.json";
            return bad;
        }(),
        &loadError));
}

TEST_CASE("M13 ServerHost：演示人口由同一模拟生成") {
    const std::filesystem::path root{ZL_SOURCE_DIR};
    ScopedWorkingDirectory cwd(root);

    zl::server::ServerHost::Options options;
    options.configPath = (root / "config" / "game.json").string();
    options.spawnDemoPopulation = true;
    options.spawnLocalPlayer = false;

    zl::server::ServerHost host;
    std::string error;
    REQUIRE_MESSAGE(host.Init(options, &error), error);
    CHECK(host.Simulation().Ecs().AliveCount() >= 16);
    host.RunForTicks(3);
    CHECK(host.TickCount() == 3);
    host.Shutdown();
}
