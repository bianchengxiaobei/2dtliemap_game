#include <doctest/doctest.h>

#include "core/Config.h"
#include "render/CellLighting.h"

namespace {

zl::render::CellLightSource WhiteLightAt(float x, float y, int z, float radius,
                                         float intensity) {
    zl::render::CellLightSource light;
    light.x = x;
    light.y = y;
    light.z = z;
    light.radius = radius;
    light.intensity = intensity;
    light.r = 1.0f;
    light.g = 1.0f;
    light.b = 1.0f;
    return light;
}

constexpr float kCornerAtUnitLight = 0.6776956f;  // LightFalloff(sqrt(0.5), 4)

}  // namespace

TEST_CASE("M39-T1 颜色：打包颜色转线性系数、亮度与饱和") {
    using namespace zl::render;
    const CellLightColor orange = LightColorFromPacked(0x003080FFu);
    CHECK(orange.r == doctest::Approx(1.0f));
    CHECK(orange.g == doctest::Approx(128.0f / 255.0f));
    CHECK(orange.b == doctest::Approx(48.0f / 255.0f));

    const CellLightColor saturated = SaturateLight({2.0f, -1.0f, 0.5f});
    CHECK(saturated.r == doctest::Approx(1.0f));
    CHECK(saturated.g == doctest::Approx(0.0f));
    CHECK(saturated.b == doctest::Approx(0.5f));

    CellLightColor white{1.0f, 1.0f, 1.0f};
    CHECK(CellLightLuminance(white) == doctest::Approx(1.0f));
    CellLightColor black{0.0f, 0.0f, 0.0f};
    CHECK(CellLightLuminance(black) == doctest::Approx(0.0f));
}

TEST_CASE("M39-T1 逐格光照：无光源只保留环境项") {
    using namespace zl::render;
    const CellLightSample sample =
        BuildCellLight(0, 0, 0, 0.25f, nullptr, 0, nullptr, 1.0f, 16);
    for (const CellLightColor& corner : sample.corner) {
        CHECK(corner.r == doctest::Approx(0.25f));
        CHECK(corner.g == doctest::Approx(0.25f));
        CHECK(corner.b == doctest::Approx(0.25f));
    }
    CHECK(sample.ambient.r == doctest::Approx(0.25f));
    CHECK(sample.seen);
    CHECK(sample.couldSee);
}

TEST_CASE("M39-T1 逐格光照：径向光源四角等距、半径外与跨层不参与") {
    using namespace zl::render;
    const CellLightSource light = WhiteLightAt(0.5f, 0.5f, 0, 4.0f, 1.0f);
    const CellLightSample sample =
        BuildCellLight(0, 0, 0, 0.0f, &light, 1, nullptr, 1.0f, 16);
    for (const CellLightColor& corner : sample.corner) {
        CHECK(corner.r == doctest::Approx(kCornerAtUnitLight).epsilon(0.005));
        CHECK(corner.g == doctest::Approx(kCornerAtUnitLight).epsilon(0.005));
        CHECK(corner.b == doctest::Approx(kCornerAtUnitLight).epsilon(0.005));
    }

    const CellLightSource outside = WhiteLightAt(10.5f, 10.5f, 0, 4.0f, 1.0f);
    const CellLightSample outsideSample =
        BuildCellLight(0, 0, 0, 0.1f, &outside, 1, nullptr, 1.0f, 16);
    CHECK(outsideSample.corner[0].r == doctest::Approx(0.1f));

    const CellLightSource otherFloor = WhiteLightAt(0.5f, 0.5f, 1, 4.0f, 1.0f);
    const CellLightSample otherFloorSample =
        BuildCellLight(0, 0, 0, 0.1f, &otherFloor, 1, nullptr, 1.0f, 16);
    CHECK(otherFloorSample.corner[0].r == doctest::Approx(0.1f));
}

