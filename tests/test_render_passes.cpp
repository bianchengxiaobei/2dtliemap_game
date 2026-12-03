#include <doctest/doctest.h>

#include <fstream>
#include <string>

#include <nlohmann/json.hpp>

#include "core/Config.h"
#include "game/AssetManifest.h"
#include "render/CharacterShadow.h"
#include "render/DrawList.h"
#include "render/RoomVisibility.h"
#include "render/SquareCulling.h"

namespace {

zl::render::DrawItem MakeItem(int stage, int z, zl::render::RenderPass pass, int diag,
                              int layer) {
    zl::render::DrawItem item;
    item.stage = stage;
    item.z = z;
    item.renderPass = pass;
    item.diag = diag;
    item.gx = diag;
    item.layer = layer;
    return item;
}

}  // namespace

TEST_CASE("M39-T5 绘制分流：Floor/MinusFloor/Normal 分类") {
    using zl::render::ClassifyWorldRenderPass;
    using zl::render::RenderPass;
    using zl::world::SquareLayer;
    const int floor = static_cast<int>(SquareLayer::Floor);
    const int wall = static_cast<int>(SquareLayer::Wall);
    const int furniture = static_cast<int>(SquareLayer::Furniture);
    const int item = static_cast<int>(SquareLayer::Item);
    const int mark = static_cast<int>(SquareLayer::Mark);

    CHECK(ClassifyWorldRenderPass(floor, false, 0, 0, true, true) == RenderPass::Floor);
    CHECK(ClassifyWorldRenderPass(furniture, true, 0, 0, true, true) == RenderPass::Floor);
    CHECK(ClassifyWorldRenderPass(furniture, false, 1, 0, true, true) == RenderPass::Floor);
    CHECK(ClassifyWorldRenderPass(furniture, false, 0, 0, true, true) == RenderPass::Normal);
    CHECK(ClassifyWorldRenderPass(wall, false, 0, 0, true, true) == RenderPass::Normal);
    CHECK(ClassifyWorldRenderPass(item, false, 0, 0, true, true) == RenderPass::Normal);
    CHECK(ClassifyWorldRenderPass(mark, false, 0, 0, true, true) == RenderPass::MinusFloor);

    // 回退：只保留 M38 的 Floor 层地面批，忽略 manifest 分流。
    CHECK(ClassifyWorldRenderPass(floor, true, 1, 0, false, true) == RenderPass::Floor);
    CHECK(ClassifyWorldRenderPass(furniture, true, 1, 0, false, true) == RenderPass::Normal);
    CHECK(ClassifyWorldRenderPass(mark, false, 0, 0, false, false) == RenderPass::Normal);
}

TEST_CASE("M39-T6 附着边：N/W 保持普通，S/E 进第二遍且可回退") {
    using zl::render::ClassifyWorldRenderPass;
    using zl::render::kAttachedEast;
    using zl::render::kAttachedNorth;
    using zl::render::kAttachedSouth;
    using zl::render::kAttachedWest;
    using zl::render::RenderPass;
    using zl::world::SquareLayer;
    const int furniture = static_cast<int>(SquareLayer::Furniture);

    CHECK(ClassifyWorldRenderPass(furniture, false, 0, kAttachedNorth, true, true) ==
          RenderPass::Normal);
    CHECK(ClassifyWorldRenderPass(furniture, false, 0, kAttachedWest, true, true) ==
          RenderPass::Normal);
    CHECK(ClassifyWorldRenderPass(furniture, false, 0, kAttachedSouth, true, true) ==
          RenderPass::SouthEast);
    CHECK(ClassifyWorldRenderPass(furniture, false, 0, kAttachedEast, true, true) ==
          RenderPass::SouthEast);
    CHECK(ClassifyWorldRenderPass(furniture, false, 0, kAttachedSouth | kAttachedWest, true,
                                  true) == RenderPass::SouthEast);

    // 第二遍开关关闭或 renderMinusFloor 关闭 → 回到普通单遍。
    CHECK(ClassifyWorldRenderPass(furniture, false, 0, kAttachedSouth, true, false) ==
          RenderPass::Normal);
    CHECK(ClassifyWorldRenderPass(furniture, false, 0, kAttachedSouth, false, true) ==
          RenderPass::Normal);

    // 地面批优先于附着边（异常组合不应把地板塞进第二遍）。
    const int floor = static_cast<int>(SquareLayer::Floor);
    CHECK(ClassifyWorldRenderPass(floor, false, 0, kAttachedSouth, true, true) ==
          RenderPass::Floor);
}

