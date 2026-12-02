#include <doctest/doctest.h>

#include "core/Config.h"
#include "render/LightOcclusion.h"
#include "render/Lighting.h"

TEST_CASE("M37-T1 夜晚强度：白天/黄昏/夜晚/黎明连续") {
    using zl::render::NightStrength;
    CHECK(NightStrength(0, 0) == doctest::Approx(1.0f));
    CHECK(NightStrength(4, 59) == doctest::Approx(1.0f));
    CHECK(NightStrength(6, 0) == doctest::Approx(0.5f));   // 05–07 中点
    CHECK(NightStrength(7, 0) == doctest::Approx(0.0f));
    CHECK(NightStrength(12, 0) == doctest::Approx(0.0f));
    CHECK(NightStrength(17, 0) == doctest::Approx(0.0f));
    CHECK(NightStrength(18, 30) == doctest::Approx(0.5f));  // 17–20 中点
    CHECK(NightStrength(20, 0) == doctest::Approx(1.0f));
    CHECK(NightStrength(23, 59) == doctest::Approx(1.0f));
}

TEST_CASE("M37-T1 环境暗度：室外/室内/白天/夜晚与回退") {
    using zl::render::AmbientDarkness;
    CHECK(AmbientDarkness(1.0f, false, 0.58f, 0.74f, 0.12f) == doctest::Approx(0.58f));
    CHECK(AmbientDarkness(0.0f, false, 0.58f, 0.74f, 0.12f) == doctest::Approx(0.0f));
    CHECK(AmbientDarkness(1.0f, true, 0.58f, 0.74f, 0.12f) == doctest::Approx(0.74f));
    CHECK(AmbientDarkness(0.0f, true, 0.58f, 0.74f, 0.12f) == doctest::Approx(0.12f));
    CHECK(AmbientDarkness(0.5f, false, 0.58f, 0.74f, 0.12f) == doctest::Approx(0.29f));
    // 参数越界钳制，夜间不会超过 1。
    CHECK(AmbientDarkness(2.0f, true, 2.0f, 2.0f, -1.0f) == doctest::Approx(1.0f));
    CHECK(AmbientDarkness(-1.0f, false, 0.58f, 0.74f, 0.12f) == doctest::Approx(0.0f));
}

TEST_CASE("M37-T2 光源软边衰减") {
    using zl::render::LightFalloff;
    CHECK(LightFalloff(0.0f, 4.0f) == doctest::Approx(1.0f));
    CHECK(LightFalloff(2.0f, 4.0f) == doctest::Approx(0.25f));
    CHECK(LightFalloff(4.0f, 4.0f) == doctest::Approx(0.0f));
    CHECK(LightFalloff(5.0f, 4.0f) == doctest::Approx(0.0f));
    CHECK(LightFalloff(-1.0f, 4.0f) == doctest::Approx(1.0f));
    CHECK(LightFalloff(1.0f, 0.0f) == doctest::Approx(0.0f));
}

TEST_CASE("M37-T5 光照预算：候选/绘制上限与低配回退") {
    using zl::render::LightingCandidateLimit;
    using zl::render::LightingDrawBudget;
    CHECK(LightingCandidateLimit(32, true) == 32);
    CHECK(LightingCandidateLimit(64, true) == 32);
    CHECK(LightingCandidateLimit(8, true) == 8);
    CHECK(LightingCandidateLimit(0, true) == 0);
    CHECK(LightingCandidateLimit(32, false) == 0);
    CHECK(LightingDrawBudget(32) == 24);
    CHECK(LightingDrawBudget(24) == 24);
    CHECK(LightingDrawBudget(8) == 8);
    CHECK(LightingDrawBudget(0) == 0);
}

TEST_CASE("M37-T5 光照耗时窗口：P50/P95/max 与环形复位") {
    zl::render::LightingPerfWindow window;
    CHECK(window.Empty());
    CHECK(window.Percentile(0.95) == doctest::Approx(0.0));
    CHECK(window.Average() == doctest::Approx(0.0));
    for (int i = 1; i <= 100; ++i) {
        window.Add(static_cast<double>(i));
    }
    CHECK(window.Size() == 100);
    CHECK(window.Percentile(0.50) == doctest::Approx(50.0));
    CHECK(window.Percentile(0.95) == doctest::Approx(95.0));
    CHECK(window.Max() == doctest::Approx(100.0));
    CHECK(window.Average() == doctest::Approx(50.5));
    window.Add(-1.0);
    CHECK(window.Size() == 100);
    for (int i = 0; i < 600; ++i) {
        window.Add(1.0);
    }
    CHECK(window.Size() == zl::render::LightingPerfWindow::kCapacity);
    CHECK(window.Percentile(0.95) == doctest::Approx(1.0));
    CHECK(window.Max() == doctest::Approx(1.0));
    window.Reset();
    CHECK(window.Empty());
    CHECK(window.Max() == doctest::Approx(0.0));
}


