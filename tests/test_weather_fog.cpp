#include <doctest/doctest.h>

#include <limits>

#include "core/Config.h"
#include "game/Weather.h"
#include "render/WeatherFog.h"
#include "render/WeatherFogNoise.h"
#include "render/WeatherFogQuality.h"

TEST_CASE("M37-T11 天气雾：雾强、室内衰减与上下渐变") {
    using namespace zl::render;
    WeatherFogParams params;
    params.alphaScale = 0.5f;
    params.indoorScale = 0.25f;

    CHECK(WeatherFogDensity(0.0f, false, params) == doctest::Approx(0.0f));
    CHECK(WeatherFogDensity(0.85f, false, params) == doctest::Approx(0.425f));
    CHECK(WeatherFogDensity(0.85f, true, params) == doctest::Approx(0.10625f));
    CHECK(WeatherFogDensity(2.0f, false, params) == doctest::Approx(0.5f));
    CHECK(WeatherFogDensity(-1.0f, false, params) == doctest::Approx(0.0f));

    CHECK(WeatherFogRowWeight(0.0f, 0.2f, 0.3f) == doctest::Approx(0.0f));
    CHECK(WeatherFogRowWeight(0.1f, 0.2f, 0.3f) == doctest::Approx(0.5f));
    CHECK(WeatherFogRowWeight(0.2f, 0.2f, 0.3f) == doctest::Approx(1.0f));
    CHECK(WeatherFogRowWeight(0.5f, 0.2f, 0.3f) == doctest::Approx(1.0f));
    CHECK(WeatherFogRowWeight(0.85f, 0.2f, 0.3f) == doctest::Approx(0.5f));
    CHECK(WeatherFogRowWeight(1.0f, 0.2f, 0.3f) == doctest::Approx(0.0f));
}

TEST_CASE("M37-T11 天气雾：两层权重、噪声确定性与漂移") {
    using namespace zl::render;
    WeatherFogParams params;
    params.secondLayerScale = 0.5f;
    const float noise = WeatherFogNoise(0.35f, 2.0f, 4.0f);
    CHECK(noise == doctest::Approx(WeatherFogNoise(0.35f, 2.0f, 4.0f)));
    CHECK(noise >= 0.0f);
    CHECK(noise <= 1.0f);

    CHECK(WeatherFogBandAlpha(0.4f, 0.5f, 0, 0.5f, params) ==
          doctest::Approx(0.1f));
    CHECK(WeatherFogBandAlpha(0.4f, 0.5f, 1, 0.5f, params) ==
          doctest::Approx(0.05f));
    CHECK(WeatherFogBandAlpha(2.0f, 1.0f, 0, 1.0f, params) ==
          doctest::Approx(0.95f));

    CHECK(WeatherFogDrift(0.0f, 0.25f) == doctest::Approx(0.0f));
    CHECK(WeatherFogDrift(1.0f, 0.25f) == doctest::Approx(0.25f));
    CHECK(WeatherFogDrift(4.0f, 0.25f) == doctest::Approx(0.0f));
    CHECK(WeatherFogDrift(1.0f, 2.0f) == doctest::Approx(0.0f));
}

TEST_CASE("M37-T11 天气雾配置默认值") {
    zl::core::Config shipped;
    REQUIRE_MESSAGE(shipped.LoadFile(std::string(ZL_SOURCE_DIR) + "/config/game.json"),
                    "config/game.json 加载失败");
    CHECK(shipped.Get<bool>("render.weatherFog", false));
    CHECK(shipped.Get<bool>("render.weatherFogPerPixel", false));
    CHECK(shipped.Get<int>("render.weatherFogRowStep", 0) == 1);
    CHECK(shipped.Get<double>("render.weatherFogRowAlpha", 0.0) ==
          doctest::Approx(1.0));
    CHECK(shipped.Get<double>("render.weatherFogRowHeight", 0.0) ==
          doctest::Approx(96.0));
    CHECK(shipped.Get<double>("render.weatherFogAlpha", 0.0) == doctest::Approx(0.38));
    CHECK(shipped.Get<double>("render.weatherFogIndoorScale", 0.0) ==
          doctest::Approx(0.18));
    CHECK(shipped.Get<int>("render.weatherFogBands", 0) == 10);
    CHECK(shipped.Get<int>("render.weatherFogPuffs", 0) == 24);
    CHECK(shipped.Get<double>("render.weatherFogClearRadius", 0.0) ==
          doctest::Approx(0.10));
    CHECK(shipped.Get<double>("render.weatherFogClearFeather", 0.0) ==
          doctest::Approx(0.18));
}

TEST_CASE("M37-T13 天气雾：室外行段合并与屏幕矩形") {
    using namespace zl::render;
    std::vector<bool> outdoor{true, true, false, false, true, true, true,
                              false, false, true};
    std::vector<WeatherFogRowSpan> spans;
    WeatherFogBuildRowSpans(
        0, static_cast<int>(outdoor.size()) - 1,
        [&outdoor](int x) { return outdoor[static_cast<std::size_t>(x)]; },
        spans);
    REQUIRE(spans.size() == 3);
    CHECK(spans[0].startX == 0);
    CHECK(spans[0].endX == 1);
    CHECK(spans[1].startX == 4);
    CHECK(spans[1].endX == 6);
    CHECK(spans[2].startX == 9);
    CHECK(spans[2].endX == 9);

    WeatherFogBuildRowSpans(0, 3, [](int) { return false; }, spans);
    CHECK(spans.empty());
    WeatherFogBuildRowSpans(5, 2, [](int) { return true; }, spans);
    CHECK(spans.empty());
    WeatherFogBuildRowSpans(0, 2, [](int) { return true; }, spans);
    REQUIRE(spans.size() == 1);
    CHECK(spans[0].startX == 0);
    CHECK(spans[0].endX == 2);

    const WeatherFogRowScreenRect rect =
        WeatherFogMakeRowRect(10, 2, 4, 0);
    CHECK(rect.x == doctest::Approx(-224.0f));
    CHECK(rect.y == doctest::Approx(80.0f));
    CHECK(rect.w == doctest::Approx(192.0f));
    CHECK(rect.h == doctest::Approx(96.0f));
    const WeatherFogRowScreenRect upper =
        WeatherFogMakeRowRect(10, 2, 4, 1);
    CHECK(upper.y == doctest::Approx(-16.0f));
}