TEST_CASE("M39-T1 逐格光照：多光源叠加饱和与环境项相加") {
    using namespace zl::render;
    const CellLightSource lights[2] = {
        WhiteLightAt(0.5f, 0.5f, 0, 4.0f, 1.0f),
        WhiteLightAt(0.5f, 0.5f, 0, 4.0f, 1.0f),
    };
    const CellLightSample sample =
        BuildCellLight(0, 0, 0, 0.0f, lights, 2, nullptr, 1.0f, 16);
    CHECK(sample.corner[0].r == doctest::Approx(1.0f));

    const CellLightSample ambientPlusLight =
        BuildCellLight(0, 0, 0, 0.2f, &lights[0], 1, nullptr, 1.0f, 16);
    CHECK(ambientPlusLight.corner[0].r ==
          doctest::Approx(0.2f + kCornerAtUnitLight).epsilon(0.005));
}

TEST_CASE("M39-T1 逐格光照：锥形光只照亮前方") {
    using namespace zl::render;
    CellLightSource cone = WhiteLightAt(0.5f, 0.5f, 0, 4.0f, 1.0f);
    cone.cone = true;
    cone.dirX = 1.0f;
    cone.dirY = 0.0f;
    cone.halfAngle = 0.5f;

    const CellLightSample front =
        BuildCellLight(2, 0, 0, 0.0f, &cone, 1, nullptr, 1.0f, 16);
    CHECK(front.corner[0].r > 0.1f);

    const CellLightSample back =
        BuildCellLight(-2, 0, 0, 0.0f, &cone, 1, nullptr, 1.0f, 16);
    for (const CellLightColor& corner : back.corner) {
        CHECK(corner.r == doctest::Approx(0.0f));
    }
}

TEST_CASE("M39-T1 逐格光照：墙体遮挡格心时整格回到环境项") {
    using namespace zl::render;
    const CellLightSource light = WhiteLightAt(0.5f, 0.5f, 0, 4.0f, 1.0f);

    LightOccluderGrid grid;
    grid.Init(-2, -2, 8, 8);
    grid.SetCell(1, 0, LightCellOccluder::Wall);

    const CellLightSample blocked =
        BuildCellLight(2, 0, 0, 0.1f, &light, 1, &grid, 1.0f, 16);
    for (const CellLightColor& corner : blocked.corner) {
        CHECK(corner.r == doctest::Approx(0.1f));
    }

    const CellLightSample clear =
        BuildCellLight(-2, 0, 0, 0.1f, &light, 1, nullptr, 1.0f, 16);
    CHECK(clear.corner[0].r > 0.1f);
    const CellLightSample sameWithOpenGrid =
        BuildCellLight(-2, 0, 0, 0.1f, &light, 1, &grid, 1.0f, 16);
    CHECK(sameWithOpenGrid.corner[0].r ==
          doctest::Approx(clear.corner[0].r).epsilon(0.005));
}

TEST_CASE("M39-T1 逐格光照：窗格按透射率衰减而墙体截断") {
    using namespace zl::render;
    const CellLightSource light = WhiteLightAt(0.5f, 0.5f, 0, 4.0f, 1.0f);
    const float transmission = 0.5f;

    LightOccluderGrid grid;
    grid.Init(-2, -2, 8, 8);
    grid.SetCell(1, 0, LightCellOccluder::Window);

    const CellLightSample open =
        BuildCellLight(2, 0, 0, 0.0f, &light, 1, nullptr, transmission, 16);
    const CellLightSample windowed =
        BuildCellLight(2, 0, 0, 0.0f, &light, 1, &grid, transmission, 16);
    CHECK(windowed.corner[1].r ==
          doctest::Approx(open.corner[1].r * transmission).epsilon(0.01));
    for (const CellLightColor& corner : windowed.corner) {
        CHECK(corner.r > 0.0f);
        CHECK(corner.r < open.corner[0].r);
    }
}

TEST_CASE("M39-T1 逐格光照：maxLights 预算与单点求值一致") {
    using namespace zl::render;
    const CellLightSource lights[2] = {
        WhiteLightAt(0.5f, 0.5f, 0, 4.0f, 0.4f),
        WhiteLightAt(0.5f, 0.5f, 0, 4.0f, 0.6f),
    };
    const CellLightSample limited =
        BuildCellLight(0, 0, 0, 0.0f, lights, 2, nullptr, 1.0f, 1);
    const float singleCorner = EvalCellLightAtPoint(
        lights, 1, 0.0f, 0.0f, 0, 0.0f, nullptr, 1.0f, 16).r;
    CHECK(limited.corner[0].r == doctest::Approx(singleCorner).epsilon(0.005));

    const CellLightSample noLights =
        BuildCellLight(0, 0, 0, 0.3f, lights, 2, nullptr, 1.0f, 0);
    CHECK(noLights.corner[0].r == doctest::Approx(0.3f));
}