TEST_CASE("M39-T6 附着边推断：_h=北、_v=西、无后缀=0") {
    using zl::render::InferAttachedEdgesFromLogicalName;
    using zl::render::kAttachedNorth;
    using zl::render::kAttachedWest;

    CHECK(InferAttachedEdgesFromLogicalName("wall.window_h") == kAttachedNorth);
    CHECK(InferAttachedEdgesFromLogicalName("object.door_open_v") == kAttachedWest);
    CHECK(InferAttachedEdgesFromLogicalName("wall.brick") == 0);
    CHECK(InferAttachedEdgesFromLogicalName("x") == 0);
}

TEST_CASE("M39-T5 低层剔除：z<currentZ 且非 alwaysDraw 才跳过") {
    using zl::render::RenderPass;
    using zl::render::SkipLowerFloorObject;

    CHECK(SkipLowerFloorObject(RenderPass::Normal, 0, 1, false, true));
    CHECK_FALSE(SkipLowerFloorObject(RenderPass::Normal, 0, 1, true, true));
    CHECK_FALSE(SkipLowerFloorObject(RenderPass::Normal, 1, 1, false, true));
    CHECK_FALSE(SkipLowerFloorObject(RenderPass::Normal, 2, 1, false, true));
    CHECK_FALSE(SkipLowerFloorObject(RenderPass::Normal, 0, 1, false, false));
    CHECK_FALSE(SkipLowerFloorObject(RenderPass::Floor, 0, 1, false, true));
    CHECK_FALSE(SkipLowerFloorObject(RenderPass::MinusFloor, 0, 0, false, true));
}

TEST_CASE("M39-T5 排序：stage → z → pass → diag → layer") {
    using zl::render::DrawItemLess;
    using zl::render::RenderPass;

    const auto minusFar = MakeItem(1, 0, RenderPass::MinusFloor, 100, 4);
    const auto normalNear = MakeItem(1, 0, RenderPass::Normal, 0, 1);
    CHECK(DrawItemLess(minusFar, normalNear));

    const auto minusNear = MakeItem(1, 0, RenderPass::MinusFloor, 0, 4);
    CHECK(DrawItemLess(minusNear, minusFar));
    CHECK_FALSE(DrawItemLess(minusFar, minusNear));

    // M39-T6：MinusFloor → Deferred → Normal → SouthEast。
    const auto deferredFar = MakeItem(1, 0, RenderPass::Deferred, 100, 6);
    const auto southEastNear = MakeItem(1, 0, RenderPass::SouthEast, 0, 1);
    CHECK(DrawItemLess(minusFar, deferredFar));
    CHECK(DrawItemLess(deferredFar, normalNear));
    CHECK(DrawItemLess(normalNear, southEastNear));
    CHECK(DrawItemLess(deferredFar, southEastNear));

    const auto normalNearLowLayer = MakeItem(1, 0, RenderPass::Normal, 0, 1);
    const auto normalNearHighLayer = MakeItem(1, 0, RenderPass::Normal, 0, 6);
    CHECK(DrawItemLess(normalNearLowLayer, normalNearHighLayer));

    const auto lowerZ = MakeItem(1, -1, RenderPass::Normal, 100, 1);
    CHECK(DrawItemLess(lowerZ, normalNear));
}

TEST_CASE("M39-T5 manifest 解析：solidFloor/solidfloor/renderLayer/alwaysDraw") {
    using zl::game::AssetRenderPassMeta;
    using zl::game::ParseRenderPassMeta;

    AssetRenderPassMeta meta;
    nlohmann::json node = {{"solidFloor", true},
                           {"renderLayer", 1},
                           {"alwaysDraw", true},
                           {"attachedS", true},
                           {"attachedE", true},
                           {"unrelated", 42}};
    CHECK(ParseRenderPassMeta(node, &meta));
    CHECK(meta.solidFloor);
    CHECK(meta.renderLayer == 1);
    CHECK(meta.alwaysDraw);
    CHECK(meta.attachedEdges ==
          (zl::render::kAttachedSouth | zl::render::kAttachedEast));

    nlohmann::json lower = {{"solidfloor", true}};
    CHECK(ParseRenderPassMeta(lower, &meta));
    CHECK(meta.solidFloor);
    CHECK(meta.renderLayer == 0);
    CHECK_FALSE(meta.alwaysDraw);
    CHECK(meta.attachedEdges == 0);

    CHECK(ParseRenderPassMeta(nlohmann::json::object(), &meta));
    CHECK_FALSE(meta.solidFloor);
    CHECK(meta.renderLayer == 0);
    CHECK_FALSE(meta.alwaysDraw);
    CHECK(meta.attachedEdges == 0);

    CHECK_FALSE(ParseRenderPassMeta(nlohmann::json{{"renderLayer", "1"}}, &meta));
    CHECK_FALSE(ParseRenderPassMeta(nlohmann::json{{"alwaysDraw", 1}}, &meta));
    CHECK_FALSE(ParseRenderPassMeta(nlohmann::json{{"solidFloor", "yes"}}, &meta));
    CHECK_FALSE(ParseRenderPassMeta(nlohmann::json{{"attachedS", 1}}, &meta));

    using zl::game::HasRenderPassMetaFields;
    CHECK(HasRenderPassMetaFields(nlohmann::json{{"attachedS", true}}));
    CHECK(HasRenderPassMetaFields(nlohmann::json{{"attachedW", false}}));
    CHECK(HasRenderPassMetaFields(nlohmann::json{{"solidfloor", true}}));
    CHECK_FALSE(HasRenderPassMetaFields(nlohmann::json::object()));
    CHECK_FALSE(HasRenderPassMetaFields(nlohmann::json{{"own", 1}}));
}