TEST_CASE("M37-T29 天气雾：PZ 行高基准与上下边界") {
    using namespace zl::render;
    CHECK(kWeatherFogPzRowHeight == doctest::Approx(96.0f));

    const WeatherFogRowScreenRect row = WeatherFogMakeRowRect(10, 2, 4, 0);
    CHECK(row.y == doctest::Approx(80.0f));
    CHECK(row.h == doctest::Approx(96.0f));
    CHECK(row.y + row.h == doctest::Approx(176.0f));
    const WeatherFogRowScreenRect next = WeatherFogMakeRowRect(11, 2, 4, 0);
    CHECK(next.y == doctest::Approx(96.0f));
    CHECK(next.y + next.h == doctest::Approx(192.0f));
    const WeatherFogRowScreenRect upper = WeatherFogMakeRowRect(10, 2, 4, 1);
    CHECK(upper.y == doctest::Approx(-16.0f));

    zl::core::Config shipped;
    REQUIRE_MESSAGE(shipped.LoadFile(std::string(ZL_SOURCE_DIR) + "/config/game.json"),
                    "config/game.json 加载失败");
    CHECK(shipped.Get<double>("render.weatherFogRowHeight", 0.0) ==
          doctest::Approx(96.0));
}

TEST_CASE("M37-T30 天气雾：PZ 逐像素雾强不乘室内衰减") {
    using namespace zl::render;
    WeatherFogParams params;
    params.alphaScale = 0.38f;
    params.indoorScale = 0.18f;

    CHECK(WeatherFogPzDensity(0.85f, params) == doctest::Approx(0.323f));
    CHECK(WeatherFogPzDensity(0.0f, params) == doctest::Approx(0.0f));
    CHECK(WeatherFogPzDensity(2.0f, params) == doctest::Approx(0.38f));
    CHECK(WeatherFogDensity(0.85f, true, params) ==
          doctest::Approx(0.05814f));
    CHECK(WeatherFogDensity(0.85f, false, params) ==
          doctest::Approx(0.323f));

    params.indoorScale = 0.0f;
    CHECK(WeatherFogPzDensity(0.85f, params) == doctest::Approx(0.323f));
}

TEST_CASE("M37-T31 weather fog: PZ zLayer alpha and visibility") {
    using namespace zl::render;
    CHECK(WeatherFogPzLayerAlpha(0, true) == doctest::Approx(1.0f));
    CHECK(WeatherFogPzLayerAlpha(0, false) == doctest::Approx(1.0f));
    CHECK(WeatherFogPzLayerAlpha(1, true) == doctest::Approx(0.5f));
    CHECK(WeatherFogPzLayerAlpha(1, false) == doctest::Approx(1.0f));
    CHECK(WeatherFogPzLayerAlpha(-1, true) == doctest::Approx(0.0f));
    CHECK(WeatherFogPzLayerAlpha(2, true) == doctest::Approx(0.0f));

    CHECK(WeatherFogPzLayerVisible(0, true));
    CHECK(WeatherFogPzLayerVisible(0, false));
    CHECK_FALSE(WeatherFogPzLayerVisible(1, true));
    CHECK(WeatherFogPzLayerVisible(1, false));
    CHECK_FALSE(WeatherFogPzLayerVisible(2, false));
    CHECK_FALSE(WeatherFogPzLayerVisible(-1, false));

    const WeatherFogQualityProfile high =
        WeatherFogQualityProfileFor(true, false, 0.10f, 2.50f, 0.38f, 0.24f,
                                    1);
    CHECK(high.secondLayerScale ==
          doctest::Approx(WeatherFogPzLayerAlpha(1, true)));
    const WeatherFogQualityProfile low =
        WeatherFogQualityProfileFor(false, false, 0.10f, 2.50f, 0.38f, 0.24f,
                                    1);
    CHECK(low.secondLayerScale ==
          doctest::Approx(WeatherFogPzLayerAlpha(1, false)));
}

TEST_CASE("M37-T32 weather fog: PZ alphaBorders min composition") {
    using namespace zl::render;
    CHECK(WeatherFogPzBorderCompose(0.5f, 0.5f) ==
          doctest::Approx(0.5f));
    CHECK(WeatherFogPzBorderCompose(1.0f, 0.25f) ==
          doctest::Approx(0.25f));
    CHECK(WeatherFogPzBorderCompose(0.25f, 1.0f) ==
          doctest::Approx(0.25f));
    CHECK(WeatherFogPzBorderCompose(0.25f, 0.75f) ==
          doctest::Approx(0.25f));
    CHECK(WeatherFogPzBorderCompose(2.0f, 1.0f) ==
          doctest::Approx(1.0f));
    CHECK(WeatherFogPzBorderCompose(-1.0f, 1.0f) ==
          doctest::Approx(0.0f));
    CHECK(WeatherFogPzBorderCompose(
              std::numeric_limits<float>::quiet_NaN(), 1.0f) ==
          doctest::Approx(0.0f));

    WeatherFogShape shape;
    const float corner =
        WeatherFogBorderAlpha(0.03125f, 0.19f, shape, 1024.0f);
    CHECK(corner == doctest::Approx(0.5f));
    CHECK(corner != doctest::Approx(0.25f));
    CHECK(WeatherFogBorderAlpha(0.5f, 0.5f, shape, 1024.0f) ==
          doctest::Approx(1.0f));
    CHECK(WeatherFogBorderAlpha(0.0f, 0.5f, shape, 1024.0f) ==
          doctest::Approx(0.0f));
}

TEST_CASE("M37-T12 天气雾：雾团、近身清雾与确定性") {
    using namespace zl::render;
    WeatherFogParams params;
    params.puffAlphaScale = 0.9f;

    CHECK(WeatherFogNearFade(0.0f, 0.12f, 0.20f) == doctest::Approx(0.0f));
    CHECK(WeatherFogNearFade(0.12f, 0.12f, 0.20f) == doctest::Approx(0.0f));
    CHECK(WeatherFogNearFade(0.22f, 0.12f, 0.20f) == doctest::Approx(0.5f));
    CHECK(WeatherFogNearFade(0.32f, 0.12f, 0.20f) == doctest::Approx(1.0f));
    CHECK(WeatherFogNearFade(0.5f, 0.12f, 0.20f) == doctest::Approx(1.0f));

    const float puffX = WeatherFogPuffX(3, 1, 2.0f, 0.18f);
    CHECK(puffX >= 0.0f);
    CHECK(puffX < 1.0f);
    CHECK(puffX == doctest::Approx(WeatherFogPuffX(3, 1, 2.0f, 0.18f)));
    CHECK(puffX != doctest::Approx(WeatherFogPuffX(3, 1, 7.0f, 0.18f)));
    CHECK(WeatherFogPuffY(3, 1, 2.0f) >= 0.0f);
    CHECK(WeatherFogPuffY(3, 1, 2.0f) <= 1.0f);
    CHECK(WeatherFogPuffWidth(3, 1) >= 0.42f);
    CHECK(WeatherFogPuffWidth(3, 1) <= 0.82f);
    CHECK(WeatherFogPuffHeight(3, 1) >= 0.16f);
    CHECK(WeatherFogPuffHeight(3, 1) <= 0.32f);

    CHECK(WeatherFogPuffAlpha(0.4f, 0, 1.0f, 1.0f, 1.0f, params) ==
          doctest::Approx(0.36f));
    CHECK(WeatherFogPuffAlpha(0.4f, 1, 1.0f, 1.0f, 1.0f, params) ==
          doctest::Approx(0.18f));
    CHECK(WeatherFogPuffAlpha(0.4f, 0, 1.0f, 1.0f, 0.0f, params) ==
          doctest::Approx(0.0f));
}