TEST_CASE("M39-T1 逐格光照：角点顺序与可见格稀疏表") {
    using namespace zl::render;
    CellLightLayer layer;
    layer.Init(-2, -3, 4, 5);
    CHECK_FALSE(layer.Empty());
    CHECK(layer.MinX() == -2);
    CHECK(layer.MinY() == -3);
    CHECK(layer.Width() == 4);
    CHECK(layer.Height() == 5);
    CHECK(layer.Contains(-2, -3));
    CHECK(layer.Contains(1, 1));
    CHECK_FALSE(layer.Contains(2, 4));
    REQUIRE(layer.At(-2, -3) != nullptr);
    CHECK(layer.At(2, 4) == nullptr);

    CellLightSample sample;
    sample.corner[0] = {0.1f, 0.0f, 0.0f};
    sample.corner[1] = {0.2f, 0.0f, 0.0f};
    sample.corner[2] = {0.3f, 0.0f, 0.0f};
    sample.corner[3] = {0.4f, 0.0f, 0.0f};
    *layer.At(-2, -3) = sample;
    CHECK(layer.At(-2, -3)->corner[0].r == doctest::Approx(0.1f));
    CHECK(layer.At(-2, -3)->corner[3].r == doctest::Approx(0.4f));

    float ox = -1.0f;
    float oy = -1.0f;
    CellCornerOffset(0, &ox, &oy);
    CHECK(ox == doctest::Approx(0.0f));
    CHECK(oy == doctest::Approx(0.0f));
    CellCornerOffset(3, &ox, &oy);
    CHECK(ox == doctest::Approx(1.0f));
    CHECK(oy == doctest::Approx(1.0f));
}

TEST_CASE("M39-T2 地板四角色：顶点色打包与菱形尖端映射") {
    using namespace zl::render;
    CHECK(CellLightPackColor({1.0f, 0.5f, 0.0f}, 128) == 0x800080FFu);
    CHECK((CellLightPackColor({1.0f, 0.0f, 0.0f}, 255) & 0xFFu) == 255u);
    CHECK(((CellLightPackColor({1.0f, 0.0f, 0.0f}, 255) >> 8U) & 0xFFu) == 0u);

    CellLightSample sample;
    sample.corner[0] = {0.2f, 0.2f, 0.2f};  // NW
    sample.corner[1] = {0.4f, 0.4f, 0.4f};  // NE
    sample.corner[2] = {0.6f, 0.6f, 0.6f};  // SW
    sample.corner[3] = {0.8f, 0.8f, 0.8f};  // SE
    const std::array<std::uint32_t, 4> quad = CellLightQuadColors(sample, 200);
    CHECK((quad[0] >> 24U) == 200u);
    CHECK((quad[0] & 0xFFu) == 51u);   // TL = NW
    CHECK((quad[1] & 0xFFu) == 51u);   // TR = NW
    CHECK((quad[2] & 0xFFu) == 255u);  // BL = 2*SW - NW
    CHECK((quad[3] & 0xFFu) == 153u);  // BR = 2*NE - NW

    const auto tip = [&](std::uint32_t a, std::uint32_t b) {
        return (static_cast<float>(a & 0xFFu) + static_cast<float>(b & 0xFFu)) *
               0.5f / 255.0f;
    };
    CHECK(tip(quad[0], quad[1]) == doctest::Approx(0.2f).epsilon(0.01));
    CHECK(tip(quad[1], quad[3]) == doctest::Approx(0.4f).epsilon(0.01));
    CHECK(tip(quad[0], quad[2]) == doctest::Approx(0.6f).epsilon(0.01));
    CHECK(tip(quad[2], quad[3]) == doctest::Approx(0.8f).epsilon(0.01));

    CellLightSample contrast;
    contrast.corner[0] = {0.0f, 0.0f, 0.0f};
    contrast.corner[1] = {0.9f, 0.9f, 0.9f};
    contrast.corner[2] = {0.9f, 0.9f, 0.9f};
    contrast.corner[3] = {1.0f, 1.0f, 1.0f};
    const std::array<std::uint32_t, 4> clamped = CellLightQuadColors(contrast);
    CHECK((clamped[2] & 0xFFu) == 255u);
    CHECK((clamped[3] & 0xFFu) == 255u);
    CHECK((clamped[0] & 0xFFu) == 0u);
}

