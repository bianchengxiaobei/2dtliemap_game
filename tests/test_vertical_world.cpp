#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <memory>
#include <string>
#include <thread>
#include <vector>

#include <btBulletDynamicsCommon.h>
#include <doctest/doctest.h>

#include "ai/AStar.h"
#include "ai/Passability.h"
#include "ai/PathfindingService.h"
#include "ai/systems/AiSystem.h"
#include "ai/systems/PathFollowSystem.h"
#include "characters/components/CharacterComponents.h"
#include "characters/components/CombatComponents.h"
#include "characters/systems/MovementSystem.h"
#include "core/Config.h"
#include "core/Constants.h"
#include "ecs/EcsWorld.h"
#include "ecs/components/CommonComponents.h"
#include "ecs/components/PhysicsComponents.h"
#include "game/AssetProvider.h"
#include "game/CameraFollow.h"
#include "game/EntityReplication.h"
#include "game/LightOcclusionQuery.h"
#include "game/LootContainers.h"
#include "game/NetworkClient.h"
#include "game/RenderCollectSystem.h"
#include "game/VerticalLinkRegistry.h"
#include "game/VerticalTraversal.h"
#include "game/VerticalTraversalSystem.h"
#include "game/WorldQueries.h"
#include "game/WorldSimulation.h"
#include "net/Replication.h"
#include "net/WorldSound.h"
#include "render/CutawayLogic.h"
#include "render/FogOfWar.h"
#include "render/IsoMath.h"
#include "render/LightOcclusion.h"
#include "render/Lighting.h"
#include "render/RoofCull.h"
#include "render/VerticalView.h"
#include "render/WeatherFog.h"
#include "physics/PhysicsWorld.h"
#include "save/ChunkDiff.h"
#include "save/ComponentRegistry.h"
#include "save/EntityStore.h"
#include "save/SaveManager.h"
#include "server/ServerHost.h"
#include "ServerHostTestAccess.h"
#include "world/Cell.h"
#include "world/Chunk.h"
#include "world/GridSquare.h"
#include "world/MapLoader.h"
#include "world/VerticalLink.h"
#include "world/World.h"

using namespace zl;