TEST_CASE("M39-T5 配置与随包 manifest 默认值") {
    zl::core::Config shipped;
    REQUIRE_MESSAGE(shipped.LoadFile(std::string(ZL_SOURCE_DIR) + "/config/game.json"),
                    "config/game.json 加载失败");
    CHECK(shipped.Get<bool>("render.renderMinusFloor", false));
    CHECK(shipped.Get<bool>("render.southEastWallPass", false));
    CHECK(shipped.Get<bool>("render.deferredCharacters", false));

    std::ifstream file(std::string(ZL_SOURCE_DIR) + "/assets/asset_manifest.json");
    REQUIRE_MESSAGE(file.good(), "asset_manifest.json 打不开");
    nlohmann::json doc;
    file >> doc;

    const auto& brick = doc["logical"]["wall.brick"];
    CHECK(brick.value("alwaysDraw", false));
    CHECK(doc["logical"]["object.farm_plot"].value("renderLayer", 0) == 1);
    CHECK(doc["logical"]["object.trap"].value("renderLayer", 0) == 1);
    CHECK(doc["logical"]["object.barricade"].value("attachedS", false));

    zl::game::AssetRenderPassMeta meta;
    CHECK(zl::game::ParseRenderPassMeta(brick, &meta));
    CHECK(meta.alwaysDraw);
    CHECK_FALSE(meta.solidFloor);
}

TEST_CASE("M39-T7 房间可见性：同房间/可见/建筑遮挡均不隐藏") {
    using zl::render::RoomVisibilityHides;

    CHECK_FALSE(RoomVisibilityHides(3, 3, 0, false, 0.0f, false, 0.5f));
    CHECK_FALSE(RoomVisibilityHides(3, 1, 0, true, 0.0f, false, 0.5f));
    CHECK_FALSE(RoomVisibilityHides(3, 1, 0, false, 0.0f, true, 0.5f));
}

TEST_CASE("M39-T7 房间可见性：看不到 + 相邻/远处房间 + 低可见度才隐藏") {
    using zl::render::RoomVisibilityHides;

    CHECK(RoomVisibilityHides(3, 1, 0, false, 0.0f, false, 0.5f));
    CHECK(RoomVisibilityHides(3, -1, 0, false, 0.0f, false, 0.5f));
    CHECK(RoomVisibilityHides(3, 1, 0, false, 0.49f, false, 0.5f));
    CHECK_FALSE(RoomVisibilityHides(3, 1, 0, false, 0.5f, false, 0.5f));
    CHECK_FALSE(RoomVisibilityHides(3, 1, 0, false, 0.9f, false, 0.5f));
}

TEST_CASE("M39-T7 房间可见性：只作用于 z=0 且室内格；阈值边界") {
    using zl::render::RoomVisibilityHides;

    CHECK_FALSE(RoomVisibilityHides(3, 1, 1, false, 0.0f, false, 0.5f));
    CHECK_FALSE(RoomVisibilityHides(-1, 1, 0, false, 0.0f, false, 0.5f));
    CHECK_FALSE(RoomVisibilityHides(3, 1, 0, false, 0.0f, false, 0.0f));
    CHECK(RoomVisibilityHides(3, 1, 0, false, 0.9f, false, 1.0f));
}