TEST_CASE("M37-T7 遮挡：墙格截断、窗格衰减、越界阻挡") {
    using namespace zl::render;
    LightOccluderGrid grid;
    grid.Init(-2, -2, 12, 12);
    CHECK(grid.At(-3, 0) == LightCellOccluder::Wall);
    CHECK(grid.At(20, 20) == LightCellOccluder::Wall);
    CHECK(grid.At(0, 0) == LightCellOccluder::Clear);

    LightRayHit hit = CastLightRay(&grid, 0.5f, 0.5f, 1.0f, 0.0f, 8.0f, 0.72f);
    CHECK(hit.distance == doctest::Approx(8.0f));
    CHECK(hit.transmission == doctest::Approx(1.0f));

    grid.SetCell(2, 0, LightCellOccluder::Window);
    hit = CastLightRay(&grid, 0.5f, 0.5f, 1.0f, 0.0f, 8.0f, 0.72f);
    CHECK(hit.distance == doctest::Approx(8.0f));
    CHECK(hit.transmission == doctest::Approx(0.72f));

    grid.SetCell(4, 0, LightCellOccluder::Window);
    hit = CastLightRay(&grid, 0.5f, 0.5f, 1.0f, 0.0f, 8.0f, 0.72f);
    CHECK(hit.transmission == doctest::Approx(0.72f * 0.72f));

    grid.SetCell(6, 0, LightCellOccluder::Wall);
    hit = CastLightRay(&grid, 0.5f, 0.5f, 1.0f, 0.0f, 8.0f, 0.72f);
    CHECK(hit.distance == doctest::Approx(5.5f));
    CHECK(hit.transmission == doctest::Approx(0.72f * 0.72f));

    grid.SetCell(0, 0, LightCellOccluder::Wall);
    hit = CastLightRay(&grid, 0.5f, 0.5f, 1.0f, 0.0f, 8.0f, 0.72f);
    CHECK(hit.distance == doctest::Approx(0.0f));
}

TEST_CASE("M37-T7 遮挡：360 可见性在墙格边缘截止") {
    using namespace zl::render;
    LightOccluderGrid grid;
    grid.Init(-4, -4, 12, 12);
    grid.SetCell(2, 0, LightCellOccluder::Wall);
    const auto points =
        BuildRadialLightVisibility(0.5f, 0.5f, 4.0f, 16, &grid, 0.72f);
    REQUIRE(points.size() == 16);
    // 16 条射线的第一条指向 +X，应在 x=2 的墙格入口截止。
    CHECK(points[0].x == doctest::Approx(2.0f));
    CHECK(points[0].y == doctest::Approx(0.5f));
    // 指向 -X 的射线没有墙，保持半径。
    CHECK(points[8].x == doctest::Approx(-3.5f));
    CHECK(points[8].y == doctest::Approx(0.5f));
    CHECK(points[8].transmission == doctest::Approx(1.0f));

    const auto noGrid =
        BuildRadialLightVisibility(0.5f, 0.5f, 4.0f, 8, nullptr, 0.72f);
    REQUIRE(noGrid.size() == 8);
    CHECK(noGrid[0].x == doctest::Approx(4.5f));
}

TEST_CASE("M37-T7 遮挡：锥形手电方向/半角/墙体截止") {
    using namespace zl::render;
    LightOccluderGrid grid;
    grid.Init(-4, -4, 12, 12);
    grid.SetCell(2, 0, LightCellOccluder::Wall);
    const auto points =
        BuildConeLightVisibility(0.5f, 0.5f, 4.0f, 1.0f, 0.0f, 0.5f, 9,
                                 &grid, 0.72f);
    REQUIRE(points.size() == 9);
    constexpr float kPi = 3.14159265358979323846f;
    for (const LightVisibilityPoint& point : points) {
        const float dx = point.x - 0.5f;
        const float dy = point.y - 0.5f;
        const float angle = std::atan2(dy, dx);
        CHECK(std::abs(angle) <= 0.5f + 0.001f);
    }
    // 中间射线朝 +X，命中 x=2 的墙格。
    CHECK(points[4].x == doctest::Approx(2.0f));
    CHECK(points[4].y == doctest::Approx(0.5f));
    CHECK(points[0].edgeWeight == doctest::Approx(0.18f));
    CHECK(points[4].edgeWeight == doctest::Approx(1.0f));

    const auto wide =
        BuildConeLightVisibility(0.5f, 0.5f, 4.0f, 0.0f, 1.0f, kPi * 0.5f,
                                 9, nullptr, 1.0f);
    REQUIRE(wide.size() == 9);
    CHECK(wide[4].x == doctest::Approx(0.5f));
    CHECK(wide[4].y == doctest::Approx(4.5f));
    for (const LightVisibilityPoint& point : wide) {
        const float dx = point.x - 0.5f;
        const float dy = point.y - 0.5f;
        CHECK(dx * dx + dy * dy <= 16.001f);
    }
}