TEST_CASE("M37-T14 天气雾：PZ 风角映射与雾色/风场状态") {
    using namespace zl::render;
    constexpr float kPi = 3.14159265358979323846f;

    const WeatherFogWind east = WeatherFogWindForAngle(0.0f);
    CHECK(east.x == doctest::Approx(0.70710678f));
    CHECK(east.y == doctest::Approx(-0.70710678f));

    const WeatherFogWind southWest =
        WeatherFogWindForAngle(-kPi * 0.25f);
    CHECK(southWest.x == doctest::Approx(1.0f).epsilon(0.0001));
    CHECK(southWest.y == doctest::Approx(0.0f).epsilon(0.0001));

    const WeatherFogWind invalid = WeatherFogWindForAngle(
        std::numeric_limits<float>::quiet_NaN());
    CHECK(invalid.x == doctest::Approx(0.0f));
    CHECK(invalid.y == doctest::Approx(0.0f));

    zl::game::WeatherParams params;
    zl::game::WeatherSystem system(params);
    system.SetOverride(zl::game::WeatherKind::Fog, 1000.0);
    const zl::game::WeatherState fog = system.Sample(10.0, 12);
    CHECK(fog.kind == zl::game::WeatherKind::Fog);
    CHECK(fog.fogColorR == doctest::Approx(0.886f));
    CHECK(fog.fogColorG == doctest::Approx(0.918f));
    CHECK(fog.fogColorB == doctest::Approx(0.945f));
    CHECK(fog.windAngleRadians == doctest::Approx(-0.213f));
    CHECK(fog.windIntensity == doctest::Approx(0.90f));

    system.SetOverride(zl::game::WeatherKind::ColdSnap, 1000.0);
    const zl::game::WeatherState cold = system.Sample(10.0, 12);
    CHECK(cold.kind == zl::game::WeatherKind::ColdSnap);
    CHECK(cold.fogColorB > cold.fogColorR);
    CHECK(cold.windAngleRadians != doctest::Approx(fog.windAngleRadians));
    CHECK(cold.windIntensity > 0.0f);
}

TEST_CASE("M37-T15 天气雾：PZ alphaCircle/alphaBorders") {
    using namespace zl::render;
    WeatherFogShape shape;
    CHECK(shape.circleAlpha == doctest::Approx(0.10f));
    CHECK(shape.circleRadius == doctest::Approx(2.50f));
    CHECK(shape.borderTop == doctest::Approx(0.38f));
    CHECK(shape.borderBottom == doctest::Approx(0.24f));
    CHECK(shape.borderSidePixels == doctest::Approx(64.0f));

    CHECK(WeatherFogAlphaCircle(0.0f, 2.5f, 0.10f) ==
          doctest::Approx(0.10f));
    CHECK(WeatherFogAlphaCircle(0.2f, 2.5f, 0.10f) ==
          doctest::Approx(0.55f));
    CHECK(WeatherFogAlphaCircle(0.4f, 2.5f, 0.10f) ==
          doctest::Approx(1.0f));
    CHECK(WeatherFogAlphaCircle(0.5f, 0.0f, 0.10f) ==
          doctest::Approx(0.10f));
    CHECK(WeatherFogAlphaCircle(
              std::numeric_limits<float>::quiet_NaN(), 2.5f, 0.10f) ==
          doctest::Approx(0.10f));

    CHECK(WeatherFogBorderAlpha(0.5f, 0.5f, shape) ==
          doctest::Approx(1.0f));
    CHECK(WeatherFogBorderAlpha(0.0f, 0.5f, shape) ==
          doctest::Approx(0.0f));
    CHECK(WeatherFogBorderAlpha(0.03f, 0.5f, shape) ==
          doctest::Approx(0.48f));
    CHECK(WeatherFogBorderAlpha(0.5f, 0.0f, shape) ==
          doctest::Approx(0.0f));
    CHECK(WeatherFogBorderAlpha(0.5f, 1.0f, shape) ==
          doctest::Approx(0.0f));

    zl::core::Config shipped;
    REQUIRE_MESSAGE(shipped.LoadFile(std::string(ZL_SOURCE_DIR) +
                                     "/config/game.json"),
                    "config/game.json 加载失败");
    CHECK(shipped.Get<double>("render.weatherFogCircleAlpha", 0.0) ==
          doctest::Approx(0.10));
    CHECK(shipped.Get<double>("render.weatherFogCircleRadius", 0.0) ==
          doctest::Approx(2.50));
    CHECK(shipped.Get<double>("render.weatherFogBorderTop", 0.0) ==
          doctest::Approx(0.38));
    CHECK(shipped.Get<double>("render.weatherFogBorderBottom", 0.0) ==
          doctest::Approx(0.24));
    CHECK(shipped.Get<double>("render.weatherFogBorderSidePixels", 0.0) ==
          doctest::Approx(64.0));
}

TEST_CASE("M37-T16 天气雾：PZ highQuality 档位") {
    using namespace zl::render;
    const WeatherFogCircleProfile highOutdoor =
        WeatherFogCircleProfileFor(true, false, 0.10f, 2.50f);
    CHECK(highOutdoor.alphaFloor == doctest::Approx(0.10f));
    CHECK(highOutdoor.radius == doctest::Approx(2.50f));

    const WeatherFogCircleProfile lowOutdoor =
        WeatherFogCircleProfileFor(false, false, 0.10f, 2.50f);
    CHECK(lowOutdoor.alphaFloor == doctest::Approx(0.16f));
    CHECK(lowOutdoor.radius == doctest::Approx(3.00f));

    const WeatherFogCircleProfile highIndoor =
        WeatherFogCircleProfileFor(true, true, 0.10f, 2.50f);
    CHECK(highIndoor.alphaFloor == doctest::Approx(0.0f));
    CHECK(highIndoor.radius == doctest::Approx(1.25f));

    const WeatherFogCircleProfile lowIndoor =
        WeatherFogCircleProfileFor(false, true, 0.10f, 2.50f);
    CHECK(lowIndoor.alphaFloor == doctest::Approx(0.0f));
    CHECK(lowIndoor.radius == doctest::Approx(1.50f));

    const WeatherFogCircleProfile custom =
        WeatherFogCircleProfileFor(false, false, 0.20f, 2.0f);
    CHECK(custom.alphaFloor == doctest::Approx(0.20f));
    CHECK(custom.radius == doctest::Approx(3.00f));

    zl::core::Config shipped;
    REQUIRE_MESSAGE(shipped.LoadFile(std::string(ZL_SOURCE_DIR) +
                                     "/config/game.json"),
                    "config/game.json 加载失败");
    CHECK(shipped.Get<bool>("render.weatherFogHighQuality", false));
}