TEST_CASE("M39-T7 配置默认值：房间可见性开启、阈值 0.5") {
    zl::core::Config shipped;
    REQUIRE_MESSAGE(shipped.LoadFile(std::string(ZL_SOURCE_DIR) + "/config/game.json"),
                    "config/game.json 加载失败");
    CHECK(shipped.Get<bool>("render.floorRoomVisibilityCull", false));
    CHECK(shipped.Get<double>("render.floorRoomHideDark", -1.0) == doctest::Approx(0.5));
}

TEST_CASE("M39-T8 逐格遮挡剔除：有雾 + 不可见 + 无记忆 + 非剖切才剔除") {
    using zl::render::SquareFullyOccluded;

    CHECK_FALSE(SquareFullyOccluded(false, false, false, false));
    CHECK_FALSE(SquareFullyOccluded(true, true, false, false));
    CHECK_FALSE(SquareFullyOccluded(true, false, true, false));
    CHECK_FALSE(SquareFullyOccluded(true, false, false, true));
    CHECK(SquareFullyOccluded(true, false, false, false));
}

TEST_CASE("M39-T8 逐格遮挡剔除：门洞/窗/斜向可见格保留") {
    using zl::render::SquareFullyOccluded;

    // 墙后从未见过的格 → 剔除；门洞/窗后本帧可见的格 → 保留。
    CHECK(SquareFullyOccluded(true, false, false, false));
    CHECK_FALSE(SquareFullyOccluded(true, true, false, false));
    // 曾经见过但当前被挡 → 保留记忆几何，避免缺块。
    CHECK_FALSE(SquareFullyOccluded(true, false, true, false));
    // 剖切格即使不可见也不剔除。
    CHECK_FALSE(SquareFullyOccluded(true, false, false, true));
}

TEST_CASE("M39-T8 配置默认值：逐格剔除开启、调试关闭") {
    zl::core::Config shipped;
    REQUIRE_MESSAGE(shipped.LoadFile(std::string(ZL_SOURCE_DIR) + "/config/game.json"),
                    "config/game.json 加载失败");
    CHECK(shipped.Get<bool>("render.squareOcclusionCull", false));
    CHECK_FALSE(shipped.Get<bool>("render.squareOcclusionDebug", true));
}

TEST_CASE("M39-T9 manifest：noWallLighting / garageDoor 可选解析") {
    const auto node = nlohmann::json::parse(
        R"({"solidFloor":true,"noWallLighting":true,"garageDoor":true})");
    CHECK(zl::game::HasRenderPassMetaFields(node));
    zl::game::AssetRenderPassMeta meta;
    CHECK(zl::game::ParseRenderPassMeta(node, &meta));
    CHECK(meta.solidFloor);
    CHECK(meta.noWallLighting);
    CHECK(meta.garageDoor);

    const auto invalid = nlohmann::json::parse(R"({"garageDoor":1})");
    CHECK_FALSE(zl::game::ParseRenderPassMeta(invalid, &meta));
}

TEST_CASE("M39-T12 角色阴影几何：底边锚定、默认关闭") {
    zl::render::SpriteRect actor = {100.0f, 100.0f, 32.0f, 64.0f};
    const zl::render::SpriteRect shadow = zl::render::CharacterShadowRect(actor, {});
    CHECK(shadow.w == doctest::Approx(32.0f * 0.85f));
    CHECK(shadow.h == doctest::Approx(64.0f * 0.30f));
    CHECK(shadow.x + shadow.w * 0.5f == doctest::Approx(116.0f));
    CHECK(shadow.y + shadow.h * 0.5f == doctest::Approx(157.6f));

    const std::uint32_t color = zl::render::CharacterShadowColor(0.28f);
    CHECK((color >> 24) == 71u);

    zl::core::Config shipped;
    REQUIRE_MESSAGE(shipped.LoadFile(std::string(ZL_SOURCE_DIR) + "/config/game.json"),
                    "config/game.json 加载失败");
    CHECK_FALSE(shipped.Get<bool>("render.characterShadows", true));
}

TEST_CASE("M39-T10/T11 配置默认值") {
    zl::core::Config shipped;
    REQUIRE_MESSAGE(shipped.LoadFile(std::string(ZL_SOURCE_DIR) + "/config/game.json"),
                    "config/game.json 加载失败");
    CHECK(shipped.Get<bool>("render.cutawayAdvancedRules", false));
    CHECK(shipped.Get<bool>("render.floorDissolve", false));
    CHECK(shipped.Get<bool>("render.dissolveOrphanStructures", false));
    CHECK(shipped.Get<bool>("render.foliageVehicleFlatten", false));
    CHECK(shipped.Get<double>("render.foliageVehicleRange", 0.0) == doctest::Approx(96.0));
}
