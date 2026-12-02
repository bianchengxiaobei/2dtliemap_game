#include <doctest/doctest.h>

#include "core/Config.h"
#include "render/FogOfWar.h"
#include "render/LightOcclusion.h"

TEST_CASE("M37-T10 视野锥与记忆雾：前向、背后、零朝向回退") {
    using zl::render::FogConeContains;
    using zl::render::FogShadeFor;
    using zl::render::FogCellKey;

    CHECK(FogConeContains(0.0f, 1.0f, 0.0f, 3.0f, 0.2f));
    CHECK_FALSE(FogConeContains(0.0f, 1.0f, 0.0f, -3.0f, 0.2f));
    CHECK(FogConeContains(0.0f, 1.0f, 0.0f, -1.5f, 0.9f));
    CHECK(FogConeContains(0.0f, 1.0f, 0.0f, 0.5f, 0.2f));
    CHECK(FogConeContains(0.0f, 0.0f, -3.0f, -3.0f, 0.2f));

    CHECK(FogShadeFor(false, false, false, 1.0f) == doctest::Approx(1.0f));
    CHECK(FogShadeFor(true, true, true, 1.0f) == doctest::Approx(0.0f));
    CHECK(FogShadeFor(true, true, false, 1.0f) == doctest::Approx(0.25f));
    CHECK(FogShadeFor(true, false, true, 1.0f) == doctest::Approx(0.5f));
    CHECK(FogShadeFor(true, false, false, 0.0f) == doctest::Approx(0.96f));
    CHECK(FogCellKey(3, -2) != FogCellKey(-2, 3));
    CHECK(FogCellKey(3, -2) == FogCellKey(3, -2));
}

TEST_CASE("M37-T10 视野射线：墙阻挡、窗透光、目标墙可见") {
    using namespace zl::render;
    LightOccluderGrid grid;
    grid.Init(-1, -1, 5, 3);

    CHECK(FogRayVisible(&grid, 0.5f, 0.5f, 2.5f, 0.5f, false));

    grid.SetCell(1, 0, LightCellOccluder::Wall);
    CHECK_FALSE(FogRayVisible(&grid, 0.5f, 0.5f, 2.5f, 0.5f, false));

    grid.SetCell(2, 0, LightCellOccluder::Wall);
    CHECK_FALSE(FogRayVisible(&grid, 0.5f, 0.5f, 2.5f, 0.5f, true));
    grid.SetCell(1, 0, LightCellOccluder::Clear);
    CHECK(FogRayVisible(&grid, 0.5f, 0.5f, 2.5f, 0.5f, true));
    CHECK_FALSE(FogRayVisible(&grid, 0.5f, 0.5f, 3.5f, 0.5f, true));

    grid.SetCell(1, 0, LightCellOccluder::Window);
    grid.SetCell(2, 0, LightCellOccluder::Clear);
    CHECK(FogRayVisible(&grid, 0.5f, 0.5f, 2.5f, 0.5f, false));
}

TEST_CASE("M37-T10 视野雾配置默认值") {
    zl::core::Config shipped;
    REQUIRE_MESSAGE(shipped.LoadFile(std::string(ZL_SOURCE_DIR) + "/config/game.json"),
                    "config/game.json 加载失败");
    CHECK(shipped.Get<bool>("render.fogOfWar", false));
    CHECK(shipped.Get<double>("render.fogConeDot", 0.0) == doctest::Approx(0.20));
}