TEST_CASE("M37-T17 天气雾：PZ 32px 行段侧边") {
    using namespace zl::render;
    WeatherFogShape shape;
    CHECK(WeatherFogBorderSideLocal(1024.0f, 64.0f) ==
          doctest::Approx(0.0625f));
    CHECK(WeatherFogBorderSideLocal(512.0f, 64.0f) ==
          doctest::Approx(0.125f));
    CHECK(WeatherFogBorderSideLocal(192.0f, 64.0f) ==
          doctest::Approx(1.0f / 3.0f));
    CHECK(WeatherFogBorderSideLocal(
              std::numeric_limits<float>::quiet_NaN(), 64.0f) ==
          doctest::Approx(1.0f));

    CHECK(WeatherFogBorderAlpha(0.03125f, 0.5f, shape, 1024.0f) ==
          doctest::Approx(0.5f));
    CHECK(WeatherFogBorderAlpha(0.0625f, 0.5f, shape, 1024.0f) ==
          doctest::Approx(1.0f));
    CHECK(WeatherFogBorderAlpha(0.5f, 0.19f, shape, 1024.0f) ==
          doctest::Approx(0.5f));
    CHECK(WeatherFogBorderAlpha(0.5f, 0.88f, shape, 1024.0f) ==
          doctest::Approx(0.5f));
    CHECK(WeatherFogBorderAlpha(0.5f, 0.5f, shape, 1024.0f) ==
          doctest::Approx(1.0f));

    zl::core::Config shipped;
    REQUIRE_MESSAGE(shipped.LoadFile(std::string(ZL_SOURCE_DIR) +
                                     "/config/game.json"),
                    "config/game.json 鍔犺浇澶辫触");
    CHECK(shipped.Get<double>("render.weatherFogBorderSidePixels", 0.0) ==
          doctest::Approx(64.0));
}

TEST_CASE("M37-T18 澶╂皵闆撅細PZ 浣庣敾璐ㄨ琛屾涓庡眰 alpha") {
    using namespace zl::render;
    const WeatherFogQualityProfile high =
        WeatherFogQualityProfileFor(true, false, 0.10f, 2.50f, 0.38f, 0.24f,
                                    1);
    CHECK(high.circle.alphaFloor == doctest::Approx(0.10f));
    CHECK(high.circle.radius == doctest::Approx(2.50f));
    CHECK(high.borderTop == doctest::Approx(0.38f));
    CHECK(high.borderBottom == doctest::Approx(0.24f));
    CHECK(high.secondLayerScale == doctest::Approx(0.5f));
    CHECK(high.rowStep == 1);

    const WeatherFogQualityProfile low =
        WeatherFogQualityProfileFor(false, false, 0.10f, 2.50f, 0.38f, 0.24f,
                                    1);
    CHECK(low.circle.alphaFloor == doctest::Approx(0.16f));
    CHECK(low.circle.radius == doctest::Approx(3.00f));
    CHECK(low.borderTop == doctest::Approx(0.32f));
    CHECK(low.borderBottom == doctest::Approx(0.32f));
    CHECK(low.secondLayerScale == doctest::Approx(1.0f));
    CHECK(low.rowStep == 2);

    const WeatherFogQualityProfile lowIndoor =
        WeatherFogQualityProfileFor(false, true, 0.10f, 2.50f, 0.38f, 0.24f,
                                    1);
    CHECK(lowIndoor.circle.alphaFloor == doctest::Approx(0.0f));
    CHECK(lowIndoor.circle.radius == doctest::Approx(1.50f));
    CHECK(lowIndoor.borderTop == doctest::Approx(0.32f));
    CHECK(lowIndoor.borderBottom == doctest::Approx(0.32f));
    CHECK(lowIndoor.secondLayerScale == doctest::Approx(1.0f));
    CHECK(lowIndoor.rowStep == 2);

    const WeatherFogQualityProfile custom =
        WeatherFogQualityProfileFor(false, false, 0.20f, 2.0f, 0.40f, 0.20f,
                                    4);
    CHECK(custom.circle.alphaFloor == doctest::Approx(0.20f));
    CHECK(custom.circle.radius == doctest::Approx(3.00f));
    CHECK(custom.borderTop == doctest::Approx(0.32f));
    CHECK(custom.borderBottom == doctest::Approx(0.32f));
    CHECK(custom.secondLayerScale == doctest::Approx(1.0f));
    CHECK(custom.rowStep == 4);

    const WeatherFogQualityProfile highCustom =
        WeatherFogQualityProfileFor(true, false, 0.10f, 2.50f, 0.40f, 0.20f,
                                    3);
    CHECK(highCustom.borderTop == doctest::Approx(0.40f));
    CHECK(highCustom.borderBottom == doctest::Approx(0.20f));
    CHECK(highCustom.secondLayerScale == doctest::Approx(0.5f));
    CHECK(highCustom.rowStep == 3);

    const WeatherFogQualityProfile lowZeroStep =
        WeatherFogQualityProfileFor(false, false, 0.10f, 2.50f, 0.38f, 0.24f,
                                    0);
    CHECK(lowZeroStep.rowStep == 2);
}