namespace {

void WriteTextFile(const std::filesystem::path& path, const std::string& text) {
    std::filesystem::create_directories(path.parent_path());
    std::ofstream file(path, std::ios::binary | std::ios::trunc);
    file << text;
}

template <typename Predicate>
bool PumpT10(server::ServerHost& host,
             const std::vector<game::NetworkClient*>& clients, int timeoutMs,
             Predicate predicate) {
    using Clock = std::chrono::steady_clock;
    const auto deadline = Clock::now() + std::chrono::milliseconds(timeoutMs);
    auto nextTick = Clock::now();
    while (Clock::now() < deadline) {
        if (Clock::now() >= nextTick) {
            host.Tick(1.0f / 60.0f);
            nextTick += std::chrono::milliseconds(16);
        }
        for (game::NetworkClient* client : clients) {
            client->Poll();
        }
        if (predicate()) {
            return true;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    return predicate();
}

game::NetworkClient::Options T10ClientOptions(std::uint16_t port,
                                               std::uint64_t contentHash,
                                               const std::string& identity) {
    game::NetworkClient::Options options;
    options.host = "127.0.0.1";
    options.port = port;
    options.contentHash = contentHash;
    options.autoReconnect = false;
    options.playerIdentity = identity;
    options.playerName = identity;
    return options;
}

bool TeleportT10Player(server::ServerHost& host, std::uint64_t stableId,
                       float x, float y, int z) {
    const ecs::Entity entity = host.Simulation().Ecs().FindById(stableId);
    if (entity == entt::null) {
        return false;
    }
    auto& registry = host.Simulation().Ecs().Registry();
    auto* position = registry.try_get<ecs::Position>(entity);
    if (position == nullptr) {
        return false;
    }
    position->x = x;
    position->y = y;
    position->z = z;
    if (auto* rigid = registry.try_get<ecs::RigidBody>(entity);
        rigid != nullptr && rigid->body != nullptr) {
        host.Simulation().Physics().TeleportBody(rigid->body, x, y, z);
    }
    host.RunForTicks(1);
    return true;
}

bool CreateT10Save(const std::filesystem::path& saveRoot,
                   const std::string& mapId, std::string* saveId,
                   std::string* error) {
    save::EntitySnapshot empty;
    save::SaveManager::Options options;
    options.root = saveRoot;
    options.gameVersion = save::kDefaultGameVersion;
    save::SaveManager manager(options);
    save::SaveManager::CreateOptions create;
    create.name = "M38-T10";
    create.mapId = mapId;
    create.gameVersion = save::kDefaultGameVersion;
    create.entities = &empty;
    return manager.Create(create, saveId, error);
}

world::VerticalLink TestLink() {
    world::VerticalLink link;
    link.id = "stairs_a";
    link.from = {9, 1, 0};
    link.to = {10, 1, 1};
    return link;
}

world::VerticalLink TraversalLink() {
    world::VerticalLink link;
    link.id = "t4_stairs";
    link.from = {4, 4, 0};
    link.to = {4, 3, 1};
    link.facing = world::VerticalLinkFacing::North;
    link.triggerRadius = world::kVerticalLinkDefaultTriggerRadius;
    link.durationSeconds = world::kVerticalLinkDefaultDurationSeconds;
    return link;
}

void LoadTraversalFixture(world::World& world) {
    world::Chunk& chunk =
        world.GetOrCreateCell(0, 0).GetOrCreateChunk(0, 0);
    chunk.SetState(world::ChunkState::Loading);
    chunk.SetState(world::ChunkState::Loaded);
    chunk.Square(4, 4, 0).SetFloor({"tile.floor.wood"});
    chunk.Square(4, 3, 1).SetFloor({"tile.floor.wood"});
}

game::VerticalTraversalStartInput TraversalInput() {
    game::VerticalTraversalStartInput input;
    input.moveX = 0.0f;
    input.moveY = -1.0f;
    input.autoStairs = true;
    input.stairsEnabled = true;
    input.triggerRadius = world::kVerticalLinkDefaultTriggerRadius;
    input.transitionSeconds = world::kVerticalLinkDefaultDurationSeconds;
    return input;
}

}  // namespace

TEST_CASE("M38-T1 楼层范围与索引 helper") {
    CHECK(core::kMinZ == -1);
    CHECK(core::kMaxZ == 8);
    CHECK(core::kFloorCount == 9);
    CHECK(core::kSquaresPerChunkAllZ == 900);

    for (int z = core::kMinZ; z < core::kMaxZ; ++z) {
        CHECK(core::IsValidZ(z));
        CHECK(core::FloorIndex(z) == z + 1);
        CHECK(core::FloorFromIndex(core::FloorIndex(z)) == z);
    }
    CHECK_FALSE(core::IsValidZ(core::kMinZ - 1));
    CHECK_FALSE(core::IsValidZ(core::kMaxZ));
    CHECK(core::FloorOffsetPx(-1) == -96.0f);
    CHECK(core::FloorOffsetPx(0) == 0.0f);
    CHECK(core::FloorOffsetPx(1) == 96.0f);
    CHECK(core::FloorMaskBit(-1) == 0x0001u);
    CHECK(core::FloorMaskBit(0) == 0x0002u);
    CHECK(core::FloorMaskBit(7) == 0x0100u);
    CHECK(core::FloorMaskBit(core::kMaxZ) == 0x0000u);
    CHECK(core::kAllFloorMask == 0x01FFu);
}

TEST_CASE("M38-T1 Chunk 16 位 z mask 与 z=1 索引") {
    world::Chunk chunk(0, 0);
    CHECK(chunk.NonEmptyZMask() == 0);
    chunk.MarkZUsed(0);
    chunk.MarkZUsed(7);
    CHECK(chunk.NonEmptyZMask() == 0x0102u);
    chunk.MarkZUsed(core::kMaxZ);
    chunk.MarkZUsed(core::kMinZ - 1);
    CHECK(chunk.NonEmptyZMask() == 0x0102u);
    chunk.MarkZUsed(-1);
    CHECK(chunk.NonEmptyZMask() == 0x0103u);
    chunk.Reset();
    CHECK(chunk.NonEmptyZMask() == 0);

    CHECK(world::Chunk::Index(1, 2, -1) == 21);
    CHECK(world::Chunk::Index(1, 2, 0) == 121);
    CHECK(world::Chunk::Index(1, 2, 1) == 221);
    CHECK(world::Chunk::Index(1, 2, 7) == 821);

    chunk.Square(1, 2, 1).SetFloor({"tile.floor.wood"});
    CHECK(chunk.Square(1, 2, 1).HasFloor());
    CHECK_FALSE(chunk.Square(1, 2, 0).HasFloor());
    chunk.Square(1, 2, -1).SetFloor({"tile.floor.wood"});
    CHECK(chunk.Square(1, 2, -1).HasFloor());
    chunk.ClearFloor(-1);
    CHECK_FALSE(chunk.Square(1, 2, -1).HasFloor());
}

TEST_CASE("M38-T1 ChunkDiff z=1 往返与非法 z 拒绝") {
    world::Chunk chunk(0, 0);
    chunk.Square(1, 2, 1).SetFloor({"tile.floor.wood"});
    chunk.CaptureBaseline();
    chunk.Square(1, 2, 1).AddObject(world::SquareLayer::Wall,
                                    {"wall.brick", 0, 0, true});

    save::ChunkDiff diff;
    std::string error;
    REQUIRE(save::CaptureChunkDiff(chunk, &diff, &error));
    REQUIRE(diff.squares.size() == 1u);
    CHECK(diff.squares[0].z == 1);
    CHECK(save::ValidateChunkDiff(diff, &error));

    const std::vector<std::uint8_t> bytes = save::EncodeChunkDiff(diff, &error);
    REQUIRE_FALSE(bytes.empty());
    save::ChunkDiff decoded;
    REQUIRE(save::DecodeChunkDiff(bytes, &decoded, &error));
    REQUIRE(decoded.squares.size() == 1u);
    CHECK(decoded.squares[0].z == 1);
    CHECK(decoded.squares[0].layers[static_cast<std::size_t>(
              world::SquareLayer::Floor)]
              .size() == 1u);

    save::ChunkDiff invalid;
    save::ChunkSquareDiff square;
    square.lx = 1;
    square.ly = 2;
    square.z = static_cast<std::int8_t>(core::kMaxZ);
    invalid.squares.push_back(square);
    CHECK_FALSE(save::ValidateChunkDiff(invalid, &error));

    square.z = static_cast<std::int8_t>(core::kMinZ - 1);
    invalid.squares[0] = square;
    CHECK_FALSE(save::ValidateChunkDiff(invalid, &error));
}

TEST_CASE("M38-T1 Position z=1 复制往返") {
    net::ReplicationRegistry registry;
    REQUIRE(game::RegisterEntityReplicationComponents(registry));

    ecs::EcsWorld world;
    const entt::entity entity = world.CreateWithStableId(100);
    entt::registry& components = world.Registry();
    components.emplace<ecs::Position>(entity, ecs::Position{1.0f, 2.0f, 1});
    components.emplace<ecs::Health>(entity, ecs::Health{100.0f, 100.0f});
    components.emplace<ecs::SpriteRef>(
        entity, ecs::SpriteRef{ecs::HashName("character.placeholder"), 0,
                               0xFFFFFFFFu});
    components.emplace<ecs::PlayerTag>(entity);
    components.emplace<ecs::NetworkOwner>(entity, ecs::NetworkOwner{100});

    game::EntityReplicationProducer producer(
        world, registry, game::EntityReplicationProducer::Options{10.0f, 16});
    std::string error;
    const net::ReplicationSnapshot full = producer.BuildFull(1, 1.0f, 2.0f, &error);
    REQUIRE_MESSAGE(error.empty(), error);
    REQUIRE(full.upserts.size() == 1u);

    const std::vector<std::uint8_t> bytes =
        net::EncodeReplicationSnapshot(full, registry, &error);
    REQUIRE_MESSAGE(!bytes.empty(), error);
    net::ReplicationSnapshot decoded;
    REQUIRE(net::DecodeReplicationSnapshot(bytes, registry, &decoded, &error));

    game::EntityReplicationClient client;
    REQUIRE(client.Apply(decoded, &error));
    const game::ReplicatedActor* actor = client.Find(100);
    REQUIRE(actor != nullptr);
    REQUIRE(actor->hasPosition);
    CHECK(actor->position.z == 1);
}


TEST_CASE("M38-T2 VerticalLink 契约与 MapLoader verticalLinks") {
    CHECK(world::IsValidVerticalLinkId("m38_house_stairs"));
    CHECK_FALSE(world::IsValidVerticalLinkId(""));
    CHECK_FALSE(world::IsValidVerticalLinkId("bad id"));
    CHECK(world::ParseVerticalLinkFacing("north") == world::VerticalLinkFacing::North);
    CHECK(world::ParseVerticalLinkFacing("west") == world::VerticalLinkFacing::West);
    CHECK_FALSE(world::ParseVerticalLinkFacing("east").has_value());

    const world::VerticalLinkBounds bounds =
        world::VerticalLinkBoundsForChunks(0, 0, 2, 1);
    world::VerticalLink valid = TestLink();
    std::string reason;
    CHECK(world::ValidateVerticalLink(valid, bounds, &reason));
    valid.to.z = 2;
    CHECK_FALSE(world::ValidateVerticalLink(valid, bounds, &reason));
    CHECK(reason == "floor_delta");

    const std::filesystem::path dir =
        std::filesystem::temp_directory_path() / "zl_vertical_links_meta";
    std::filesystem::remove_all(dir);
    WriteTextFile(
        dir / "map.json",
        R"JSON({"format":"zomboidlike-map-v1","name":"vertical_links",
          "bounds":{"chunkX0":0,"chunkY0":0,"chunksX":2,"chunksY":1},
          "legend":{"g":"tile.floor.grass"},
          "verticalLinks":[
            {"id":"stairs_a","kind":"stairs","facing":"north",
             "from":{"x":9,"y":1,"z":0},"to":{"x":10,"y":1,"z":1}},
            {"id":"stairs_b","kind":"stairs","facing":"west",
             "from":{"x":2,"y":2,"z":0},"to":{"x":2,"y":1,"z":1}},
            {"id":"stairs_a","kind":"stairs","facing":"west",
             "from":{"x":3,"y":2,"z":0},"to":{"x":3,"y":1,"z":1}},
            {"id":"diagonal","kind":"stairs","facing":"north",
             "from":{"x":4,"y":4,"z":0},"to":{"x":5,"y":5,"z":1}},
            {"id":"far_z","kind":"stairs","facing":"north",
             "from":{"x":6,"y":4,"z":0},"to":{"x":6,"y":5,"z":2}},
            {"id":"bad_facing","kind":"stairs","facing":"east",
             "from":{"x":7,"y":4,"z":0},"to":{"x":7,"y":3,"z":1}},
            {"id":"out_of_bounds","kind":"stairs","facing":"north",
             "from":{"x":20,"y":1,"z":0},"to":{"x":20,"y":2,"z":1}}
          ]})JSON");

    world::MapLoader::Meta meta;
    std::string error;
    REQUIRE(world::MapLoader::LoadMeta(dir.string(), &meta, &error));
    CHECK(error.empty());
    REQUIRE(meta.verticalLinks.size() == 2u);
    CHECK(meta.verticalLinks[0].id == "stairs_a");
    CHECK(meta.verticalLinks[0].from.x == 9);
    CHECK(meta.verticalLinks[0].to.z == 1);
    CHECK(meta.verticalLinks[0].triggerRadius == doctest::Approx(0.35f));
    CHECK(meta.verticalLinks[0].cost == doctest::Approx(1.6f));
    CHECK(meta.verticalLinks[0].durationSeconds == doctest::Approx(0.7f));
    CHECK(meta.verticalLinks[1].id == "stairs_b");
    CHECK(meta.rejectedVerticalLinks == 5);
    CHECK(meta.rejectedVerticalLinkReasons.at("duplicate_id") == 1);
    CHECK(meta.rejectedVerticalLinkReasons.at("adjacency") == 1);
    CHECK(meta.rejectedVerticalLinkReasons.at("floor_delta") == 1);
    CHECK(meta.rejectedVerticalLinkReasons.at("facing") == 1);
    CHECK(meta.rejectedVerticalLinkReasons.at("from_bounds") == 1);

    world::MapLoader::Meta legacy;
    REQUIRE(world::MapLoader::LoadMeta(
        std::string(ZL_SOURCE_DIR) + "/assets/maps/village_demo", &legacy, &error));
    CHECK(legacy.verticalLinks.empty());
    CHECK(legacy.rejectedVerticalLinks == 0);

    std::filesystem::remove_all(dir);
}

TEST_CASE("M38-T2 VerticalLinkRegistry 两端加载与阻挡检查") {
    world::World world;
    world::Chunk& lower =
        world.GetOrCreateCell(0, 0).GetOrCreateChunk(0, 0);
    world::Chunk& upper =
        world.GetOrCreateCell(0, 0).GetOrCreateChunk(1, 0);
    lower.SetState(world::ChunkState::Loading);
    lower.SetState(world::ChunkState::Loaded);
    lower.Square(9, 1, 0).SetFloor({"tile.floor.grass"});

    game::VerticalLinkRegistry registry;
    registry.Configure({TestLink()}, true);
    registry.Refresh(world);
    CHECK(registry.GetStats().configured == 1);
    CHECK(registry.GetStats().pending == 1);
    CHECK(registry.GetStats().active == 0);
    CHECK(registry.FindActiveAt(9, 1, 0) == nullptr);

    upper.SetState(world::ChunkState::Loading);
    upper.SetState(world::ChunkState::Loaded);
    upper.Square(0, 1, 1).SetFloor({"tile.floor.wood"});
    registry.Refresh(world);
    CHECK(registry.GetStats().active == 1);
    CHECK(registry.GetStats().pending == 0);
    CHECK(registry.IsActive("stairs_a"));
    CHECK(registry.FindActiveAt(9, 1, 0) != nullptr);
    CHECK(registry.FindActiveAt(10, 1, 1) != nullptr);

    upper.Square(0, 1, 1).AddObject(world::SquareLayer::Wall,
                                    {"wall.brick", 0, 0, true});
    registry.Refresh(world);
    CHECK(registry.GetStats().active == 0);
    CHECK(registry.GetStats().disabled == 1);
    CHECK(registry.FindActiveAt(9, 1, 0) == nullptr);

    registry.Configure({TestLink()}, false);
    registry.Refresh(world);
    CHECK(registry.GetStats().disabled == 1);
    CHECK(registry.FindActiveAt(9, 1, 0) == nullptr);
}
TEST_CASE("M38-T2 vertical_demo_m38 地图与楼梯端点") {
    world::MapLoader::Meta meta;
    std::string error;
    REQUIRE(world::MapLoader::LoadMeta(
        std::string(ZL_SOURCE_DIR) + "/assets/maps/vertical_demo_m38", &meta, &error));
    CHECK(meta.name == "vertical_demo_m38");
    REQUIRE(meta.verticalLinks.size() == 2u);
    CHECK(meta.verticalLinks[0].id == "m38_house_stairs");
    CHECK(meta.verticalLinks[0].from.x == 70);
    CHECK(meta.verticalLinks[0].from.y == 20);
    CHECK(meta.verticalLinks[0].to.y == 19);
    CHECK(meta.verticalLinks[0].to.z == 1);
    CHECK(meta.verticalLinks[1].id == "m38_house_basement_stairs");
    CHECK(meta.verticalLinks[1].from.x == 69);
    CHECK(meta.verticalLinks[1].from.y == 20);
    CHECK(meta.verticalLinks[1].from.z == -1);
    CHECK(meta.verticalLinks[1].to.x == 69);
    CHECK(meta.verticalLinks[1].to.y == 19);
    CHECK(meta.verticalLinks[1].to.z == 0);

    world::ChunkData lower;
    REQUIRE(world::MapLoader::LoadChunk(meta, 7, 2, &lower, &error));
    CHECK(lower.fromFile);
    CHECK(lower.floors[0] == "tile.floor.wood");
    bool bottomStair = false;
    for (const world::ChunkObjectData& object : lower.objects) {
        if (object.localX == 0 && object.localY == 0 && object.z == 0 &&
            object.sprite == "object.stairs_bottom_n") {
            bottomStair = true;
            CHECK_FALSE(object.solid);
        }
    }
    CHECK(bottomStair);

    world::ChunkData upper;
    REQUIRE(world::MapLoader::LoadChunk(meta, 7, 1, &upper, &error));
    CHECK(upper.fromFile);
    bool topFloor = false;
    bool topStair = false;
    for (const world::ChunkObjectData& object : upper.objects) {
        if (object.localX == 0 && object.localY == 9 && object.z == 1) {
            if (object.layer == world::SquareLayer::Floor) {
                topFloor = true;
            }
            if (object.sprite == "object.stairs_top_n") {
                topStair = true;
                CHECK_FALSE(object.solid);
            }
            CHECK_FALSE(object.solid);
        }
    }
    CHECK(topFloor);
    CHECK(topStair);
}
TEST_CASE("M38-T3 地板支撑与同层阻挡查询") {
    world::World world;
    world::Chunk& chunk = world.GetOrCreateCell(0, 0).GetOrCreateChunk(0, 0);
    chunk.SetState(world::ChunkState::Loading);
    chunk.SetState(world::ChunkState::Loaded);

    CHECK(game::HasStandableFloor(world, 1, 1, 0));
    CHECK_FALSE(game::HasStandableFloor(world, 1, 1, 1));
    CHECK_FALSE(game::IsSquareBlocked(world, 1, 1, 0));
    CHECK(game::IsSquareBlocked(world, 1, 1, 1));
    CHECK_FALSE(game::IsWalkableAt(world, 1, 1, 1));

    chunk.Square(1, 1, 1).SetFloor({"tile.floor.wood"});
    CHECK(game::HasStandableFloor(world, 1, 1, 1));
    CHECK_FALSE(game::IsSquareBlocked(world, 1, 1, 1));
    CHECK(game::IsWalkableAt(world, 1, 1, 1));

    chunk.Square(2, 1, 1).AddObject(world::SquareLayer::Wall,
                                    {"wall.brick", 0, 0, true});
    CHECK_FALSE(game::HasStandableFloor(world, 2, 1, 1));
    CHECK(game::IsSquareBlocked(world, 2, 1, 1));

    chunk.Square(3, 1, 1).AddObject(world::SquareLayer::Furniture,
                                    {"object.stairs_top_n", 0, 0, false});
    CHECK(game::HasStandableFloor(world, 3, 1, 1));
    CHECK_FALSE(game::IsSquareBlocked(world, 3, 1, 1));

    CHECK_FALSE(game::HasStandableFloor(world, 1, 1, core::kMaxZ));
    CHECK(game::IsSquareBlocked(world, 1, 1, core::kMaxZ));
    CHECK(game::IsSquareBlocked(world, 20, 20, 1));
}

TEST_CASE("M38-T3 物理静态体按楼层隔离与回退") {
    physics::PhysicsWorld physics;
    world::Chunk chunk(0, 0);
    chunk.Square(4, 8, 0).AddObject(world::SquareLayer::Wall,
                                    {"wall.brick", 0, 0, true});
    chunk.Square(8, 5, 1).AddObject(world::SquareLayer::Wall,
                                    {"wall.brick", 0, 0, true});
    chunk.Square(8, 9, 1).AddObject(world::SquareLayer::Wall,
                                    {"wall.brick", 0, 0, true});
    physics.BuildChunkStatics(0, 0, chunk);
    CHECK(physics.StaticBodyCount() == 3u);
    CHECK(physics.ChunkStaticBodyCount(0, 0) == 3u);

    const auto run = [&physics](btRigidBody* body, float vx, int steps) {
        for (int i = 0; i < steps; ++i) {
            body->setLinearVelocity(btVector3(vx, 0.0f, 0.0f));
            physics.Step(1.0f / 60.0f);
        }
    };

    btRigidBody* lower = physics.CreateCharacterBody(0.3f, 1.8f, 3.0f, 5.0f, 0);
    run(lower, 4.0f, 180);
    CHECK(lower->getWorldTransform().getOrigin().x() > 9.0f);
    CHECK(lower->getWorldTransform().getOrigin().z() == doctest::Approx(0.9f));

    btRigidBody* upper = physics.CreateCharacterBody(0.3f, 1.8f, 3.0f, 9.0f, 1);
    run(upper, 4.0f, 180);
    CHECK(upper->getWorldTransform().getOrigin().x() < 8.0f);
    CHECK(upper->getWorldTransform().getOrigin().x() > 7.0f);
    CHECK(upper->getWorldTransform().getOrigin().z() == doctest::Approx(1.9f));

    physics.DestroyBody(upper);
    physics.TeleportBody(lower, 3.0f, 9.0f, 1);
    run(lower, 4.0f, 180);
    CHECK(lower->getWorldTransform().getOrigin().x() < 8.0f);
    CHECK(lower->getWorldTransform().getOrigin().x() > 7.0f);
    CHECK(lower->getWorldTransform().getOrigin().z() == doctest::Approx(1.9f));

    physics::PhysicsWorld fallback;
    fallback.SetBuildAllFloors(false);
    world::Chunk fallbackChunk(0, 0);
    fallbackChunk.Square(1, 1, 0).AddObject(world::SquareLayer::Wall,
                                            {"wall.brick", 0, 0, true});
    fallbackChunk.Square(2, 2, 1).AddObject(world::SquareLayer::Wall,
                                            {"wall.brick", 0, 0, true});
    fallback.BuildChunkStatics(0, 0, fallbackChunk);
    CHECK(fallback.StaticBodyCount() == 1u);
}

TEST_CASE("M38-T3 MovementSystem 楼层边缘按轴停步") {
    ecs::EcsWorld world;
    const ecs::Entity entity = world.Create();
    entt::registry& registry = world.Registry();
    registry.emplace<ecs::Position>(entity, ecs::Position{2.5f, 2.5f, 1});
    registry.emplace<ecs::Velocity>(entity, ecs::Velocity{});
    registry.emplace<ecs::MoveIntent>(entity, ecs::MoveIntent{1.0f, 1.0f});

    characters::MovementSystem movement;
    movement.SetWalkableQuery([](int x, int y, int z) {
        return z == 1 && ((x == 2 && y == 2) || (x == 3 && y == 2));
    });
    movement.Update(world, 0.5f);

    const auto& position = registry.get<ecs::Position>(entity);
    const auto& velocity = registry.get<ecs::Velocity>(entity);
    CHECK(position.x == doctest::Approx(3.0f));
    CHECK(position.y == doctest::Approx(2.5f));
    CHECK(velocity.x == doctest::Approx(1.0f));
    CHECK(velocity.y == doctest::Approx(0.0f));
}

TEST_CASE("M38-T4 楼梯触发方向、反向、半径与目标检查") {
    world::World world;
    LoadTraversalFixture(world);
    game::VerticalLinkRegistry links;
    links.Configure({TraversalLink()}, true);
    links.Refresh(world);
    REQUIRE(links.IsActive("t4_stairs"));

    game::VerticalTraversalStartInput input = TraversalInput();
    std::string reason;
    auto start = game::TryStartVerticalTraversal(
        links, world, ecs::Position{4.5f, 4.5f, 0}, input, &reason);
    REQUIRE(start.has_value());
    CHECK(start->link->id == "t4_stairs");
    CHECK_FALSE(start->reversed);
    CHECK(start->duration == doctest::Approx(0.7f));

    auto reverseInput = input;
    reverseInput.moveY = 1.0f;
    auto reverse = game::TryStartVerticalTraversal(
        links, world, ecs::Position{4.5f, 3.5f, 1}, reverseInput, &reason);
    REQUIRE(reverse.has_value());
    CHECK(reverse->reversed);

    auto sideInput = input;
    sideInput.moveX = 1.0f;
    sideInput.moveY = 0.0f;
    CHECK_FALSE(game::TryStartVerticalTraversal(
        links, world, ecs::Position{4.5f, 4.5f, 0}, sideInput, &reason));
    CHECK(reason == "wrong_direction");

    auto farInput = input;
    CHECK_FALSE(game::TryStartVerticalTraversal(
        links, world, ecs::Position{4.5f, 4.1f, 0}, farInput, &reason));
    CHECK(reason == "out_of_trigger_radius");
    CHECK(game::TryStartVerticalTraversal(
        links, world, ecs::Position{4.5f, 4.2f, 0}, farInput, &reason));

    auto manual = input;
    manual.autoStairs = false;
    manual.moveY = 0.0f;
    CHECK_FALSE(game::TryStartVerticalTraversal(
        links, world, ecs::Position{4.5f, 4.5f, 0}, manual, &reason));
    CHECK(reason == "manual_required");
    manual.force = true;
    CHECK(game::TryStartVerticalTraversal(
        links, world, ecs::Position{4.5f, 4.5f, 0}, manual, &reason));

    auto disabled = input;
    disabled.stairsEnabled = false;
    CHECK_FALSE(game::TryStartVerticalTraversal(
        links, world, ecs::Position{4.5f, 4.5f, 0}, disabled, &reason));
    CHECK(reason == "stairs_disabled");

    world::World westWorld;
    world::Chunk& westChunk =
        westWorld.GetOrCreateCell(0, 0).GetOrCreateChunk(0, 0);
    westChunk.SetState(world::ChunkState::Loading);
    westChunk.SetState(world::ChunkState::Loaded);
    westChunk.Square(8, 4, 0).SetFloor({"tile.floor.wood"});
    westChunk.Square(7, 4, 1).SetFloor({"tile.floor.wood"});
    world::VerticalLink westLink = TraversalLink();
    westLink.from = {8, 4, 0};
    westLink.to = {7, 4, 1};
    westLink.facing = world::VerticalLinkFacing::West;
    game::VerticalLinkRegistry westLinks;
    westLinks.Configure({westLink}, true);
    westLinks.Refresh(westWorld);
    auto westInput = input;
    westInput.moveX = -1.0f;
    westInput.moveY = 0.0f;
    CHECK(game::TryStartVerticalTraversal(
        westLinks, westWorld, ecs::Position{8.5f, 4.5f, 0}, westInput, &reason));
}

TEST_CASE("M38-T4 目标阻挡禁用楼梯") {
    world::World world;
    LoadTraversalFixture(world);
    world.GetOrCreateCell(0, 0).GetOrCreateChunk(0, 0).Square(4, 3, 1).AddObject(
        world::SquareLayer::Wall, {"wall.brick", 0, 0, true});

    game::VerticalLinkRegistry links;
    links.Configure({TraversalLink()}, true);
    links.Refresh(world);
    CHECK_FALSE(links.IsActive("t4_stairs"));

    std::string reason;
    const auto start = game::TryStartVerticalTraversal(
        links, world, ecs::Position{4.5f, 4.5f, 0}, TraversalInput(), &reason);
    CHECK_FALSE(start.has_value());
    CHECK(reason == "no_active_link");
}

TEST_CASE("M38-T4 视觉插值与平滑楼层高度") {
    ecs::VerticalTraversal traversal;
    traversal.fromX = 1.0f;
    traversal.fromY = 2.0f;
    traversal.toX = 3.0f;
    traversal.toY = 4.0f;
    traversal.fromZ = 0;
    traversal.toZ = 2;
    traversal.duration = 2.0f;
    traversal.progress = 1.0f;
    traversal.active = true;

    CHECK(game::VerticalTraversalProgress(traversal) == doctest::Approx(0.5f));
    CHECK(game::VerticalVisualX(traversal) == doctest::Approx(2.0f));
    CHECK(game::VerticalVisualY(traversal) == doctest::Approx(3.0f));
    CHECK(game::VerticalVisualZ(traversal) == doctest::Approx(1.0f));

    traversal.progress = 2.0f;
    CHECK(game::VerticalVisualZ(traversal) == doctest::Approx(2.0f));
    traversal.active = false;
    CHECK(game::VerticalTraversalProgress(traversal) == doctest::Approx(0.0f));
}

TEST_CASE("M38-T4 权威过渡系统：正向完成、减速与冷却") {
    world::World world;
    LoadTraversalFixture(world);
    game::VerticalLinkRegistry links;
    links.Configure({TraversalLink()}, true);
    links.Refresh(world);
    REQUIRE(links.IsActive("t4_stairs"));

    ecs::EcsWorld ecs;
    const ecs::Entity entity = ecs.Create();
    entt::registry& components = ecs.Registry();
    components.emplace<ecs::Position>(entity, ecs::Position{4.5f, 4.5f, 0});
    components.emplace<ecs::Velocity>(entity, ecs::Velocity{1.0f, -1.0f});
    components.emplace<ecs::MoveIntent>(entity, ecs::MoveIntent{0.0f, -2.0f});
    components.emplace<ecs::PlayerTag>(entity);
    components.emplace<ecs::LocalControl>(entity);
    components.emplace<ecs::Health>(entity, ecs::Health{100.0f, 100.0f});

    game::VerticalTraversalSystem system;
    game::VerticalTraversalSystem::Context context;
    context.links = &links;
    context.world = &world;
    context.autoStairs = true;
    context.stairsEnabled = true;

    system.Update(ecs, 1.0f / 60.0f, context);
    auto& traversal = components.get<ecs::VerticalTraversal>(entity);
    CHECK(traversal.active);
    CHECK(traversal.linkId == "t4_stairs");
    CHECK(components.get<ecs::Position>(entity).z == 0);
    CHECK(components.get<ecs::MoveIntent>(entity).x == doctest::Approx(0.0f));
    CHECK(components.get<ecs::MoveIntent>(entity).y == doctest::Approx(0.0f));
    CHECK(game::VerticalVisualZ(traversal) < 0.05f);

    for (int i = 0; i < 50; ++i) {
        system.Update(ecs, 1.0f / 60.0f, context);
    }
    CHECK_FALSE(traversal.active);
    CHECK(components.get<ecs::Position>(entity).z == 1);
    CHECK(components.get<ecs::Position>(entity).x == doctest::Approx(4.5f));
    CHECK(components.get<ecs::Position>(entity).y == doctest::Approx(3.5f));
    CHECK(traversal.cooldown > 0.0f);

    components.get<ecs::MoveIntent>(entity).y = 1.0f;
    for (int i = 0; i < 30; ++i) {
        system.Update(ecs, 1.0f / 60.0f, context);
    }
    CHECK(traversal.active);
    CHECK(traversal.fromZ == 1);
    CHECK(traversal.toZ == 0);
    for (int i = 0; i < 60; ++i) {
        system.Update(ecs, 1.0f / 60.0f, context);
    }
    CHECK_FALSE(traversal.active);
    CHECK(components.get<ecs::Position>(entity).z == 0);
    CHECK(components.get<ecs::Position>(entity).x == doctest::Approx(4.5f));
    CHECK(components.get<ecs::Position>(entity).y == doctest::Approx(4.5f));
}

TEST_CASE("M38-T4 ServerHost 权威路径完成上楼") {
    const std::filesystem::path root{ZL_SOURCE_DIR};
    server::ServerHost::Options options;
    options.configPath = (root / "config" / "game.json").string();
    options.mapDir = (root / "assets" / "maps" / "vertical_demo_m38").string();
    options.saveRoot =
        (std::filesystem::temp_directory_path() / "zl_m38_t9_t4").string();
    std::filesystem::remove_all(options.saveRoot);
    options.spawnDemoPopulation = false;
    options.spawnLocalPlayer = true;
    options.network = false;

    server::ServerHost host;
    std::string error;
    REQUIRE_MESSAGE(host.Init(options, &error), error);
    for (int i = 0; i < 240 &&
                    host.Simulation().Player() == entt::null; ++i) {
        host.RunForTicks(1);
    }
    const ecs::Entity player = host.Simulation().Player();
    REQUIRE(static_cast<bool>(player != entt::null));
    entt::registry& components = host.Simulation().Ecs().Registry();
    auto& position = components.get<ecs::Position>(player);
    position.x = 70.5f;
    position.y = 20.5f;
    position.z = 0;
    if (auto* rigid = components.try_get<ecs::RigidBody>(player);
        rigid != nullptr && rigid->body != nullptr) {
        host.Simulation().Physics().TeleportBody(rigid->body, 70.5f, 20.5f, 0);
    }
    components.get_or_emplace<ecs::MoveInput>(player).x = 1.0f;
    components.get_or_emplace<ecs::MoveInput>(player).y = -0.5f;

    host.RunForTicks(4);
    CHECK(components.get<ecs::Position>(player).z == 0);
    CHECK(components.all_of<ecs::VerticalTraversal>(player));
    for (int i = 0; i < 120 && components.get<ecs::Position>(player).z == 0; ++i) {
        host.RunForTicks(1);
    }
    auto& move = components.get<ecs::MoveInput>(player);
    move.x = 0.0f;
    move.y = 0.0f;
    host.RunForTicks(2);
    CHECK(components.get<ecs::Position>(player).z == 1);
    CHECK(components.get<ecs::Position>(player).x == doctest::Approx(70.5f));
    CHECK(components.get<ecs::Position>(player).y == doctest::Approx(19.5f));
    host.Shutdown();
}

TEST_CASE("M38-T4 手动请求、阻挡与死亡中断") {
    world::World world;
    LoadTraversalFixture(world);
    game::VerticalLinkRegistry links;
    links.Configure({TraversalLink()}, true);
    links.Refresh(world);

    ecs::EcsWorld ecs;
    const ecs::Entity entity = ecs.Create();
    entt::registry& components = ecs.Registry();
    components.emplace<ecs::Position>(entity, ecs::Position{4.5f, 4.5f, 0});
    components.emplace<ecs::Velocity>(entity, ecs::Velocity{});
    components.emplace<ecs::MoveIntent>(entity, ecs::MoveIntent{});
    components.emplace<ecs::PlayerTag>(entity);
    components.emplace<ecs::Health>(entity, ecs::Health{100.0f, 100.0f});
    components.emplace<ecs::VerticalTraversalBlocked>(entity);

    game::VerticalTraversalSystem system;
    game::VerticalTraversalSystem::Context context;
    context.links = &links;
    context.world = &world;
    context.autoStairs = false;
    context.stairsEnabled = true;

    system.Update(ecs, 1.0f / 60.0f, context);
    CHECK_FALSE(components.all_of<ecs::VerticalTraversal>(entity));

    components.remove<ecs::VerticalTraversalBlocked>(entity);
    components.get_or_emplace<ecs::VerticalTraversalRequest>(entity).pending =
        true;
    system.Update(ecs, 1.0f / 60.0f, context);
    CHECK(components.get<ecs::VerticalTraversal>(entity).active);

    auto& traversal = components.get<ecs::VerticalTraversal>(entity);
    traversal.progress = traversal.duration * 0.25f;
    components.emplace<ecs::HitReaction>(entity, ecs::HitReaction{0.1f});
    system.Update(ecs, 1.0f / 60.0f, context);
    CHECK_FALSE(traversal.active);
    CHECK(components.get<ecs::Position>(entity).z == 0);
    CHECK(components.get<ecs::Position>(entity).x == doctest::Approx(4.5f));
    CHECK(components.get<ecs::Position>(entity).y == doctest::Approx(4.5f));

    components.remove<ecs::HitReaction>(entity);
    components.get<ecs::Health>(entity).current = 100.0f;
    for (int i = 0; i < 30; ++i) {
        system.Update(ecs, 1.0f / 60.0f, context);
    }
    components.get_or_emplace<ecs::VerticalTraversalRequest>(entity).pending =
        true;
    system.Update(ecs, 1.0f / 60.0f, context);
    CHECK(traversal.active);
    traversal.progress = traversal.duration * 0.25f;
    components.get<ecs::Health>(entity).current = 0.0f;
    system.Update(ecs, 1.0f / 60.0f, context);
    CHECK_FALSE(traversal.active);
    CHECK(components.get<ecs::Position>(entity).z == 0);
    CHECK(components.get<ecs::Position>(entity).x == doctest::Approx(4.5f));
    CHECK(components.get<ecs::Position>(entity).y == doctest::Approx(4.5f));
}

TEST_CASE("M38-T5 逐层通行位图与 3D A* 楼梯边") {
    world::World world;
    LoadTraversalFixture(world);
    world::Chunk& chunk = world.GetOrCreateCell(0, 0).GetOrCreateChunk(0, 0);
    const ai::ChunkPassability bits = ai::BuildChunkPassability(chunk);
    CHECK_FALSE(bits.IsBlocked(1, 1, 0));
    CHECK(bits.IsBlocked(1, 1, 1));       // z=1 无地板
    CHECK_FALSE(bits.IsBlocked(4, 3, 1)); // 楼梯目标有地板

    ai::PathSnapshot snapshot(0, 0, 0, 0);
    snapshot.SetChunk(0, 0, bits);
    snapshot.SetLinks({TraversalLink()});
    CHECK(snapshot.LinksAt(4, 4, 0).size() == 1u);
    CHECK(snapshot.LinksAt(4, 3, 1).size() == 1u);

    const ai::AStarResult path = ai::PlanPath(snapshot, 1, 1, 0, 4, 3, 1);
    REQUIRE(path.outcome == ai::AStarResult::Outcome::Found);
    REQUIRE_FALSE(path.cells.empty());
    CHECK(path.cells.back().x == 4);
    CHECK(path.cells.back().y == 3);
    CHECK(path.cells.back().z == 1);
    CHECK(path.cost > 5.0f);

    const ai::AStarResult reverse = ai::PlanPath(snapshot, 4, 3, 1, 1, 1, 0);
    REQUIRE(reverse.outcome == ai::AStarResult::Outcome::Found);
    REQUIRE_FALSE(reverse.cells.empty());
    CHECK(reverse.cells.back().z == 0);

    ai::PathSnapshot noLink = snapshot;
    noLink.SetLinks({});
    CHECK(ai::PlanPath(noLink, 1, 1, 0, 4, 3, 1).outcome ==
          ai::AStarResult::Outcome::Unreachable);

    world::Chunk& targetChunk = world.GetOrCreateCell(0, 0).GetOrCreateChunk(0, 0);
    targetChunk.Square(4, 3, 1).ClearLayer(world::SquareLayer::Floor);
    ai::PathSnapshot noFloor(0, 0, 0, 0);
    noFloor.SetChunk(0, 0, ai::BuildChunkPassability(targetChunk));
    noFloor.SetLinks({TraversalLink()});
    CHECK(ai::PlanPath(noFloor, 1, 1, 0, 4, 3, 1).outcome ==
          ai::AStarResult::Outcome::Unreachable);

    world::World serviceWorld;
    LoadTraversalFixture(serviceWorld);
    world::Chunk& serviceChunk =
        serviceWorld.GetOrCreateCell(0, 0).GetOrCreateChunk(0, 0);
    ai::PathfindingService service(nullptr, ai::MapChunkBounds{0, 0, 1, 1});
    service.OnChunkLoaded(serviceChunk);
    service.SetVerticalLinks({TraversalLink()});
    CHECK(service.IsPassable(4, 3, 1));
    CHECK_FALSE(service.IsPassable(1, 1, 1));
    const std::uint64_t query = service.Submit(1, 1, 0, 4, 3, 1);
    ai::PathResult result;
    REQUIRE(service.TryTakeResult(&result));
    CHECK(result.queryId == query);
    CHECK(result.path.outcome == ai::AStarResult::Outcome::Found);
}

TEST_CASE("M38-T5 PathFollow 跨层请求、T4 续行与同层到达") {
    world::World world;
    LoadTraversalFixture(world);
    game::VerticalLinkRegistry links;
    links.Configure({TraversalLink()}, true);
    links.Refresh(world);
    REQUIRE(links.IsActive("t4_stairs"));
    const auto clickUp = game::ResolveVerticalClickGoal(links, 4, 4, 0);
    REQUIRE(clickUp.has_value());
    CHECK(clickUp->x == 4);
    CHECK(clickUp->y == 3);
    CHECK(clickUp->z == 1);
    const auto clickDown = game::ResolveVerticalClickGoal(links, 4, 3, 1);
    REQUIRE(clickDown.has_value());
    CHECK(clickDown->z == 0);

    ecs::EcsWorld ecs;
    const ecs::Entity entity = ecs.Create();
    entt::registry& components = ecs.Registry();
    components.emplace<ecs::Position>(entity, ecs::Position{4.5f, 4.5f, 0});
    components.emplace<ecs::MoveIntent>(entity, ecs::MoveIntent{});
    components.emplace<ecs::Health>(entity, ecs::Health{100.0f, 100.0f});
    ecs::PathRequest& request = components.emplace<ecs::PathRequest>(entity);
    request.state = ecs::PathStatus::Following;
    ecs::PathFollow& follow = components.emplace<ecs::PathFollow>(entity);
    follow.status = ecs::PathStatus::Following;
    follow.waypoints = {ecs::Waypoint{4.5f, 4.5f, 0},
                        ecs::Waypoint{4.5f, 3.5f, 1}};

    ai::PathFollowSystem pathFollow(nullptr);
    pathFollow.Update(ecs, 1.0f / 60.0f);
    auto& verticalRequest =
        components.get<ecs::VerticalTraversalRequest>(entity);
    CHECK(verticalRequest.pending);
    CHECK(verticalRequest.resumePath);
    CHECK(follow.index == 1);

    game::VerticalTraversalSystem traversalSystem;
    game::VerticalTraversalSystem::Context context;
    context.links = &links;
    context.world = &world;
    context.autoStairs = false;
    context.stairsEnabled = true;
    traversalSystem.Update(ecs, 1.0f / 60.0f, context);
    auto& traversal = components.get<ecs::VerticalTraversal>(entity);
    CHECK(traversal.active);
    CHECK(traversal.resumePath);
    CHECK(follow.status == ecs::PathStatus::Following);
    CHECK(follow.waypoints.size() == 2u);

    for (int i = 0; i < 60; ++i) {
        traversalSystem.Update(ecs, 1.0f / 60.0f, context);
    }
    CHECK_FALSE(traversal.active);
    CHECK(components.get<ecs::Position>(entity).z == 1);
    CHECK(follow.status == ecs::PathStatus::Following);
    pathFollow.Update(ecs, 1.0f / 60.0f);
    CHECK(follow.status == ecs::PathStatus::Arrived);
    CHECK(request.state == ecs::PathStatus::Arrived);
}

TEST_CASE("M38-T5 跨层等待超时回到同层") {
    ecs::EcsWorld ecs;
    const ecs::Entity entity = ecs.Create();
    entt::registry& components = ecs.Registry();
    components.emplace<ecs::Position>(entity, ecs::Position{2.5f, 2.5f, 0});
    components.emplace<ecs::MoveIntent>(entity, ecs::MoveIntent{});
    components.emplace<ecs::Health>(entity, ecs::Health{100.0f, 100.0f});
    ecs::PathRequest& request = components.emplace<ecs::PathRequest>(entity);
    request.state = ecs::PathStatus::Following;
    request.goalX = 4;
    request.goalY = 3;
    request.goalZ = 1;
    ecs::PathFollow& follow = components.emplace<ecs::PathFollow>(entity);
    follow.status = ecs::PathStatus::Following;
    follow.waypoints = {ecs::Waypoint{4.5f, 3.5f, 1}};

    ai::PathFollowSystem pathFollow(nullptr);
    for (int i = 0; i < 100; ++i) {
        pathFollow.Update(ecs, 1.0f / 60.0f);
    }
    CHECK(follow.status == ecs::PathStatus::Failed);
    CHECK(request.goalZ == 0);
    CHECK(request.state == ecs::PathStatus::Failed);
}

TEST_CASE("M38-T5 AI 目标带 z 并沿楼梯追到上层") {
    world::World world;
    LoadTraversalFixture(world);
    ai::PathfindingService service(nullptr, ai::MapChunkBounds{0, 0, 1, 1});
    service.OnChunkLoaded(world.GetOrCreateCell(0, 0).GetOrCreateChunk(0, 0));
    service.SetVerticalLinks({TraversalLink()});

    ecs::EcsWorld ecs;
    entt::registry& components = ecs.Registry();
    const ecs::Entity player = ecs.CreateWithStableId(500);
    components.emplace<ecs::PlayerTag>(player);
    components.emplace<ecs::Position>(player, ecs::Position{4.5f, 3.5f, 1});
    components.emplace<ecs::Health>(player, ecs::Health{100.0f, 100.0f});

    const ecs::Entity zombie = ecs.CreateWithStableId(501);
    components.emplace<ecs::Position>(zombie, ecs::Position{4.5f, 4.5f, 0});
    components.emplace<ecs::Health>(zombie, ecs::Health{100.0f, 100.0f});
    ecs::AiState& ai = components.emplace<ecs::AiState>(zombie);
    ai.status = ecs::AiStatus::Chase;
    ai.targetId = ecs.IdOf(player).id;
    ecs::PerceptionState& perception =
        components.emplace<ecs::PerceptionState>(zombie);
    perception.lastKnownX = 4.5f;
    perception.lastKnownY = 3.5f;
    perception.lastKnownZ = 1;
    ecs::PathRequest& request = components.emplace<ecs::PathRequest>(zombie);
    components.emplace<ecs::PathFollow>(zombie);
    components.emplace<ecs::MoveIntent>(zombie);

    ai::AiSystem aiSystem([](int, int) { return true; });
    aiSystem.SetWalkableQuery3D(
        [&world](int x, int y, int z) { return !game::IsSquareBlocked(world, x, y, z); });
    aiSystem.Update(ecs, 1.0f / 60.0f);
    CHECK(request.goalX == 4);
    CHECK(request.goalY == 3);
    CHECK(request.goalZ == 1);
    CHECK(request.newRequest);

    ai::PathFollowSystem pathFollow(&service);
    pathFollow.Update(ecs, 1.0f / 60.0f);  // submit
    pathFollow.Update(ecs, 1.0f / 60.0f);  // consume result + request traversal
    CHECK(components.get<ecs::PathFollow>(zombie).status ==
          ecs::PathStatus::Following);
    CHECK(components.get_or_emplace<ecs::VerticalTraversalRequest>(zombie).pending);

    game::VerticalTraversalSystem traversalSystem;
    game::VerticalTraversalSystem::Context context;
    game::VerticalLinkRegistry links;
    links.Configure({TraversalLink()}, true);
    links.Refresh(world);
    context.links = &links;
    context.world = &world;
    context.autoStairs = false;
    context.stairsEnabled = true;
    for (int i = 0; i < 90; ++i) {
        traversalSystem.Update(ecs, 1.0f / 60.0f, context);
        pathFollow.Update(ecs, 1.0f / 60.0f);
    }
    CHECK(components.get<ecs::Position>(zombie).z == 1);
}

TEST_CASE("M38-T6 服务器拒绝跨层建造命令") {
    const std::filesystem::path root{ZL_SOURCE_DIR};
    server::ServerHost::Options options;
    options.configPath = (root / "config" / "game.json").string();
    options.mapDir = (root / "assets" / "maps" / "vertical_demo_m38").string();
    options.saveRoot =
        (std::filesystem::temp_directory_path() / "zl_m38_t9_t6").string();
    std::filesystem::remove_all(options.saveRoot);
    options.spawnDemoPopulation = false;
    options.spawnLocalPlayer = true;
    options.network = false;

    server::ServerHost host;
    std::string error;
    REQUIRE_MESSAGE(host.Init(options, &error), error);
    for (int i = 0; i < 240 &&
                    host.Simulation().Player() == entt::null; ++i) {
        host.RunForTicks(1);
    }
    const ecs::Entity player = host.Simulation().Player();
    REQUIRE(static_cast<bool>(player != entt::null));

    entt::registry& registry = host.Simulation().Ecs().Registry();
    ecs::Entity upperContainer = entt::null;
    for (int i = 0; i < 240; ++i) {
        upperContainer = game::FindNearestLootContainer(
            host.Simulation().Ecs(), 71.5f, 23.5f, 1, 3.0f);
        if (upperContainer != entt::null) {
            break;
        }
        host.RunForTicks(1);
    }
    REQUIRE(static_cast<bool>(upperContainer != entt::null));
    CHECK(registry.get<ecs::Position>(upperContainer).z == 1);
    auto& position = registry.get<ecs::Position>(player);
    position.x = 70.5f;
    position.y = 20.5f;
    position.z = 1;
    if (auto* rigid = registry.try_get<ecs::RigidBody>(player);
        rigid != nullptr && rigid->body != nullptr) {
        host.Simulation().Physics().TeleportBody(rigid->body, 70.5f, 20.5f, 1);
    }

    error.clear();
    CHECK_FALSE(server::ServerHostTestAccess::PlaceStructure(
        host, player, 70, 20, 0, &error));
    CHECK(error.find("底层") != std::string::npos);

    error.clear();
    CHECK_FALSE(server::ServerHostTestAccess::ToggleDoor(
        host, player, 70, 20, &error));
    CHECK(error.find("底层") != std::string::npos);
    host.Shutdown();
}

TEST_CASE("M38-T7 可见楼层、当前层 alpha 与天气雾层") {
    const render::FloorView outdoor =
        render::VisibleFloors(1, false, 1, 1, false);
    CHECK(outdoor.playerZ == 1);
    CHECK(outdoor.currentZ == 1);
    CHECK(outdoor.minZ == 0);
    CHECK(outdoor.maxZ == 2);
    CHECK(outdoor.Contains(0));
    CHECK(outdoor.Contains(1));
    CHECK(outdoor.Contains(2));
    CHECK_FALSE(outdoor.Contains(3));
    CHECK(outdoor.IsCurrent(1));
    CHECK_FALSE(outdoor.IsCurrent(0));

    const render::FloorView indoor =
        render::VisibleFloors(1, true, 0, 3, false);
    CHECK(indoor.minZ == 1);
    CHECK(indoor.maxZ == 2);

    const render::FloorView currentOnly =
        render::VisibleFloors(0, false, 0, 0, false);
    CHECK(currentOnly.minZ == 0);
    CHECK(currentOnly.maxZ == 0);
    CHECK_FALSE(currentOnly.Contains(1));

    const render::FloorView basement =
        render::VisibleFloors(-1, true, 1, 1, true);
    CHECK(basement.minZ == -1);
    CHECK(basement.maxZ == -1);
    CHECK(basement.Contains(-1));
    CHECK_FALSE(basement.Contains(0));
    CHECK_FALSE(basement.Contains(1));
    const render::FloorView groundHiddenBasement =
        render::VisibleFloors(0, false, 1, 1, false);
    CHECK(groundHiddenBasement.minZ == 0);
    CHECK(groundHiddenBasement.maxZ == 1);
    CHECK_FALSE(groundHiddenBasement.Contains(-1));
    const render::FloorView basementDisabled =
        render::VisibleFloors(-1, true, 1, 1, true, false);
    CHECK(basementDisabled.currentZ == 0);
    CHECK(basementDisabled.minZ == 0);
    CHECK(basementDisabled.maxZ == 0);

    CHECK(render::FloorAlphaFor(1, 1) == doctest::Approx(1.0f));
    CHECK(render::FloorAlphaFor(0, 1) ==
          doctest::Approx(render::kFloorBelowAlpha));
    CHECK(render::FloorAlphaFor(2, 1) ==
          doctest::Approx(render::kFloorAboveAlpha));
    CHECK((render::ApplyFloorAlpha(0xFFFFFFFFu, 0, 1) >> 24U) == 115U);
    CHECK((render::ApplyFloorAlpha(0xFFFFFFFFu, 2, 1) >> 24U) == 89U);
    CHECK(render::VisibleWeatherFogLayerCount(outdoor) == 2);
    CHECK(render::VisibleWeatherFogLayerCount(currentOnly) == 1);
}

TEST_CASE("M39-T10 chunk maxLevel 收窄楼层，玩家当前层保留") {
    const render::FloorView outdoor =
        render::VisibleFloors(1, false, 1, 1, false);
    const render::FloorView clamped = render::ClampFloorsToMaxLevel(outdoor, 1);
    CHECK(clamped.minZ == 0);
    CHECK(clamped.maxZ == 1);
    CHECK(clamped.Contains(1));
    CHECK_FALSE(clamped.Contains(2));

    const render::FloorView noData = render::ClampFloorsToMaxLevel(outdoor, -2);
    CHECK(noData.maxZ == outdoor.maxZ);

    const render::FloorView upper =
        render::VisibleFloors(3, false, 1, 1, false);
    const render::FloorView keepCurrent = render::ClampFloorsToMaxLevel(upper, 1);
    CHECK(keepCurrent.maxZ == 3);
    CHECK(keepCurrent.Contains(3));
    CHECK(keepCurrent.minZ == 2);
}

TEST_CASE("M38-T7 实体、剖切与遮挡只作用于玩家当前层") {
    render::AtlasFrame frame;
    frame.w = 32;
    frame.h = 48;
    render::DrawItem entity;
    game::RenderCollectSystem::FillEntityDrawItem(
        10.0f, 20.0f, 1, 0xFFFFFFFFu, 7u, frame, BGFX_INVALID_HANDLE, 0,
        &entity, -1, 1);
    CHECK(entity.z == 1);
    CHECK(entity.floorRelative == 0);
    CHECK(entity.currentFloor);
    CHECK(entity.color == 0xFFFFFFFFu);

    game::RenderCollectSystem::FillEntityDrawItem(
        10.0f, 20.0f, 0, 0xFFFFFFFFu, 7u, frame, BGFX_INVALID_HANDLE, 0,
        &entity, -1, 1);
    CHECK(entity.floorRelative == -1);
    CHECK_FALSE(entity.currentFloor);
    CHECK((entity.color >> 24U) == 115U);

    game::RenderCollectSystem::FillEntityDrawItem(
        10.0f, 20.0f, 2, 0xFFFFFFFFu, 7u, frame, BGFX_INVALID_HANDLE, 0,
        &entity, -1, 1);
    CHECK(entity.floorRelative == 1);
    CHECK_FALSE(entity.currentFloor);
    CHECK((entity.color >> 24U) == 89U);

    std::vector<render::DrawItem> items(3);
    items[0].z = 1;
    items[0].roomId = 7;
    items[0].color = 0xFFFFFFFFu;
    items[1].z = 2;
    items[1].roomId = 7;
    items[1].color = 0xFFFFFFFFu;
    items[2].z = 3;
    items[2].roomId = 8;
    items[2].color = 0xFFFFFFFFu;
    CHECK(game::RenderCollectSystem::CutawayUpperLayersInRooms(
              {7}, items, 1) == 1U);
    CHECK((items[0].color >> 24U) == 255U);
    CHECK((items[1].color >> 24U) == 0U);
    CHECK((items[2].color >> 24U) == 255U);

    render::DrawItem roof;
    roof.z = 2;
    roof.isRoof = true;
    roof.roofOwnerRoom = 7;
    roof.gx = 4;
    roof.diag = 9;
    render::CutawaySquareMap squares;
    CHECK(render::ShouldHideUpper(roof, {7}, {}, {}, -1, squares, true, 1));
    render::DrawItem current = roof;
    current.z = 1;
    CHECK_FALSE(render::ShouldHideUpper(current, {7}, {}, {}, -1, squares,
                                        true, 1));
    current.z = 2;
    CHECK_FALSE(render::ShouldHideUpper(current, {7}, {}, {}, -1, squares,
                                        true, 2));

    render::DrawItem player;
    player.stage = 1;
    player.z = 1;
    player.layer = game::RenderCollectSystem::kEntityLayerBase;
    player.tieBreaker = 11;
    player.rect = {0.0f, 0.0f, 32.0f, 64.0f};
    player.color = 0xFFFFFFFFu;
    render::DrawItem wallCurrent;
    wallCurrent.stage = 1;
    wallCurrent.z = 1;
    wallCurrent.layer = static_cast<int>(world::SquareLayer::Wall);
    wallCurrent.rect = {4.0f, 4.0f, 40.0f, 80.0f};
    wallCurrent.color = 0xFFFFFFFFu;
    render::DrawItem wallBelow = wallCurrent;
    wallBelow.z = 0;
    std::vector<render::DrawItem> occluders{player, wallCurrent, wallBelow};
    CHECK(game::RenderCollectSystem::FadeOccludingWalls(
              player.rect, 0, 0x59u, occluders, 1) == 1U);
    CHECK((occluders[1].color >> 24U) == 0x59U);
    CHECK((occluders[2].color >> 24U) == 0xFFU);
}

TEST_CASE("M38-T7 相机与鼠标按视觉楼层对齐") {
    const glm::vec2 ground = render::ToScreen(10.0f, 20.0f, 0);
    const glm::vec2 target = game::VerticalCameraTarget(10.0f, 20.0f, 1.0f);
    CHECK(target.x == doctest::Approx(ground.x));
    CHECK(target.y ==
          doctest::Approx(ground.y - static_cast<float>(core::kFloorPx)));
    const render::GridPick pick =
        render::PickCellUnbounded(render::ToScreen(10.0f, 20.0f, 1), 1);
    CHECK(pick.x == 10);
    CHECK(pick.y == 20);
    CHECK(pick.z == 1);
}

TEST_CASE("M38-T8 逐层视野键、记忆与回退策略") {
    using namespace zl::render;
    CHECK(FogCellKey(3, -2, 0) != FogCellKey(3, -2, 1));
    CHECK(FogCellKey(3, -2, 1) == FogCellKey(3, -2, 1));
    CHECK(FogCellKey(3, -2, 0) != FogCellKey(-2, 3, 0));

    FogLayerState lower;
    lower.Reset(-1, -1, 3, 3);
    FogLayerState upper;
    upper.Reset(-1, -1, 3, 3);
    REQUIRE(lower.At(0, 0) != nullptr);
    REQUIRE(upper.At(0, 0) != nullptr);
    lower.At(0, 0)->seen = true;
    CHECK(lower.At(0, 0)->seen);
    CHECK_FALSE(upper.At(0, 0)->seen);
    CHECK(FogCellKey(0, 0, 0) != FogCellKey(0, 0, 1));

    CHECK(FogLayerUpdateFor(1, 1, true, true) == FogLayerUpdate::Full);
    CHECK(FogLayerUpdateFor(0, 1, true, true) ==
          FogLayerUpdate::MemoryOnly);
    CHECK(FogLayerUpdateFor(2, 1, true, true) ==
          FogLayerUpdate::MemoryOnly);
    CHECK(FogLayerUpdateFor(0, 1, true, false) == FogLayerUpdate::Skip);
    CHECK(FogLayerUpdateFor(0, 1, false, true) == FogLayerUpdate::Skip);
}

TEST_CASE("M38-T8 同层光照、地下室天气与室内暗度") {
    using namespace zl::render;
    CHECK(LightReachesFloor(1, 1));
    CHECK_FALSE(LightReachesFloor(1, 0));
    CHECK_FALSE(LightReachesFloor(0, 1));
    CHECK(LightReachesFloor(-1, -1));
    CHECK_FALSE(WeatherFogLayerEnabled(-1, -1, true));
    CHECK_FALSE(WeatherFogLayerEnabled(-1, 0, true));
    CHECK(WeatherFogLayerEnabled(0, 0, true));
    CHECK(WeatherFogLayerEnabled(1, 1, true));
    CHECK_FALSE(WeatherFogLayerEnabled(0, 1, false));
    CHECK(WeatherFogLayerEnabled(1, 1, false));
    CHECK(IndoorAmbientAt(7, 0));
    CHECK_FALSE(IndoorAmbientAt(-1, 0));
    CHECK(IndoorAmbientAt(-1, -1));
}

TEST_CASE("M38-T8 光照遮挡按 z 取格") {
    world::World world;
    world::Chunk& chunk =
        world.GetOrCreateCell(0, 0).GetOrCreateChunk(0, 0);
    chunk.SetState(world::ChunkState::Loading);
    chunk.SetState(world::ChunkState::Loaded);
    chunk.Square(2, 2, 0).AddObject(world::SquareLayer::Wall,
                                    {"wall.brick", 0, 0, true});
    game::AssetProvider assets;

    CHECK(game::LightOccluderAt(world, assets, 2, 2, 0) ==
          render::LightCellOccluder::Wall);
    CHECK(game::LightOccluderAt(world, assets, 2, 2, 1) ==
          render::LightCellOccluder::Clear);
    const render::LightOccluderGrid lower =
        game::BuildLightOccluderGrid(world, assets, 2.5f, 2.5f, 0, 2.0f);
    const render::LightOccluderGrid upper =
        game::BuildLightOccluderGrid(world, assets, 2.5f, 2.5f, 1, 2.0f);
    CHECK(lower.At(2, 2) == render::LightCellOccluder::Wall);
    CHECK(upper.At(2, 2) == render::LightCellOccluder::Clear);
}

TEST_CASE("M38-T8 逐层视野与天气配置默认值") {
    zl::core::Config shipped;
    REQUIRE_MESSAGE(shipped.LoadFile(std::string(ZL_SOURCE_DIR) +
                                     "/config/game.json"),
                    "config/game.json 加载失败");
    CHECK(shipped.Get<bool>("render.verticalFov", false));
    CHECK(shipped.Get<bool>("render.verticalWeatherFog", false));
}



TEST_CASE("M38-T9 负 z ChunkDiff、Position、实体快照与世界声音") {
    MESSAGE("sizeof(Chunk)=" << sizeof(world::Chunk)
            << " sizeof(GridSquare)=" << sizeof(world::GridSquare));
    world::Chunk chunk(0, 0);
    chunk.Square(1, 2, -1).SetFloor({"tile.floor.wood"});
    chunk.CaptureBaseline();
    chunk.Square(1, 2, -1).AddObject(world::SquareLayer::Wall,
                                     {"wall.brick", 0, 0, true});

    save::ChunkDiff diff;
    std::string error;
    REQUIRE(save::CaptureChunkDiff(chunk, &diff, &error));
    REQUIRE(diff.squares.size() == 1u);
    CHECK(diff.squares[0].z == -1);
    CHECK(save::ValidateChunkDiff(diff, &error));
    const std::vector<std::uint8_t> diffBytes =
        save::EncodeChunkDiff(diff, &error);
    REQUIRE_MESSAGE(!diffBytes.empty(), error);
    save::ChunkDiff decodedDiff;
    REQUIRE(save::DecodeChunkDiff(diffBytes, &decodedDiff, &error));
    REQUIRE(decodedDiff.squares.size() == 1u);
    CHECK(decodedDiff.squares[0].z == -1);
    world::Chunk loaded(0, 0);
    REQUIRE(save::ApplyChunkDiff(decodedDiff, loaded, &error));
    REQUIRE_FALSE(loaded.Square(1, 2, -1).Layer(world::SquareLayer::Wall).empty());

    net::ReplicationRegistry replication;
    REQUIRE(game::RegisterEntityReplicationComponents(replication));
    ecs::EcsWorld source;
    const entt::entity entity = source.CreateWithStableId(100);
    entt::registry& sourceComponents = source.Registry();
    sourceComponents.emplace<ecs::Position>(entity, ecs::Position{1.0f, 2.0f, -1});
    sourceComponents.emplace<ecs::Health>(entity, ecs::Health{100.0f, 100.0f});
    sourceComponents.emplace<ecs::SpriteRef>(
        entity, ecs::SpriteRef{ecs::HashName("character.placeholder"), 0,
                               0xFFFFFFFFu});
    sourceComponents.emplace<ecs::PlayerTag>(entity);
    sourceComponents.emplace<ecs::NetworkOwner>(entity, ecs::NetworkOwner{100});
    game::EntityReplicationProducer producer(
        source, replication, game::EntityReplicationProducer::Options{10.0f, 16});
    const net::ReplicationSnapshot full =
        producer.BuildFull(1, 1.0f, 2.0f, &error);
    REQUIRE_MESSAGE(error.empty(), error);
    const std::vector<std::uint8_t> replicationBytes =
        net::EncodeReplicationSnapshot(full, replication, &error);
    REQUIRE_MESSAGE(!replicationBytes.empty(), error);
    net::ReplicationSnapshot decodedReplication;
    REQUIRE(net::DecodeReplicationSnapshot(replicationBytes, replication,
                                           &decodedReplication, &error));
    game::EntityReplicationClient client;
    REQUIRE(client.Apply(decodedReplication, &error));
    const game::ReplicatedActor* actor = client.Find(100);
    REQUIRE(actor != nullptr);
    REQUIRE(actor->hasPosition);
    CHECK(actor->position.z == -1);

    save::ComponentRegistry components;
    REQUIRE(save::RegisterBuiltinComponents(components, &error));
    ecs::EcsWorld savedWorld;
    const ecs::Entity savedEntity = savedWorld.CreateWithStableId(200);
    savedWorld.Registry().emplace<ecs::Position>(
        savedEntity, ecs::Position{5.0f, 6.0f, -1});
    save::SavedEntity saved;
    REQUIRE(save::CaptureEntity(savedWorld, savedEntity, components, &saved, &error));
    save::EntitySnapshot snapshot;
    snapshot.entities.push_back(saved);
    const std::vector<std::uint8_t> entityBytes =
        save::EncodeEntitySnapshot(snapshot, &error);
    REQUIRE_MESSAGE(!entityBytes.empty(), error);
    save::EntitySnapshot decodedSnapshot;
    REQUIRE(save::DecodeEntitySnapshot(entityBytes, &decodedSnapshot, &error));
    REQUIRE(decodedSnapshot.entities.size() == 1u);
    ecs::EcsWorld loadedWorld;
    const ecs::Entity loadedEntity =
        loadedWorld.CreateWithStableId(decodedSnapshot.entities[0].stableId);
    REQUIRE(save::ApplyEntity(decodedSnapshot.entities[0], loadedWorld,
                              loadedEntity, components, &error));
    const auto* loadedPosition = loadedWorld.Registry().try_get<ecs::Position>(loadedEntity);
    REQUIRE(loadedPosition != nullptr);
    CHECK(loadedPosition->z == -1);

    net::WorldSoundEvent sound;
    sound.sourcePlayerStableId = 9007199254740993ull;
    sound.x = 12.5f;
    sound.y = -3.25f;
    sound.z = -1;
    sound.radius = 28.0f;
    sound.type = 1;
    sound.clip = "gunshot";
    const std::vector<std::uint8_t> soundBytes =
        net::EncodeWorldSound(sound, &error);
    REQUIRE_MESSAGE(!soundBytes.empty(), error);
    net::WorldSoundEvent decodedSound;
    REQUIRE(net::DecodeWorldSound(soundBytes, &decodedSound, &error));
    CHECK(decodedSound.z == -1);
}

TEST_CASE("M38-T9 负层物理、通行、寻路、楼梯与渲染偏移") {
    world::World world;
    world::Chunk& chunk =
        world.GetOrCreateCell(0, 0).GetOrCreateChunk(0, 0);
    chunk.SetState(world::ChunkState::Loading);
    chunk.SetState(world::ChunkState::Loaded);
    for (int y = 1; y <= 5; ++y) {
        for (int x = 1; x <= 5; ++x) {
            chunk.Square(x, y, -1).SetFloor({"tile.floor.wood"});
        }
    }
    chunk.Square(4, 3, 0).SetFloor({"tile.floor.wood"});

    world::VerticalLink link;
    link.id = "t9_basement_stairs";
    link.from = {4, 4, -1};
    link.to = {4, 3, 0};
    link.facing = world::VerticalLinkFacing::North;
    game::VerticalLinkRegistry links;
    links.Configure({link}, true);
    links.Refresh(world);
    REQUIRE(links.IsActive("t9_basement_stairs"));
    const auto click = game::ResolveVerticalClickGoal(links, 4, 4, -1);
    REQUIRE(click.has_value());
    CHECK(click->z == 0);

    game::VerticalTraversalStartInput input;
    input.moveX = 0.0f;
    input.moveY = -1.0f;
    input.autoStairs = true;
    input.stairsEnabled = true;
    const auto start = game::TryStartVerticalTraversal(
        links, world, ecs::Position{4.5f, 4.5f, -1}, input);
    REQUIRE(start.has_value());
    CHECK(start->link->from.z == -1);
    CHECK(start->link->to.z == 0);
    CHECK_FALSE(start->reversed);

    const ai::ChunkPassability bits = ai::BuildChunkPassability(chunk);
    CHECK_FALSE(bits.IsBlocked(1, 1, -1));
    CHECK_FALSE(bits.IsBlocked(1, 1, 0));
    ai::PathSnapshot pathSnapshot(0, 0, 0, 0);
    pathSnapshot.SetChunk(0, 0, bits);
    pathSnapshot.SetLinks({link});
    const ai::AStarResult path =
        ai::PlanPath(pathSnapshot, 1, 1, -1, 4, 3, 0);
    REQUIRE(path.outcome == ai::AStarResult::Outcome::Found);
    REQUIRE_FALSE(path.cells.empty());
    CHECK(path.cells.back().z == 0);

    world::Chunk staticChunk(0, 0);
    staticChunk.Square(2, 2, -1).AddObject(world::SquareLayer::Wall,
                                          {"wall.brick", 0, 0, true});
    staticChunk.Square(3, 2, 0).AddObject(world::SquareLayer::Wall,
                                         {"wall.brick", 0, 0, true});
    physics::PhysicsWorld physics;
    physics.BuildChunkStatics(0, 0, staticChunk);
    CHECK(physics.StaticBodyCount() == 2u);
    physics.RemoveChunkStatics(0, 0);
    physics.SetBuildBasement(false);
    physics.BuildChunkStatics(0, 0, staticChunk);
    CHECK(physics.StaticBodyCount() == 1u);

    CHECK(game::HasStandableFloor(world, 1, 1, -1));
    CHECK_FALSE(game::HasStandableFloor(world, 1, 1, 1));
    CHECK_FALSE(game::IsSquareBlocked(world, 1, 1, -1));
    CHECK(render::ToScreen(0.0f, 0.0f, -1).y -
              render::ToScreen(0.0f, 0.0f, 0).y ==
          doctest::Approx(96.0f));
    CHECK(render::FogCellKey(1, 1, -1) != render::FogCellKey(1, 1, 0));
    render::CutawayProbe probe;
    probe.key = {2, 2, -1};
    probe.roomId = 12;
    render::CutawayRules cutawayRules;
    CHECK(render::IsCutawaySquareTarget(probe, {12}, cutawayRules));
}

TEST_CASE("M38-T9 地下室地图、旧地图与回退过滤") {
    const std::filesystem::path root{ZL_SOURCE_DIR};
    world::MapLoader::Meta meta;
    std::string error;
    REQUIRE(world::MapLoader::LoadMeta(
        (root / "assets" / "maps" / "vertical_demo_m38").string(), &meta,
        &error));
    REQUIRE(meta.verticalLinks.size() == 2u);
    CHECK(meta.verticalLinks[1].id == "m38_house_basement_stairs");
    CHECK(meta.verticalLinks[1].from.z == -1);
    CHECK(meta.verticalLinks[1].to.z == 0);

    world::ChunkData data;
    const auto loadBegin = std::chrono::steady_clock::now();
    REQUIRE(world::MapLoader::LoadChunk(meta, 6, 2, &data, &error));
    const double loadMs = std::chrono::duration<double, std::milli>(
                              std::chrono::steady_clock::now() - loadBegin)
                              .count();
    MESSAGE("M38-T9 LoadChunk(6,2)=" << loadMs << "ms");
    CHECK(data.fromFile);
    bool basementFloor = false;
    bool basementWall = false;
    bool basementWindow = false;
    for (const world::ChunkObjectData& object : data.objects) {
        if (object.z >= 0) {
            continue;
        }
        basementFloor = basementFloor ||
                        (object.layer == world::SquareLayer::Floor &&
                         object.sprite == "tile.floor.wood");
        basementWall = basementWall || object.sprite == "wall.brick";
        basementWindow = basementWindow || object.sprite.starts_with("wall.window");
    }
    CHECK(basementFloor);
    CHECK(basementWall);
    world::ChunkData basementEast;
    REQUIRE(world::MapLoader::LoadChunk(meta, 7, 2, &basementEast, &error));
    bool basementCrate = false;
    for (const world::ChunkObjectData& object : basementEast.objects) {
        if (object.z == -1 && object.sprite == "object.crate") {
            basementCrate = true;
        }
    }
    CHECK(basementCrate);
    CHECK_FALSE(basementWindow);
    bool basementRoom = false;
    for (const world::RoomRectData& room : data.rooms) {
        basementRoom = basementRoom ||
                       (room.z == -1 && room.name == "m38_house_basement");
    }
    CHECK(basementRoom);

    world::ChunkData filtered = data;
    world::RemoveBasementContent(filtered);
    for (const world::ChunkObjectData& object : filtered.objects) {
        CHECK(object.z >= 0);
    }
    for (const world::RoomRectData& room : filtered.rooms) {
        CHECK(room.z >= 0);
    }
    CHECK(filtered.objects.size() < data.objects.size());

    world::Chunk chunk(6, 2);
    world::ApplyChunkData(data, chunk);
    CHECK((chunk.NonEmptyZMask() & core::FloorMaskBit(-1)) != 0);
    CHECK(chunk.Square(9, 1, -1).HasFloor());
    physics::PhysicsWorld mapPhysics;
    const auto physicsBegin = std::chrono::steady_clock::now();
    mapPhysics.BuildChunkStatics(6, 2, chunk);
    const double physicsMs = std::chrono::duration<double, std::milli>(
                                 std::chrono::steady_clock::now() - physicsBegin)
                                 .count();
    MESSAGE("M38-T9 BuildChunkStatics(6,2)=" << physicsMs
            << "ms bodies=" << mapPhysics.StaticBodyCount());
    mapPhysics.RemoveChunkStatics(6, 2);
    chunk.ClearFloor(-1);
    CHECK((chunk.NonEmptyZMask() & core::FloorMaskBit(-1)) == 0);
    CHECK_FALSE(chunk.Square(9, 1, -1).HasFloor());

    world::MapLoader::Meta legacy;
    REQUIRE(world::MapLoader::LoadMeta(
        (root / "assets" / "maps" / "village_demo").string(), &legacy, &error));
    CHECK(legacy.verticalLinks.empty());

    core::Config config;
    REQUIRE_MESSAGE(config.LoadFile(root / "config" / "game.json"),
                    "config/game.json 加载失败");
    CHECK(config.Get<bool>("vertical.basement", false));
}

TEST_CASE("M38-T9 服务器接受地下室落点") {
    const std::filesystem::path root{ZL_SOURCE_DIR};
    server::ServerHost::Options options;
    options.configPath = (root / "config" / "game.json").string();
    options.mapDir = (root / "assets" / "maps" / "vertical_demo_m38").string();
    options.saveRoot =
        (std::filesystem::temp_directory_path() / "zl_m38_t9_place").string();
    std::filesystem::remove_all(options.saveRoot);
    options.spawnDemoPopulation = false;
    options.spawnLocalPlayer = true;
    options.network = false;

    server::ServerHost host;
    std::string error;
    REQUIRE_MESSAGE(host.Init(options, &error), error);
    for (int i = 0; i < 240 &&
                    host.Simulation().Player() == entt::null; ++i) {
        host.RunForTicks(1);
    }
    CHECK(host.Simulation().BasementEnabled());
    const ecs::Entity player = host.Simulation().Player();
    REQUIRE(static_cast<bool>(player != entt::null));
    server::ServerHostTestAccess::PlacePlayer(host, player, 70.5f, 20.5f, -1);
    CHECK(host.Simulation().Ecs().Registry().get<ecs::Position>(player).z == -1);
    host.Shutdown();
}



TEST_CASE("M38-T9 ServerHost 下楼到地下室并返回") {
    const std::filesystem::path root{ZL_SOURCE_DIR};
    server::ServerHost::Options options;
    options.configPath = (root / "config" / "game.json").string();
    options.mapDir = (root / "assets" / "maps" / "vertical_demo_m38").string();
    options.saveRoot =
        (std::filesystem::temp_directory_path() / "zl_m38_t9_descent").string();
    std::filesystem::remove_all(options.saveRoot);
    options.spawnDemoPopulation = false;
    options.spawnLocalPlayer = true;
    options.network = false;

    server::ServerHost host;
    std::string error;
    REQUIRE_MESSAGE(host.Init(options, &error), error);
    for (int i = 0; i < 240 &&
                    host.Simulation().Player() == entt::null; ++i) {
        host.RunForTicks(1);
    }
    const ecs::Entity player = host.Simulation().Player();
    REQUIRE(static_cast<bool>(player != entt::null));
    entt::registry& registry = host.Simulation().Ecs().Registry();
    server::ServerHostTestAccess::PlacePlayer(host, player, 69.5f, 19.5f, 0);
    auto& position = registry.get<ecs::Position>(player);
    position.x = 69.5f;
    position.y = 19.5f;
    position.z = 0;
    if (auto* rigid = registry.try_get<ecs::RigidBody>(player);
        rigid != nullptr && rigid->body != nullptr) {
        host.Simulation().Physics().TeleportBody(rigid->body, 69.5f, 19.5f, 0);
    }
    registry.get_or_emplace<ecs::MoveInput>(player).x = 0.0f;
    registry.get_or_emplace<ecs::MoveInput>(player).y = 1.0f;
    for (int i = 0; i < 180 && position.z == 0; ++i) {
        host.RunForTicks(1);
    }
    CHECK(position.z == -1);
    CHECK(position.x == doctest::Approx(69.5f));
    CHECK(position.y == doctest::Approx(20.5f));

    auto& move = registry.get<ecs::MoveInput>(player);
    move.x = 0.0f;
    move.y = 0.0f;
    host.RunForTicks(30);
    move.x = 0.0f;
    move.y = -1.0f;
    for (int i = 0; i < 180 && position.z == -1; ++i) {
        host.RunForTicks(1);
    }
    CHECK(position.z == 0);
    CHECK(position.x == doctest::Approx(69.5f));
    CHECK(position.y == doctest::Approx(19.5f));
    move.x = 0.0f;
    move.y = 0.0f;
    host.Shutdown();
}



TEST_CASE("M38-T10 验收地图三层内容、窗与楼板边缘") {
    const std::filesystem::path root{ZL_SOURCE_DIR};
    world::MapLoader::Meta meta;
    std::string error;
    REQUIRE(world::MapLoader::LoadMeta(
        (root / "assets" / "maps" / "vertical_demo_m38").string(), &meta,
        &error));
    REQUIRE(meta.verticalLinks.size() == 2u);

    world::ChunkData center;
    REQUIRE(world::MapLoader::LoadChunk(meta, 6, 2, &center, &error));
    world::ChunkData east;
    REQUIRE(world::MapLoader::LoadChunk(meta, 7, 2, &east, &error));

    const auto hasObject = [](const world::ChunkData& data, int wx, int wy,
                              int z, world::SquareLayer layer,
                              std::string_view sprite) {
        for (const world::ChunkObjectData& object : data.objects) {
            if (object.localX + data.chunkX * core::kChunkSize == wx &&
                object.localY + data.chunkY * core::kChunkSize == wy &&
                object.z == z && object.layer == layer &&
                object.sprite == sprite) {
                return true;
            }
        }
        return false;
    };
    CHECK(hasObject(east, 75, 21, 1, world::SquareLayer::Floor,
                    "tile.floor.wood"));
    CHECK(hasObject(east, 76, 20, 1, world::SquareLayer::Floor,
                    "tile.floor.wood"));
    CHECK(hasObject(east, 76, 21, 1, world::SquareLayer::Floor,
                    "tile.floor.wood"));
    CHECK(hasObject(east, 76, 22, 1, world::SquareLayer::Floor,
                    "tile.floor.wood"));
    CHECK_FALSE(hasObject(east, 77, 22, 1, world::SquareLayer::Floor,
                          "tile.floor.wood"));

    int upperWindows = 0;
    for (const world::ChunkData* data : {&center, &east}) {
        for (const world::ChunkObjectData& object : data->objects) {
            if (object.z == 1 && object.layer == world::SquareLayer::Wall &&
                object.sprite.starts_with("wall.window")) {
                ++upperWindows;
            }
        }
    }
    CHECK(upperWindows >= 2);
    CHECK(hasObject(center, 68, 23, 1, world::SquareLayer::Wall,
                    "wall.window_v"));
    CHECK(hasObject(east, 75, 24, 1, world::SquareLayer::Wall,
                    "wall.window_v"));

    for (int z : {0, 1}) {
        CHECK(hasObject(east, 73, 25, z, world::SquareLayer::Furniture,
                        "object.workbench"));
    }
    CHECK(hasObject(east, 72, 24, -1, world::SquareLayer::Furniture,
                    "object.workbench"));
    CHECK(hasObject(east, 73, 24, -1, world::SquareLayer::Furniture,
                    "object.crate"));

    bool basementWindow = false;
    for (const world::ChunkData* data : {&center, &east}) {
        for (const world::ChunkObjectData& object : data->objects) {
            if (object.z == -1 && object.sprite.starts_with("wall.window")) {
                basementWindow = true;
            }
        }
    }
    CHECK_FALSE(basementWindow);
}

TEST_CASE("M38-T10 三层容器与工作台落点") {
    const std::filesystem::path root{ZL_SOURCE_DIR};
    server::ServerHost::Options options;
    options.configPath = (root / "config" / "game.json").string();
    options.mapDir = (root / "assets" / "maps" / "vertical_demo_m38").string();
    options.saveRoot =
        (std::filesystem::temp_directory_path() / "zl_m38_t10_floors").string();
    std::filesystem::remove_all(options.saveRoot);
    options.spawnDemoPopulation = false;
    options.spawnLocalPlayer = true;
    options.network = false;

    server::ServerHost host;
    std::string error;
    REQUIRE_MESSAGE(host.Init(options, &error), error);
    for (int i = 0; i < 240 &&
                    host.Simulation().Player() == entt::null; ++i) {
        host.RunForTicks(1);
    }
    REQUIRE(static_cast<bool>(host.Simulation().Player() != entt::null));

    std::array<ecs::Entity, 3> containers{entt::null, entt::null, entt::null};
    const int floors[3] = {0, 1, -1};
    for (int i = 0; i < 360; ++i) {
        for (int index = 0; index < 3; ++index) {
            containers[static_cast<std::size_t>(index)] =
                game::FindNearestLootContainer(
                    host.Simulation().Ecs(), 71.5f, 20.5f, floors[index], 4.0f);
        }
        if (containers[0] != entt::null && containers[1] != entt::null &&
            containers[2] != entt::null) {
            break;
        }
        host.RunForTicks(1);
    }
    entt::registry& registry = host.Simulation().Ecs().Registry();
    for (int index = 0; index < 3; ++index) {
        const ecs::Entity container = containers[static_cast<std::size_t>(index)];
        REQUIRE(static_cast<bool>(container != entt::null));
        CHECK(registry.get<ecs::Position>(container).z == floors[index]);
        CHECK(registry.get<ecs::LootContainer>(container).tableId ==
              "house_workshop");
    }
    for (int z : {0, 1, -1}) {
        CHECK(game::HasStationNearby(host.Simulation().World(), 73.5f, 25.5f,
                                     z, "workbench", 2.0f));
    }
    host.Shutdown();
}

TEST_CASE("M38-T10 验收地图三层战斗点生成") {
    const std::filesystem::path root{ZL_SOURCE_DIR};
    server::ServerHost::Options options;
    options.configPath = (root / "config" / "game.json").string();
    options.mapDir = (root / "assets" / "maps" / "vertical_demo_m38").string();
    options.saveRoot =
        (std::filesystem::temp_directory_path() / "zl_m38_t10_combat").string();
    std::filesystem::remove_all(options.saveRoot);
    options.spawnDemoPopulation = true;
    options.spawnLocalPlayer = true;
    options.network = false;

    server::ServerHost host;
    std::string error;
    REQUIRE_MESSAGE(host.Init(options, &error), error);
    for (int i = 0; i < 240 &&
                    host.Simulation().Player() == entt::null; ++i) {
        host.RunForTicks(1);
    }
    entt::registry& registry = host.Simulation().Ecs().Registry();
    int floorZombies[3] = {0, 0, 0};
    const int floors[3] = {0, 1, -1};
    for (int tick = 0; tick < 180; ++tick) {
        host.RunForTicks(1);
        for (int& count : floorZombies) {
            count = 0;
        }
        registry.view<ecs::Position, ecs::ZombieVariant>().each(
            [&](entt::entity, const ecs::Position& position,
                const ecs::ZombieVariant&) {
                for (int index = 0; index < 3; ++index) {
                    if (position.z == floors[index]) {
                        ++floorZombies[index];
                    }
                }
            });
        if (floorZombies[0] > 0 && floorZombies[1] > 0 &&
            floorZombies[2] > 0) {
            break;
        }
    }
    MESSAGE("T10 combat z0=" << floorZombies[0] << " z1=" << floorZombies[1]
            << " zm1=" << floorZombies[2]);
    CHECK(floorZombies[0] > 0);
    CHECK(floorZombies[1] > 0);
    CHECK(floorZombies[2] > 0);
    host.Shutdown();
}

TEST_CASE("M38-T10 双客户端楼层、地下室与重启存档") {
    const std::filesystem::path root{ZL_SOURCE_DIR};
    const std::filesystem::path dir =
        std::filesystem::temp_directory_path() / "zl_m38_t10_network";
    std::filesystem::remove_all(dir);
    std::filesystem::create_directories(dir);
    const std::filesystem::path saveRoot = dir / "saves";
    const std::filesystem::path profile = dir / "players.bin";
    const std::uint64_t contentHash = 0x4D33385431304E45ull;

    std::string saveId;
    std::string error;
    REQUIRE_MESSAGE(CreateT10Save(saveRoot, "vertical_demo_m38", &saveId,
                                  &error),
                    error);

    const auto options = [&](const std::string& loadId) {
        server::ServerHost::Options value;
        value.configPath = (root / "config" / "game.json").string();
        value.mapDir =
            (root / "assets" / "maps" / "vertical_demo_m38").string();
        value.saveRoot = saveRoot.string();
        value.loadSaveId = loadId;
        value.spawnDemoPopulation = false;
        value.spawnLocalPlayer = false;
        value.network = true;
        value.port = 0;
        value.contentHash = contentHash;
        value.enablePlayerProfiles = true;
        value.playerProfilesFile = profile.string();
        return value;
    };

    server::ServerHost host;
    REQUIRE_MESSAGE(host.Init(options(saveId), &error), error);
    std::vector<std::unique_ptr<game::NetworkClient>> storage;
    std::vector<game::NetworkClient*> clients;
    for (const char* identity : {"t10-a", "t10-b"}) {
        storage.push_back(std::make_unique<game::NetworkClient>(
            T10ClientOptions(host.NetworkPort(), contentHash, identity)));
        clients.push_back(storage.back().get());
        REQUIRE(clients.back()->Connect(&error));
    }
    REQUIRE(PumpT10(host, clients, 12000, [&] {
        for (game::NetworkClient* client : clients) {
            if (!client->IsConnected() || !client->HasPlayer() ||
                !client->HasPlayerState()) {
                return false;
            }
        }
        return host.SessionCount() == 2u;
    }));
    const std::uint64_t idA = clients[0]->PlayerStableId();
    const std::uint64_t idB = clients[1]->PlayerStableId();
    REQUIRE(idA != 0);
    REQUIRE(idB != 0);

    REQUIRE(TeleportT10Player(host, idA, 73.5f, 22.5f, 1));
    REQUIRE(TeleportT10Player(host, idB, 70.5f, 23.5f, 0));
    REQUIRE(PumpT10(host, clients, 6000, [&] {
        const auto& registry = host.Simulation().Ecs().Registry();
        const ecs::Entity a = host.Simulation().Ecs().FindById(idA);
        const ecs::Entity b = host.Simulation().Ecs().FindById(idB);
        if (a == entt::null || b == entt::null) {
            return false;
        }
        const auto* aPosition = registry.try_get<ecs::Position>(a);
        const auto* bPosition = registry.try_get<ecs::Position>(b);
        const auto* aActor = clients[0]->Replication().Find(idA);
        const auto* bActor = clients[1]->Replication().Find(idB);
        return aPosition != nullptr && bPosition != nullptr &&
               aPosition->z == 1 && bPosition->z == 0 &&
               aActor != nullptr && aActor->hasPosition &&
               aActor->position.z == 1 && bActor != nullptr &&
               bActor->hasPosition && bActor->position.z == 0;
    }));
    CHECK(host.Simulation().Ecs().Registry().get<ecs::Position>(
              host.Simulation().Ecs().FindById(idA)).z == 1);

    REQUIRE(TeleportT10Player(host, idA, 71.5f, 23.5f, -1));
    REQUIRE(PumpT10(host, clients, 6000, [&] {
        const auto& registry = host.Simulation().Ecs().Registry();
        const ecs::Entity a = host.Simulation().Ecs().FindById(idA);
        const ecs::Entity b = host.Simulation().Ecs().FindById(idB);
        if (a == entt::null || b == entt::null) {
            return false;
        }
        const auto* aPosition = registry.try_get<ecs::Position>(a);
        const auto* bPosition = registry.try_get<ecs::Position>(b);
        const auto* bActor = clients[1]->Replication().Find(idB);
        return aPosition != nullptr && bPosition != nullptr &&
               aPosition->z == -1 && bPosition->z == 0 &&
               bActor != nullptr && bActor->hasPosition &&
               bActor->position.z == 0;
    }));

    const ecs::Entity savedZombie =
        host.Simulation().SpawnZombieOnFloorAt(72.5f, 24.5f, 1, 9001);
    REQUIRE(static_cast<bool>(savedZombie != entt::null));
    CHECK(host.Simulation().Ecs().Registry().get<ecs::Position>(savedZombie).z ==
          1);
    REQUIRE(PumpT10(host, clients, 6000, [&] {
        return game::FindNearestLootContainer(host.Simulation().Ecs(), 71.5f,
                                              20.5f, -1, 4.0f) != entt::null;
    }));
    ecs::Entity basementContainer = game::FindNearestLootContainer(
        host.Simulation().Ecs(), 71.5f, 20.5f, -1, 4.0f);
    REQUIRE(static_cast<bool>(basementContainer != entt::null));
    const std::uint64_t containerId =
        host.Simulation().Ecs().IdOf(basementContainer).id;
    CHECK(containerId != 0);

    REQUIRE(server::ServerHostTestAccess::SaveWorld(host, "M38-T10"));
    server::ServerHostTestAccess::SaveProfiles(host, "M38-T10");
    for (game::NetworkClient* client : clients) {
        client->Close();
    }
    host.Shutdown();

    server::ServerHost restarted;
    REQUIRE_MESSAGE(restarted.Init(options(saveId), &error), error);
    std::vector<std::unique_ptr<game::NetworkClient>> restartedStorage;
    std::vector<game::NetworkClient*> restartedClients;
    for (const char* identity : {"t10-a", "t10-b"}) {
        restartedStorage.push_back(std::make_unique<game::NetworkClient>(
            T10ClientOptions(restarted.NetworkPort(), contentHash, identity)));
        restartedClients.push_back(restartedStorage.back().get());
        REQUIRE(restartedClients.back()->Connect(&error));
    }
    REQUIRE(PumpT10(restarted, restartedClients, 12000, [&] {
        for (game::NetworkClient* client : restartedClients) {
            if (!client->IsConnected() || !client->HasPlayer() ||
                !client->HasPlayerState()) {
                return false;
            }
        }
        return restarted.SessionCount() == 2u;
    }));

    entt::registry& restoredRegistry = restarted.Simulation().Ecs().Registry();
    const ecs::Entity restoredA = restarted.Simulation().Ecs().FindById(idA);
    const ecs::Entity restoredB = restarted.Simulation().Ecs().FindById(idB);
    REQUIRE(static_cast<bool>(restoredA != entt::null));
    REQUIRE(static_cast<bool>(restoredB != entt::null));
    CHECK(restoredRegistry.get<ecs::Position>(restoredA).z == -1);
    CHECK(restoredRegistry.get<ecs::Position>(restoredB).z == 0);
    const ecs::Entity restoredZombie =
        restarted.Simulation().Ecs().FindById(9001);
    REQUIRE(static_cast<bool>(restoredZombie != entt::null));
    CHECK(restoredRegistry.get<ecs::Position>(restoredZombie).z == 1);
    const ecs::Entity restoredContainer =
        restarted.Simulation().Ecs().FindById(containerId);
    REQUIRE(static_cast<bool>(restoredContainer != entt::null));
    CHECK(restoredRegistry.get<ecs::Position>(restoredContainer).z == -1);
    CHECK(restarted.GetNetworkStats().snapshotFailures == 0);
    CHECK(restarted.GetNetworkStats().playerStateFailures == 0);

    const auto* restoredActorA = restartedClients[0]->Replication().Find(idA);
    const auto* restoredActorB = restartedClients[1]->Replication().Find(idB);
    REQUIRE(restoredActorA != nullptr);
    REQUIRE(restoredActorA->hasPosition);
    REQUIRE(restoredActorB != nullptr);
    REQUIRE(restoredActorB->hasPosition);
    CHECK(restoredActorA->position.z == -1);
    CHECK(restoredActorB->position.z == 0);

    for (game::NetworkClient* client : restartedClients) {
        client->Close();
    }
    restarted.Shutdown();
    std::error_code cleanupError;
    std::filesystem::remove_all(dir, cleanupError);
}