TEST_CASE("M39-T3 墙四角色与对象单色光照：N/W 取角与乘法") {
    using namespace zl::render;
    CellLightSample sample;
    sample.corner[0] = {0.2f, 0.2f, 0.2f};  // NW
    sample.corner[1] = {0.4f, 0.4f, 0.4f};  // NE
    sample.corner[2] = {0.6f, 0.6f, 0.6f};  // SW
    sample.corner[3] = {0.8f, 0.8f, 0.8f};  // SE

    const CellLightColor average = CellLightAverage(sample);
    CHECK(average.r == doctest::Approx(0.5f).epsilon(0.01));

    const std::array<std::uint32_t, 4> north =
        CellLightWallQuadColors(sample, 255, true);
    CHECK((north[0] & 0xFFu) == 51u);   // 左 = NW
    CHECK((north[1] & 0xFFu) == 102u);  // 右 = NE
    CHECK((north[2] & 0xFFu) == 51u);
    CHECK((north[3] & 0xFFu) == 102u);

    const std::array<std::uint32_t, 4> west =
        CellLightWallQuadColors(sample, 255, false);
    CHECK((west[0] & 0xFFu) == 153u);  // 左 = SW
    CHECK((west[1] & 0xFFu) == 51u);   // 右 = NW
    CHECK((west[2] & 0xFFu) == 153u);
    CHECK((west[3] & 0xFFu) == 51u);

    CHECK(CellLightMultiply(0xFFFFFFFFu, {0.5f, 0.5f, 0.5f}) == 0xFF7F7F7Fu);
    CHECK(CellLightMultiply(0x80FFFFFFu, {1.0f, 1.0f, 1.0f}) == 0x80FFFFFFu);
    CHECK(CellLightMultiply(0xFF0000FFu, {0.0f, 0.0f, 0.0f}) == 0xFF000000u);
}

TEST_CASE("M39-T4 光照模式：vertex/overlay 解析与旧别名回退") {
    using namespace zl::render;
    CHECK(LightingModeFromString("vertex", false) == LightingMode::Vertex);
    CHECK(LightingModeFromString("overlay", true) == LightingMode::Overlay);
    CHECK(LightingModeFromString("", true) == LightingMode::Vertex);
    CHECK(LightingModeFromString("", false) == LightingMode::Overlay);
    CHECK(LightingModeFromString("unknown", true) == LightingMode::Vertex);
    CHECK(LightingModeFromString("unknown", false) == LightingMode::Overlay);
    CHECK(std::string(LightingModeName(LightingMode::Vertex)) == "vertex");
    CHECK(std::string(LightingModeName(LightingMode::Overlay)) == "overlay");
}

TEST_CASE("M39-T1 配置默认值：默认 vertex、叠层关闭且预算可调") {
    zl::core::Config shipped;
    REQUIRE_MESSAGE(shipped.LoadFile(std::string(ZL_SOURCE_DIR) + "/config/game.json"),
                    "config/game.json 加载失败");
    CHECK(shipped.Get<std::string>("render.lightingMode", "") == "vertex");
    CHECK(shipped.Get<bool>("render.vertexLighting", false));
    CHECK_FALSE(shipped.Get<bool>("render.vertexLightingOverlay", true));
    CHECK(shipped.Get<bool>("render.wallVertexLighting", false));
    CHECK(shipped.Get<bool>("render.objectLighting", false));
    CHECK(shipped.Get<int>("render.vertexLightMaxLights", -1) == 16);
}