TEST_CASE("M37-T19 天气雾：PZ 载具 alpha 圆 2.0/2.6") {
    using namespace zl::render;
    const WeatherFogCircleProfile highVehicle =
        WeatherFogCircleProfileFor(true, false, 0.10f, 2.50f, true);
    CHECK(highVehicle.alphaFloor == doctest::Approx(0.0f));
    CHECK(highVehicle.radius == doctest::Approx(2.0f));

    const WeatherFogCircleProfile lowVehicle =
        WeatherFogCircleProfileFor(false, false, 0.10f, 2.50f, true);
    CHECK(lowVehicle.alphaFloor == doctest::Approx(0.0f));
    CHECK(lowVehicle.radius == doctest::Approx(2.6f));

    const WeatherFogCircleProfile vehicleIndoor =
        WeatherFogCircleProfileFor(true, true, 0.10f, 2.50f, true);
    CHECK(vehicleIndoor.alphaFloor == doctest::Approx(0.0f));
    CHECK(vehicleIndoor.radius == doctest::Approx(2.0f));

    const WeatherFogCircleProfile vehicleCustom =
        WeatherFogCircleProfileFor(true, false, 0.30f, 4.0f, true);
    CHECK(vehicleCustom.alphaFloor == doctest::Approx(0.0f));
    CHECK(vehicleCustom.radius == doctest::Approx(2.0f));

    const WeatherFogQualityProfile highVehicleProfile =
        WeatherFogQualityProfileFor(true, false, 0.10f, 2.50f, 0.38f, 0.24f,
                                    1, true);
    CHECK(highVehicleProfile.circle.alphaFloor == doctest::Approx(0.0f));
    CHECK(highVehicleProfile.circle.radius == doctest::Approx(2.0f));
    CHECK(highVehicleProfile.borderTop == doctest::Approx(0.38f));
    CHECK(highVehicleProfile.borderBottom == doctest::Approx(0.24f));

    const WeatherFogQualityProfile lowVehicleProfile =
        WeatherFogQualityProfileFor(false, false, 0.10f, 2.50f, 0.38f, 0.24f,
                                    1, true);
    CHECK(lowVehicleProfile.circle.alphaFloor == doctest::Approx(0.0f));
    CHECK(lowVehicleProfile.circle.radius == doctest::Approx(2.6f));
    CHECK(lowVehicleProfile.borderTop == doctest::Approx(0.32f));
    CHECK(lowVehicleProfile.borderBottom == doctest::Approx(0.32f));
    CHECK(lowVehicleProfile.secondLayerScale == doctest::Approx(1.0f));
    CHECK(lowVehicleProfile.rowStep == 2);
}

TEST_CASE("M37-T20 天气雾：PZ 2D 三通道噪声与 alpha 曲线") {
    using namespace zl::render;
    CHECK(WeatherFogPzNoiseCombine(0.0f, 0.0f, 0.0f) ==
          doctest::Approx(0.5f));
    CHECK(WeatherFogPzNoiseCombine(0.5f, 0.5f, 0.5f) ==
          doctest::Approx(0.75f));
    CHECK(WeatherFogPzNoiseCombine(1.0f, 1.0f, 1.0f) ==
          doctest::Approx(1.0f));
    CHECK(WeatherFogPzAlphaCurve(0.0f) == doctest::Approx(0.0f));
    CHECK(WeatherFogPzAlphaCurve(0.5f) == doctest::Approx(0.0f));
    CHECK(WeatherFogPzAlphaCurve(0.75f) == doctest::Approx(0.5f));
    CHECK(WeatherFogPzAlphaCurve(1.0f) == doctest::Approx(1.0f));
}

TEST_CASE("M37-T21 天气雾：PZ 逐行 cameraInfo.w 边界偏移") {
    using namespace zl::render;
    CHECK(WeatherFogPzRowOffset(0) == doctest::Approx(0.3f));
    CHECK(WeatherFogPzRowOffset(1) == doctest::Approx(0.8f));
    CHECK(WeatherFogPzRowOffset(2) == doctest::Approx(0.0f));
    CHECK(WeatherFogPzRowOffset(29) == doctest::Approx(0.7f));
    CHECK(WeatherFogPzRowOffset(30) == doctest::Approx(0.3f));
    CHECK(WeatherFogPzRowOffset(31) == doctest::Approx(0.8f));
    CHECK(WeatherFogPzRowOffset(-1) == doctest::Approx(0.7f));
    CHECK(WeatherFogPzBorderHeight(0.38f, 0.0f) ==
          doctest::Approx(0.38f));
    CHECK(WeatherFogPzBorderHeight(0.38f, 1.0f) ==
          doctest::Approx(0.19f));
    CHECK(WeatherFogPzBorderHeight(0.24f, 2.0f) ==
          doctest::Approx(0.12f));
}

TEST_CASE("M37-T22 天气雾：PZ fcoord 屏幕坐标与三通道风偏移") {
    using namespace zl::render;
    const WeatherFogUv topLeft =
        WeatherFogPzScreenUv(0.0f, 0.0f, 1920.0f, 1080.0f, 1.0f, 0.0f, 0.0f);
    CHECK(topLeft.x == doctest::Approx(0.0f));
    CHECK(topLeft.y == doctest::Approx(0.216f));

    const WeatherFogUv center =
        WeatherFogPzScreenUv(960.0f, 540.0f, 1920.0f, 1080.0f, 1.0f,
                             0.0f, 0.0f);
    CHECK(center.x == doctest::Approx(0.192f));
    CHECK(center.y == doctest::Approx(0.108f));

    const WeatherFogUv offset =
        WeatherFogPzScreenUv(960.0f, 540.0f, 1920.0f, 1080.0f, 1.0f,
                             100.0f, 200.0f);
    CHECK(offset.x == doctest::Approx(0.212f));
    CHECK(offset.y == doctest::Approx(0.148f));

    const WeatherFogUv zoomed =
        WeatherFogPzScreenUv(960.0f, 540.0f, 1920.0f, 1080.0f, 0.5f,
                             0.0f, 0.0f);
    CHECK(zoomed.x == doctest::Approx(0.096f));
    CHECK(zoomed.y == doctest::Approx(0.162f));

    const WeatherFogUv origin =
        WeatherFogPzWorldOffset(960.0f, 540.0f, 1920.0f, 1080.0f, 1.0f);
    CHECK(origin.x == doctest::Approx(0.0f));
    CHECK(origin.y == doctest::Approx(0.0f));
    const WeatherFogUv shifted =
        WeatherFogPzWorldOffset(1000.0f, 600.0f, 1920.0f, 1080.0f, 2.0f);
    CHECK(shifted.x == doctest::Approx(80.0f));
    CHECK(shifted.y == doctest::Approx(120.0f));

    const WeatherFogUv base{0.1f, 0.2f};
    const WeatherFogUv red = WeatherFogPzChannelUv(base, 10.0f, 20.0f, 0);
    CHECK(red.x == doctest::Approx(0.1035f));
    CHECK(red.y == doctest::Approx(0.207f));
    const WeatherFogUv green = WeatherFogPzChannelUv(base, 10.0f, 20.0f, 1);
    CHECK(green.x == doctest::Approx(0.107f));
    CHECK(green.y == doctest::Approx(0.214f));
    const WeatherFogUv blue = WeatherFogPzChannelUv(base, 10.0f, 20.0f, 2);
    CHECK(blue.x == doctest::Approx(0.312f));
    CHECK(blue.y == doctest::Approx(0.624f));
}