TEST_CASE("M37-T9 窗户光学：窗台/窗帘衰减、窗光起算与配置") {
    using namespace zl::render;
    CHECK(WindowLightTransmission(0.72f, 0.0f, 0.0f) == doctest::Approx(0.72f));
    const float sill = WindowLightTransmission(0.72f, 0.12f, 0.0f);
    const float curtain = WindowLightTransmission(0.72f, 0.0f, 0.25f);
    CHECK(sill < 0.72f);
    CHECK(curtain < 0.72f);
    CHECK(WindowLightTransmission(0.72f, 0.12f, 0.25f) < curtain);
    CHECK(WindowLightTransmission(0.0f, 0.12f, 0.25f) == doctest::Approx(0.0f));
    CHECK(WindowLightTransmission(2.0f, -1.0f, 2.0f) < 0.20f);

    CHECK(WindowLightHalfAngle(1.0f, 0.0f) == doctest::Approx(1.0f));
    CHECK(WindowLightHalfAngle(1.0f, 0.4f) < 1.0f);
    CHECK(WindowLightStartOffset(0.0f) == doctest::Approx(0.12f));
    CHECK(WindowLightStartOffset(0.4f) > 0.12f);

    zl::core::Config shipped;
    REQUIRE_MESSAGE(shipped.LoadFile(std::string(ZL_SOURCE_DIR) + "/config/game.json"),
                    "config/game.json 加载失败");
    CHECK(shipped.Get<double>("render.lightWindowSillThickness", -1.0) ==
          doctest::Approx(0.12));
    CHECK(shipped.Get<double>("render.lightWindowCurtainThickness", -1.0) ==
          doctest::Approx(0.25));
    CHECK(shipped.Get<double>("render.lightWindowPatchRadius", -1.0) ==
          doctest::Approx(4.5));
    CHECK(shipped.Get<double>("render.lightWindowPatchIntensity", -1.0) ==
          doctest::Approx(0.80));
    CHECK(shipped.Get<double>("render.lightWindowPatchConeDegrees", -1.0) ==
          doctest::Approx(110.0));
}

TEST_CASE("M37-T8 窗向遮挡：水平窗跨南北边、垂直窗跨东西边") {
    using namespace zl::render;
    CHECK(LightWindowOccluderForName("wall.window_h") ==
          LightCellOccluder::WindowNorth);
    CHECK(LightWindowOccluderForName("wall.window_v") ==
          LightCellOccluder::WindowWest);
    CHECK(LightWindowOccluderForName("custom.window") ==
          LightCellOccluder::Window);
    CHECK(IsLightWindow(LightCellOccluder::WindowNorth));
    CHECK(IsLightWindow(LightCellOccluder::WindowWest));
    CHECK_FALSE(IsLightWindow(LightCellOccluder::Wall));

    LightOccluderGrid grid;
    grid.Init(-4, -4, 12, 12);

    grid.SetCell(2, 0, LightCellOccluder::WindowNorth);
    LightRayHit hit = CastLightRay(&grid, 0.5f, 0.5f, 1.0f, 0.0f, 8.0f, 0.72f);
    CHECK(hit.distance == doctest::Approx(1.5f));
    CHECK(hit.transmission == doctest::Approx(1.0f));

    hit = CastLightRay(&grid, 2.5f, -2.5f, 0.0f, 1.0f, 8.0f, 0.72f);
    CHECK(hit.distance == doctest::Approx(8.0f));
    CHECK(hit.transmission == doctest::Approx(0.72f));

    grid.SetCell(0, 2, LightCellOccluder::WindowWest);
    hit = CastLightRay(&grid, 0.5f, -2.5f, 0.0f, 1.0f, 8.0f, 0.72f);
    CHECK(hit.distance == doctest::Approx(4.5f));
    CHECK(hit.transmission == doctest::Approx(1.0f));
    hit = CastLightRay(&grid, -2.5f, 2.5f, 1.0f, 0.0f, 8.0f, 0.72f);
    CHECK(hit.distance == doctest::Approx(8.0f));
    CHECK(hit.transmission == doctest::Approx(0.72f));

    LightOccluderGrid inside;
    inside.Init(-4, -4, 12, 12);
    inside.SetCell(-3, -3, LightCellOccluder::WindowNorth);
    hit = CastLightRay(&inside, -2.5f, -2.5f, 1.0f, 0.0f, 4.0f, 0.72f);
    CHECK(hit.distance == doctest::Approx(0.0f));
    hit = CastLightRay(&inside, -2.5f, -2.5f, 0.0f, 1.0f, 4.0f, 0.72f);
    CHECK(hit.transmission == doctest::Approx(0.72f));
}

TEST_CASE("M37-T7 遮挡配置默认值：墙体/窗户/手电锥形可回退") {
    zl::core::Config shipped;
    REQUIRE_MESSAGE(shipped.LoadFile(std::string(ZL_SOURCE_DIR) + "/config/game.json"),
                    "config/game.json 加载失败");
    CHECK(shipped.Get<bool>("render.lightOcclusion", false));
    CHECK(shipped.Get<double>("render.lightWindowTransmission", 0.0) ==
          doctest::Approx(0.72));
    CHECK(shipped.Get<int>("render.lightRayCount", 0) == 48);
    CHECK(shipped.Get<double>("render.flashlightConeDegrees", 0.0) ==
          doctest::Approx(55.0));
}