TEST_CASE("M37-T23 天气雾：PZ scalingX/Y 累计风缩放") {
    using namespace zl::render;
    const WeatherFogUv first =
        WeatherFogPzWindStep({}, 0.0f, 1.0f, 0.8f);
    CHECK(first.x == doctest::Approx(0.5656854f));
    CHECK(first.y == doctest::Approx(-0.5656854f));

    const WeatherFogUv second =
        WeatherFogPzWindStep(first, 0.0f, 1.0f, 0.8f);
    CHECK(second.x == doctest::Approx(1.1313708f));
    CHECK(second.y == doctest::Approx(-1.1313708f));

    const WeatherFogUv half =
        WeatherFogPzWindStep({0.1f, 0.2f}, 0.0f, 0.5f, 0.8f);
    CHECK(half.x == doctest::Approx(0.3828427f));
    CHECK(half.y == doctest::Approx(-0.0828427f));

    const WeatherFogUv still =
        WeatherFogPzWindStep({0.1f, 0.2f}, 0.0f, 1.0f, 0.0f);
    CHECK(still.x == doctest::Approx(0.1f));
    CHECK(still.y == doctest::Approx(0.2f));

    const WeatherFogUv invalid =
        WeatherFogPzWindStep({0.1f, 0.2f}, std::numeric_limits<float>::quiet_NaN(),
                             1.0f, 0.8f);
    CHECK(invalid.x == doctest::Approx(0.1f));
    CHECK(invalid.y == doctest::Approx(0.2f));
}

TEST_CASE("M37-T24 天气雾：PZ NoiseTexture 尺寸、确定性与通道统计") {
    using namespace zl::render;
    CHECK(kWeatherFogPzNoiseTextureSize == 512);
    CHECK(WeatherFogBuildPzNoiseTexture(0).empty());
    CHECK(WeatherFogBuildPzNoiseTexture(4).empty());
    CHECK(WeatherFogBuildPzNoiseTexture(2049).empty());

    constexpr int size = 64;
    const std::vector<std::uint8_t> first =
        WeatherFogBuildPzNoiseTexture(size);
    const std::vector<std::uint8_t> second =
        WeatherFogBuildPzNoiseTexture(size);
    REQUIRE(first.size() == static_cast<std::size_t>(size) * size * 4);
    CHECK(first == second);

    double sums[4] = {0.0, 0.0, 0.0, 0.0};
    int alphaMin = 255;
    int alphaMax = 0;
    for (std::size_t i = 0; i < first.size(); i += 4) {
        for (int channel = 0; channel < 4; ++channel) {
            sums[channel] += first[i + static_cast<std::size_t>(channel)];
        }
        alphaMin = std::min(alphaMin, static_cast<int>(first[i + 3]));
        alphaMax = std::max(alphaMax, static_cast<int>(first[i + 3]));
    }
    const double pixelCount = static_cast<double>(size) * size;
    for (double sum : sums) {
        const double mean = sum / pixelCount / 255.0;
        CHECK(mean > 0.20);
        CHECK(mean < 0.80);
    }
    CHECK(alphaMin >= 3);
    CHECK(alphaMax > 128);
}

TEST_CASE("M37-T25 weather fog: PZ thunderstorm alpha circle") {
    using namespace zl::render;
    const WeatherFogCircleProfile highOutdoor =
        WeatherFogCircleProfileFor(true, false, 0.10f, 2.50f);
    CHECK(highOutdoor.radius == doctest::Approx(2.50f));

    const WeatherFogCircleProfile highStorm =
        WeatherFogCircleProfileFor(true, false, 0.10f, 2.50f, false, true);
    CHECK(highStorm.alphaFloor == doctest::Approx(0.10f));
    CHECK(highStorm.radius == doctest::Approx(1.50f));

    const WeatherFogCircleProfile lowStorm =
        WeatherFogCircleProfileFor(false, false, 0.10f, 2.50f, false, true);
    CHECK(lowStorm.alphaFloor == doctest::Approx(0.16f));
    CHECK(lowStorm.radius == doctest::Approx(1.80f));

    const WeatherFogCircleProfile indoorStorm =
        WeatherFogCircleProfileFor(true, true, 0.10f, 2.50f, false, true);
    CHECK(indoorStorm.radius == doctest::Approx(1.25f));

    const WeatherFogCircleProfile vehicleStorm =
        WeatherFogCircleProfileFor(true, false, 0.10f, 2.50f, true, true);
    CHECK(vehicleStorm.radius == doctest::Approx(2.0f));

    const WeatherFogCircleProfile customStorm =
        WeatherFogCircleProfileFor(true, false, 0.20f, 4.0f, false, true);
    CHECK(customStorm.radius == doctest::Approx(2.4f));

    const WeatherFogQualityProfile highQualityStorm =
        WeatherFogQualityProfileFor(true, false, 0.10f, 2.50f, 0.38f, 0.24f,
                                    1, false, true);
    CHECK(highQualityStorm.circle.radius == doctest::Approx(1.50f));
    CHECK(highQualityStorm.borderTop == doctest::Approx(0.38f));
    CHECK(highQualityStorm.borderBottom == doctest::Approx(0.24f));

    zl::game::WeatherParams params;
    params.periodMinutes = 60.0f;
    params.transitionMinutes = 0.0f;
    params.clearWeight = 0.0f;
    params.rainWeight = 1.0f;
    params.fogWeight = 0.0f;
    params.coldSnapWeight = 0.0f;
    params.thunderStormChance = 1.0f;
    zl::game::WeatherSystem stormSystem(params);
    const zl::game::WeatherState storm = stormSystem.Sample(100.0, 12);
    CHECK(storm.kind == zl::game::WeatherKind::Rain);
    CHECK(storm.thunderStorm);

    params.thunderStormChance = 0.0f;
    zl::game::WeatherSystem rainSystem(params);
    const zl::game::WeatherState rain = rainSystem.Sample(100.0, 12);
    CHECK(rain.kind == zl::game::WeatherKind::Rain);
    CHECK_FALSE(rain.thunderStorm);

    params.thunderStormChance = 1.0f;
    params.rainWeight = 0.0f;
    params.fogWeight = 1.0f;
    zl::game::WeatherSystem fogSystem(params);
    const zl::game::WeatherState fog = fogSystem.Sample(100.0, 12);
    CHECK(fog.kind == zl::game::WeatherKind::Fog);
    CHECK_FALSE(fog.thunderStorm);
}

TEST_CASE("M37-T26 weather fog: PZ alpha circle player screen center") {
    using namespace zl::render;
    const WeatherFogUv center =
        WeatherFogPzCircleCenter(960.0f, 540.0f, 1920.0f, 1080.0f);
    CHECK(center.x == doctest::Approx(0.5f));
    CHECK(center.y == doctest::Approx(0.5f));

    const WeatherFogUv topLeft = WeatherFogPzCircleCenter(
        0.0f, 0.0f, 1920.0f, 1080.0f);
    CHECK(topLeft.x == doctest::Approx(0.0f));
    CHECK(topLeft.y == doctest::Approx(0.0f));
    const WeatherFogUv bottomRight = WeatherFogPzCircleCenter(
        1920.0f, 1080.0f, 1920.0f, 1080.0f);
    CHECK(bottomRight.x == doctest::Approx(1.0f));
    CHECK(bottomRight.y == doctest::Approx(1.0f));

    const WeatherFogUv offscreen = WeatherFogPzCircleCenter(
        2400.0f, -200.0f, 1920.0f, 1080.0f);
    CHECK(offscreen.x == doctest::Approx(1.25f));
    CHECK(offscreen.y == doctest::Approx(-0.1851852f));

    const WeatherFogUv clamped = WeatherFogPzCircleCenter(
        6000.0f, -3000.0f, 1920.0f, 1080.0f);
    CHECK(clamped.x == doctest::Approx(3.0f));
    CHECK(clamped.y == doctest::Approx(-2.0f));

    const WeatherFogUv invalid = WeatherFogPzCircleCenter(
        std::numeric_limits<float>::quiet_NaN(), 0.0f, 1920.0f, 1080.0f);
    CHECK(invalid.x == doctest::Approx(0.5f));
    CHECK(invalid.y == doctest::Approx(0.5f));

    WeatherFogShape shape;
    CHECK(shape.circleCenterX == doctest::Approx(0.5f));
    CHECK(shape.circleCenterY == doctest::Approx(0.5f));
}

TEST_CASE("M37-T27 weather fog: PZ fogIntensity stepped update") {
    using namespace zl::render;
    CHECK(WeatherFogPzIntensityStep(0.0f, 0.85f, 1.0f) ==
          doctest::Approx(0.005f));
    CHECK(WeatherFogPzIntensityStep(0.005f, 0.85f, 1.0f) ==
          doctest::Approx(0.01f));
    CHECK(WeatherFogPzIntensityStep(0.845f, 0.85f, 1.0f) ==
          doctest::Approx(0.85f));
    CHECK(WeatherFogPzIntensityStep(0.85f, 0.12f, 1.0f) ==
          doctest::Approx(0.845f));
    CHECK(WeatherFogPzIntensityStep(0.125f, 0.12f, 1.0f) ==
          doctest::Approx(0.12f));
    CHECK(WeatherFogPzIntensityStep(0.5f, 0.85f, 0.0f) ==
          doctest::Approx(0.5f));
    CHECK(WeatherFogPzIntensityStep(0.5f, 0.85f, -1.0f) ==
          doctest::Approx(0.5f));
    CHECK(WeatherFogPzIntensityStep(
              0.5f, std::numeric_limits<float>::quiet_NaN(), 1.0f) ==
          doctest::Approx(0.5f));
    CHECK(WeatherFogPzIntensityStep(
              std::numeric_limits<float>::quiet_NaN(), 0.85f, 1.0f) ==
          doctest::Approx(0.005f));
    CHECK(WeatherFogPzIntensityStep(0.999f, 2.0f, 1.0f) ==
          doctest::Approx(1.0f));
    CHECK(WeatherFogPzIntensityStep(0.5f, -1.0f, 1.0f) ==
          doctest::Approx(0.495f));
    CHECK(WeatherFogPzIntensityStep(0.0f, 1.0f, 2.0f, 0.01f) ==
          doctest::Approx(0.02f));
    CHECK(WeatherFogPzIntensityStep(
              0.0f, 1.0f, 1.0f,
              std::numeric_limits<float>::quiet_NaN()) ==
          doctest::Approx(0.005f));
    CHECK(WeatherFogPzIntensityStep(0.4f, 0.4f, 1.0f) ==
          doctest::Approx(0.4f));
    CHECK(WeatherFogPzIntensityStep(
              0.5f, 0.85f, std::numeric_limits<float>::quiet_NaN()) ==
          doctest::Approx(0.5f));
}

TEST_CASE("M37-T28 weather fog: PZ update tick multiplier") {
    using namespace zl::render;
    CHECK(WeatherFogPzTickMultiplier(1.0f / 60.0f) ==
          doctest::Approx(0.8f));
    CHECK(WeatherFogPzTickMultiplier(1.0f / 30.0f) ==
          doctest::Approx(1.6f));
    CHECK(WeatherFogPzTickMultiplier(1.0f) == doctest::Approx(3.2f));
    CHECK(WeatherFogPzTickMultiplier(0.0f) == doctest::Approx(0.0f));
    CHECK(WeatherFogPzTickMultiplier(-1.0f) == doctest::Approx(0.0f));
    CHECK(WeatherFogPzTickMultiplier(
              std::numeric_limits<float>::quiet_NaN()) ==
          doctest::Approx(0.8f));
    CHECK(WeatherFogPzIntensityStep(
              0.0f, 0.85f,
              WeatherFogPzTickMultiplier(1.0f / 60.0f)) ==
          doctest::Approx(0.004f));
}

TEST_CASE("M37-T33 weather fog: PZ row alpha without screen row weight") {
    using namespace zl::render;
    CHECK(WeatherFogPzRowAlpha(0.323f, 1.0f, 1.0f) ==
          doctest::Approx(0.323f));
    CHECK(WeatherFogPzRowAlpha(0.323f, 0.20f, 0.5f) ==
          doctest::Approx(0.0323f));
    CHECK(WeatherFogPzRowAlpha(1.0f, 1.0f, 1.0f) ==
          doctest::Approx(1.0f));
    CHECK(WeatherFogPzRowAlpha(2.0f, 2.0f, 2.0f) ==
          doctest::Approx(1.0f));
    CHECK(WeatherFogPzRowAlpha(-1.0f, 1.0f, 1.0f) ==
          doctest::Approx(0.0f));
    CHECK(WeatherFogPzRowAlpha(
              std::numeric_limits<float>::quiet_NaN(), 1.0f, 1.0f) ==
          doctest::Approx(0.0f));
    CHECK(WeatherFogPzRowAlpha(
              1.0f, std::numeric_limits<float>::quiet_NaN(), 1.0f) ==
          doctest::Approx(0.0f));
    CHECK(WeatherFogPzRowAlpha(0.5f, 0.5f, 0.5f) ==
          doctest::Approx(0.125f));
}

TEST_CASE("M37-T34 weather fog: PZ row rect horizontal bounds") {
    using namespace zl::render;
    const float halfW = static_cast<float>(zl::core::kTileW) * 0.5f;
    const WeatherFogRowScreenRect row = WeatherFogMakeRowRect(10, 2, 4, 0);
    CHECK(row.x == doctest::Approx((2 - 8) * halfW - halfW));
    CHECK(row.w == doctest::Approx(3.0f * zl::core::kTileW));
    CHECK(row.x + row.w ==
          doctest::Approx((4 - 6) * halfW + halfW));
    CHECK(row.h == doctest::Approx(kWeatherFogPzRowHeight));

    const WeatherFogRowScreenRect next = WeatherFogMakeRowRect(10, 5, 7, 0);
    CHECK(next.x == doctest::Approx(row.x + row.w));
    CHECK(next.w == doctest::Approx(3.0f * zl::core::kTileW));

    const WeatherFogRowScreenRect single = WeatherFogMakeRowRect(10, 3, 3, 0);
    CHECK(single.x == doctest::Approx((3 - 7) * halfW - halfW));
    CHECK(single.w == doctest::Approx(static_cast<float>(zl::core::kTileW)));

    const WeatherFogRowScreenRect upper =
        WeatherFogMakeRowRect(10, 2, 4, 1);
    CHECK(upper.x == doctest::Approx(row.x));
    CHECK(upper.w == doctest::Approx(row.w));
    CHECK(upper.y == doctest::Approx(row.y - 96.0f));
}

TEST_CASE("M37-T35 weather fog: PZ fog color direct") {
    using namespace zl::render;
    CHECK(WeatherFogPzColorByte(0.0f) == 0);
    CHECK(WeatherFogPzColorByte(0.5f) == 128);
    CHECK(WeatherFogPzColorByte(1.0f) == 255);
    CHECK(WeatherFogPzColorByte(1.5f) == 255);
    CHECK(WeatherFogPzColorByte(-0.1f) == 0);
    CHECK(WeatherFogPzColorByte(
              std::numeric_limits<float>::quiet_NaN()) == 0);
    CHECK(WeatherFogPzColorByte(0.886f) == 226);
}

TEST_CASE("M37-T36 weather fog: PZ rows interleaved with painter order") {
    using namespace zl::render;
    const std::vector<WeatherFogRowKey> rows = {
        {0, 4}, {0, 8}, {0, 12}, {1, 6}, {1, 10}};

    CHECK(WeatherFogRowsThrough(rows, 0, 0, 3) == 0);
    CHECK(WeatherFogRowsThrough(rows, 0, 0, 4) == 0);
    CHECK(WeatherFogRowsThrough(rows, 0, 0, 5) == 1);
    CHECK(WeatherFogRowsThrough(rows, 0, 0, 8) == 1);
    CHECK(WeatherFogRowsThrough(rows, 0, 0, 9) == 2);
    CHECK(WeatherFogRowsThrough(rows, 0, 0, 99) == 3);
    CHECK(WeatherFogRowsThrough(rows, 0, 1, 6) == 3);
    CHECK(WeatherFogRowsThrough(rows, 0, 1, 7) == 4);
    CHECK(WeatherFogRowsThrough(rows, 0, 1, 10) == 4);
    CHECK(WeatherFogRowsThrough(rows, 0, 1, 11) == 5);
    CHECK(WeatherFogRowsThrough(rows, 3, 1, 10) == 4);
    CHECK(WeatherFogRowsThrough(rows, 5, 1, 99) == 5);
    CHECK(WeatherFogRowsThrough(rows, 9, 1, 99) == 5);

    const std::vector<WeatherFogRowKey> empty;
    CHECK(WeatherFogRowsThrough(empty, 0, 0, 0) == 0);
    CHECK(WeatherFogRowsThrough(empty, 7, 1, 99) == 0);

    const std::vector<WeatherFogRowKey> single = {{0, -20}};
    CHECK(WeatherFogRowsThrough(single, 0, 0, -21) == 0);
    CHECK(WeatherFogRowsThrough(single, 0, 0, -20) == 0);
    CHECK(WeatherFogRowsThrough(single, 0, 0, -19) == 1);
}

TEST_CASE("M37-T38 weather fog: PZ empty squares cast fog") {
    using namespace zl::render;
    CHECK(WeatherFogPzSquareCastsFog(false, -1, 0));
    CHECK(WeatherFogPzSquareCastsFog(true, -1, 0));
    CHECK_FALSE(WeatherFogPzSquareCastsFog(true, 7, 0));
    CHECK_FALSE(WeatherFogPzSquareCastsFog(false, 7, 0));
    CHECK_FALSE(WeatherFogPzSquareCastsFog(false, -1, 1));
    CHECK(WeatherFogPzSquareCastsFog(true, -1, 1));
    CHECK_FALSE(WeatherFogPzSquareCastsFog(true, 3, 1));
    CHECK_FALSE(WeatherFogPzSquareCastsFog(true, -1, -1));
    CHECK_FALSE(WeatherFogPzSquareCastsFog(true, -1, 2));

    std::vector<bool> exists = {true, false, false, true, true, true};
    std::vector<int> rooms = {-1, -1, -1, -1, 7, -1};
    std::vector<WeatherFogRowSpan> spans;
    WeatherFogBuildRowSpans(
        0, 5,
        [&](int x) {
            return WeatherFogPzSquareCastsFog(exists[x], rooms[x], 0);
        },
        spans);
    CHECK(spans.size() == 2);
    CHECK(spans[0].startX == 0);
    CHECK(spans[0].endX == 3);
    CHECK(spans[1].startX == 5);
    CHECK(spans[1].endX == 5);
}

TEST_CASE("M37-T37 weather fog: PZ row-alpha baseline") {
    using namespace zl::render;
    zl::core::Config shipped;
    REQUIRE_MESSAGE(shipped.LoadFile(std::string(ZL_SOURCE_DIR) + "/config/game.json"),
                    "config/game.json 加载失败");
    CHECK(shipped.Get<double>("render.weatherFogAlpha", 0.0) ==
          doctest::Approx(0.38));
    CHECK(shipped.Get<double>("render.weatherFogRowAlpha", 0.0) ==
          doctest::Approx(1.0));

    WeatherFogParams params;
    params.alphaScale = 0.38f;
    CHECK(WeatherFogPzDensity(0.85f, params) == doctest::Approx(0.323f));
    CHECK(WeatherFogPzRowAlpha(0.323f, 1.0f, 1.0f) ==
          doctest::Approx(0.323f));
    CHECK(WeatherFogPzRowAlpha(0.323f, 1.0f, 0.5f) ==
          doctest::Approx(0.1615f));
}
