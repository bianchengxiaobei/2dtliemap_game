#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <vector>

#include "core/Constants.h"

namespace zl::render {

struct WeatherFogParams {
    float alphaScale = 0.38f;
    float indoorScale = 0.18f;
    float secondLayerScale = 0.5f;
    float driftSpeed = 0.18f;
    float topAlphaHeight = 0.22f;
    float bottomAlphaHeight = 0.30f;
    int puffCount = 24;
    float clearRadius = 0.10f;
    float clearFeather = 0.18f;
    float puffAlphaScale = 1.50f;
};

struct WeatherFogVertex {
    float x = 0.0f;
    float y = 0.0f;
    float u = 0.0f;
    float v = 0.0f;
    std::uint32_t abgr = 0xffffffffU;
    float rowOffset = 0.0f;
};
static_assert(sizeof(WeatherFogVertex) == 24,
              "WeatherFogVertex 必须是紧凑 24 字节（与 fog 顶点布局一致）");

struct WeatherFogRowSpan {
    int startX = 0;
    int endX = 0;
};

struct WeatherFogRowScreenRect {
    float x = 0.0f;
    float y = 0.0f;
    float w = 0.0f;
    float h = 0.0f;
};

struct WeatherFogWind {
    float x = 0.0f;
    float y = 0.0f;
};

struct WeatherFogShape {
    float circleAlpha = 0.10f;
    float circleRadius = 2.50f;
    float circleCenterX = 0.5f;
    float circleCenterY = 0.5f;
    float borderTop = 0.38f;
    float borderBottom = 0.24f;
    float borderSidePixels = 64.0f;
    float zoom = 1.0f;
};

inline float WeatherFogSmoothStep(float edge0, float edge1, float value) {
    if (!(edge1 > edge0)) {
        return value >= edge1 ? 1.0f : 0.0f;
    }
    const float t = std::clamp((value - edge0) / (edge1 - edge0), 0.0f,
                               1.0f);
    return t * t * (3.0f - 2.0f * t);
}

inline float WeatherFogAlphaCircle(float distance, float radius,
                                   float floorAlpha) {
    if (!std::isfinite(distance) || !std::isfinite(radius) ||
        !std::isfinite(floorAlpha)) {
        return std::clamp(floorAlpha, 0.0f, 1.0f);
    }
    const float base =
        WeatherFogSmoothStep(0.01f, 0.99f,
                             std::max(distance, 0.0f) *
                                 std::clamp(radius, 0.0f, 8.0f));
    const float floor = std::clamp(floorAlpha, 0.0f, 1.0f);
    return std::clamp(floor + (1.0f - floor) * base, 0.0f, 1.0f);
}

inline float WeatherFogBorderSideLocal(float segmentWidthPixels,
                                       float sidePixels) {
    if (!std::isfinite(segmentWidthPixels) ||
        !std::isfinite(sidePixels) || segmentWidthPixels <= 0.0f) {
        return 1.0f;
    }
    return std::clamp(sidePixels / segmentWidthPixels, 0.001f, 4.0f);
}

inline float WeatherFogPzBorderCompose(float horizontal, float vertical) {
    if (!std::isfinite(horizontal) || !std::isfinite(vertical)) {
        return 0.0f;
    }
    return std::clamp(
        std::min(std::clamp(horizontal, 0.0f, 1.0f),
                 std::clamp(vertical, 0.0f, 1.0f)),
        0.0f, 1.0f);
}

inline float WeatherFogBorderAlpha(float localX, float localY,
                                   const WeatherFogShape& shape,
                                   float segmentWidthPixels = 1024.0f) {
    if (!std::isfinite(localX) || !std::isfinite(localY)) {
        return 0.0f;
    }
    const float x = std::clamp(localX, 0.0f, 1.0f);
    const float y = std::clamp(localY, 0.0f, 1.0f);
    const float side =
        WeatherFogBorderSideLocal(segmentWidthPixels, shape.borderSidePixels);
    const float top = std::clamp(shape.borderTop, 0.001f, 0.49f);
    const float bottom = std::clamp(shape.borderBottom, 0.001f, 0.49f);
    const float sideAlpha =
        std::clamp(std::min(x / side, (1.0f - x) / side), 0.0f, 1.0f);
    const float topAlpha = std::clamp(y / top, 0.0f, 1.0f);
    const float bottomAlpha = std::clamp((1.0f - y) / bottom, 0.0f, 1.0f);
    return WeatherFogPzBorderCompose(
        sideAlpha, std::min(topAlpha, bottomAlpha));
}

inline float WeatherFogNormalizeAngle(float angleRadians) {
    if (!std::isfinite(angleRadians)) {
        return 0.0f;
    }
    constexpr float kPi = 3.14159265358979323846f;
    return std::remainder(angleRadians, 2.0f * kPi);
}

inline WeatherFogWind WeatherFogWindForAngle(float angleRadians) {
    if (!std::isfinite(angleRadians)) {
        return {};
    }
    constexpr float kPi = 3.14159265358979323846f;
    const float mapped =
        kPi - (WeatherFogNormalizeAngle(angleRadians) - 3.0f * kPi * 0.25f);
    return {std::cos(mapped), std::sin(mapped)};
}

template <typename OutdoorAt>
inline void WeatherFogBuildRowSpans(int minX, int maxX, OutdoorAt&& outdoorAt,
                                    std::vector<WeatherFogRowSpan>& out) {
    out.clear();
    if (maxX < minX) {
        return;
    }
    bool active = false;
    int start = minX;
    for (int x = minX; x <= maxX; ++x) {
        if (outdoorAt(x)) {
            if (!active) {
                active = true;
                start = x;
            }
        } else if (active) {
            out.push_back({start, x - 1});
            active = false;
        }
    }
    if (active) {
        out.push_back({start, maxX});
    }
}

// M37-T36：PZ 按 x+y 行把雾段插入 tile 画家序（ImprovedFog.renderRowsBehind），
// 行键用于在 stage1 绘制项之间按 (z, diag) 前缀刷出雾行。
struct WeatherFogRowKey {
    int z = 0;
    int diag = 0;
};

// 返回从 cursor 起、应先于 (z, diag) 绘制项刷出的雾行前缀末尾。
// PZ renderRowsBehind 只刷“当前格之后/behind”的行：行 R 的雾段在该行内容
// 画完后、下一行内容前提交，因此同层比较用严格小于。rows 必须按
// (z, diag) 升序；越界 cursor 夹紧，不合法顺序原样返回。
inline std::size_t WeatherFogRowsThrough(
    const std::vector<WeatherFogRowKey>& rows, std::size_t cursor, int z,
    int diag) {
    std::size_t end = std::min(cursor, rows.size());
    while (end < rows.size()) {
        const WeatherFogRowKey& row = rows[end];
        const bool flush = row.z < z || (row.z == z && row.diag < diag);
        if (!flush) {
            break;
        }
        ++end;
    }
    return end;
}

inline constexpr float kWeatherFogPzRowHeight = 96.0f;

inline WeatherFogRowScreenRect WeatherFogMakeRowRect(
    int row, int startX, int endX, int z,
    float height = kWeatherFogPzRowHeight) {
    const float halfW = static_cast<float>(core::kTileW) * 0.5f;
    const float halfH = static_cast<float>(core::kTileH) * 0.5f;
    const float rowCenterY =
        static_cast<float>(row) * halfH -
        static_cast<float>(z) * static_cast<float>(core::kFloorPx);
    const float startCenterX =
        static_cast<float>(2 * startX - row) * halfW;
    const int count = std::max(1, endX - startX + 1);
    WeatherFogRowScreenRect rect;
    rect.x = startCenterX - halfW;
    rect.y = rowCenterY - (height - halfH);
    rect.w = static_cast<float>(count) * static_cast<float>(core::kTileW);
    rect.h = height;
    return rect;
}

inline float WeatherFogPzDensity(float fogDensity,
                                 const WeatherFogParams& params) {
    float density = std::clamp(fogDensity, 0.0f, 1.0f);
    density *= std::clamp(params.alphaScale, 0.0f, 1.0f);
    return std::clamp(density, 0.0f, 0.95f);
}

inline std::uint8_t WeatherFogPzColorByte(float value) {
    if (!std::isfinite(value)) {
        return 0;
    }
    return static_cast<std::uint8_t>(
        std::clamp(value, 0.0f, 1.0f) * 255.0f + 0.5f);
}

inline float WeatherFogPzLayerAlpha(int layerZ, bool highQuality) {
    if (layerZ < 0 || layerZ >= 2) {
        return 0.0f;
    }
    return layerZ == 0 ? 1.0f : (highQuality ? 0.5f : 1.0f);
}

inline float WeatherFogPzRowAlpha(float baseAlpha, float rowAlpha,
                                  float layerAlpha) {
    if (!std::isfinite(baseAlpha) || !std::isfinite(rowAlpha) ||
        !std::isfinite(layerAlpha)) {
        return 0.0f;
    }
    const float base = std::clamp(baseAlpha, 0.0f, 1.0f);
    const float row = std::clamp(rowAlpha, 0.0f, 1.0f);
    const float layer = std::clamp(layerAlpha, 0.0f, 1.0f);
    return std::clamp(base * row * layer, 0.0f, 1.0f);
}

inline bool WeatherFogPzLayerVisible(int layerZ, bool playerIndoor) {
    return layerZ >= 0 && layerZ < 2 && !(playerIndoor && layerZ > 0);
}

// PZ renderRowsBehind 把 null/空块视为室外；本项目 z>0 是稀疏层，
// 仍要求格子存在，避免把整张空层误判成户外雾。
inline bool WeatherFogPzSquareCastsFog(bool squareExists, int roomId,
                                       int layerZ) {
    if (layerZ < 0 || layerZ > 1) {
        return false;
    }
    if (layerZ > 0 && !squareExists) {
        return false;
    }
    return roomId < 0;
}

inline float WeatherFogDensity(float fogDensity, bool indoor,
                               const WeatherFogParams& params) {
    float density = WeatherFogPzDensity(fogDensity, params);
    if (indoor) {
        density *= std::clamp(params.indoorScale, 0.0f, 1.0f);
    }
    return std::clamp(density, 0.0f, 0.95f);
}

inline float WeatherFogRowWeight(float normalizedRow, float topHeight,
                                 float bottomHeight) {
    const float t = std::clamp(normalizedRow, 0.0f, 1.0f);
    const float top = std::clamp(topHeight, 0.0f, 0.49f);
    const float bottom = std::clamp(bottomHeight, 0.0f, 0.49f);
    if (top > 0.0001f && t < top) {
        const float phase = t / top;
        return phase * phase * (3.0f - 2.0f * phase);
    }
    if (bottom > 0.0001f && t > 1.0f - bottom) {
        const float phase = (1.0f - t) / bottom;
        return phase * phase * (3.0f - 2.0f * phase);
    }
    return 1.0f;
}

inline float WeatherFogNoise(float row, float layer, float time) {
    const float value =
        0.5f + 0.30f * std::sin(row * 11.7f + layer * 4.13f + time * 0.31f) +
        0.20f * std::sin(row * 23.1f - layer * 2.71f - time * 0.17f);
    return std::clamp(value, 0.0f, 1.0f);
}

inline float WeatherFogBandAlpha(float baseAlpha, float rowWeight, int layer,
                                 float noise,
                                 const WeatherFogParams& params) {
    float alpha = std::clamp(baseAlpha, 0.0f, 1.0f) *
                  std::clamp(rowWeight, 0.0f, 1.0f) *
                  std::clamp(noise, 0.0f, 1.0f);
    if (layer > 0) {
        alpha *= std::clamp(params.secondLayerScale, 0.0f, 1.0f);
    }
    return std::clamp(alpha, 0.0f, 0.95f);
}

inline float WeatherFogDrift(float time, float speed) {
    const float phase = time * std::clamp(speed, 0.0f, 2.0f);
    if (!std::isfinite(phase)) {
        return 0.0f;
    }
    return phase - std::floor(phase);
}

inline std::uint32_t WeatherFogHash(std::uint32_t value) {
    value ^= value >> 16U;
    value *= 0x7feb352dU;
    value ^= value >> 15U;
    value *= 0x846ca68bU;
    value ^= value >> 16U;
    return value;
}

inline float WeatherFogHash01(std::uint32_t value) {
    return static_cast<float>(WeatherFogHash(value) & 0x00ffffffU) /
           16777215.0f;
}

struct WeatherFogUv {
    float x = 0.0f;
    float y = 0.0f;
};

inline WeatherFogUv WeatherFogPzScreenUv(float fragX, float fragY,
                                         float screenW, float screenH,
                                         float zoom, float worldOffsetX,
                                         float worldOffsetY) {
    if (!std::isfinite(fragX) || !std::isfinite(fragY) ||
        !std::isfinite(screenW) || !std::isfinite(screenH) ||
        !std::isfinite(zoom) || !std::isfinite(worldOffsetX) ||
        !std::isfinite(worldOffsetY) || !(screenW > 0.0f) ||
        !(screenH > 0.0f) || !(zoom > 0.0f)) {
        return {};
    }
    const float fcoordX = fragX * zoom / screenW;
    const float fcoordY = 1.0f - fragY * zoom / screenH;
    constexpr float kScaling = 0.0008f;
    constexpr float kScale = 0.25f;
    return {(fcoordX * screenW * kScaling + worldOffsetX * kScaling) *
                kScale,
            (fcoordY * screenH * kScaling + worldOffsetY * kScaling) *
                kScale};
}

inline WeatherFogUv WeatherFogPzCircleCenter(float playerScreenX,
                                             float playerScreenY,
                                             float screenW, float screenH) {
    constexpr float kDefault = 0.5f;
    if (!std::isfinite(playerScreenX) || !std::isfinite(playerScreenY) ||
        !std::isfinite(screenW) || !std::isfinite(screenH) ||
        !(screenW > 0.0f) || !(screenH > 0.0f)) {
        return {kDefault, kDefault};
    }
    return {std::clamp(playerScreenX / screenW, -2.0f, 3.0f),
            std::clamp(playerScreenY / screenH, -2.0f, 3.0f)};
}

inline WeatherFogUv WeatherFogPzWorldOffset(float centerX, float centerY,
                                            float screenW, float screenH,
                                            float zoom) {
    if (!std::isfinite(centerX) || !std::isfinite(centerY) ||
        !std::isfinite(screenW) || !std::isfinite(screenH) ||
        !std::isfinite(zoom) || !(screenW > 0.0f) ||
        !(screenH > 0.0f) || !(zoom > 0.0f)) {
        return {};
    }
    return {(centerX - screenW * 0.5f) * zoom,
            (centerY - screenH * 0.5f) * zoom};
}

inline float WeatherFogPzTickMultiplier(float tickDt) {
    if (!std::isfinite(tickDt)) {
        return 0.8f;
    }
    return std::clamp(tickDt * 60.0f, 0.0f, 4.0f) * 0.8f;
}

inline float WeatherFogPzIntensityStep(float current, float target,
                                       float frameMultiplier,
                                       float step = 0.005f) {
    const float currentValue =
        std::isfinite(current) ? std::clamp(current, 0.0f, 1.0f) : 0.0f;
    if (!std::isfinite(target)) {
        return currentValue;
    }
    const float targetValue = std::clamp(target, 0.0f, 1.0f);
    if (currentValue == targetValue) {
        return targetValue;
    }
    const float stepValue =
        std::isfinite(step) ? std::clamp(step, 0.0f, 1.0f) : 0.005f;
    const float multiplier =
        std::isfinite(frameMultiplier) ? std::max(frameMultiplier, 0.0f) : 0.0f;
    const float delta = stepValue * multiplier;
    if (!(delta > 0.0f)) {
        return currentValue;
    }
    return targetValue > currentValue
               ? std::min(targetValue, currentValue + delta)
               : std::max(targetValue, currentValue - delta);
}

inline WeatherFogUv WeatherFogPzChannelUv(const WeatherFogUv& base,
                                          float windX, float windY,
                                          int channel) {
    if (!std::isfinite(base.x) || !std::isfinite(base.y) ||
        !std::isfinite(windX) || !std::isfinite(windY)) {
        return {};
    }
    const int index = std::clamp(channel, 0, 2);
    const float scaling = index == 0 ? 0.00035f
                                      : (index == 1 ? 0.00070f : 0.00040f);
    const float multiplier = index == 2 ? 3.0f : 1.0f;
    return {(base.x + windX * scaling) * multiplier,
            (base.y + windY * scaling) * multiplier};
}

inline WeatherFogUv WeatherFogPzWindStep(const WeatherFogUv& current,
                                         float angleRadians,
                                         float windIntensity,
                                         float frameMultiplier) {
    if (!std::isfinite(current.x) || !std::isfinite(current.y) ||
        !std::isfinite(angleRadians) || !std::isfinite(windIntensity) ||
        !std::isfinite(frameMultiplier)) {
        return current;
    }
    if (windIntensity <= 0.0f || frameMultiplier <= 0.0f) {
        return current;
    }
    const WeatherFogWind wind = WeatherFogWindForAngle(angleRadians);
    const float step = windIntensity * frameMultiplier;
    return {current.x + wind.x * step, current.y + wind.y * step};
}

inline float WeatherFogPzNoiseCombine(float r, float g, float b) {
    const float value =
        0.5f * std::clamp(r, 0.0f, 1.0f) +
        0.25f * std::clamp(g, 0.0f, 1.0f) +
        0.125f * std::clamp(b, 0.0f, 1.0f);
    return std::clamp(0.5f + 0.5f * (value / 0.875f), 0.0f, 1.0f);
}

inline float WeatherFogPzAlphaCurve(float noise) {
    return std::clamp((noise - 0.5f) / 0.5f, 0.0f, 1.0f);
}

inline float WeatherFogPzRowOffset(int row) {
    static constexpr float kOffsets[30] = {
        0.3f, 0.8f, 0.0f, 0.6f, 0.3f, 0.1f, 0.5f, 0.9f, 0.2f, 0.0f,
        0.7f, 0.1f, 0.4f, 0.2f, 0.5f, 0.3f, 0.8f, 0.4f, 0.9f, 0.5f,
        0.8f, 0.4f, 0.7f, 0.2f, 0.0f, 0.6f, 0.1f, 0.6f, 0.9f, 0.7f};
    int index = row % 30;
    if (index < 0) {
        index += 30;
    }
    return kOffsets[index];
}

inline float WeatherFogPzBorderHeight(float baseHeight, float noise) {
    return std::max(baseHeight * (1.0f - 0.5f * std::clamp(noise, 0.0f, 1.0f)),
                    0.001f);
}

inline std::uint32_t WeatherFogPuffSeed(int index, int layer, int salt = 0) {
    const std::uint32_t indexBits =
        static_cast<std::uint32_t>(std::max(index, 0));
    const std::uint32_t layerBits =
        static_cast<std::uint32_t>(std::max(layer, 0));
    const std::uint32_t saltBits = static_cast<std::uint32_t>(salt);
    return WeatherFogHash(indexBits * 0x9e3779b9U ^
                          layerBits * 0x85ebca6bU ^ saltBits * 0xc2b2ae35U);
}

inline float WeatherFogPuffX(int index, int layer, float time, float speed) {
    const float phase =
        time * std::clamp(speed, 0.0f, 2.0f) * 0.12f;
    const float direction = layer == 0 ? 1.0f : -0.82f;
    float value = WeatherFogHash01(WeatherFogPuffSeed(index, layer, 1)) +
                  phase * direction + static_cast<float>(layer) * 0.37f;
    value -= std::floor(value);
    return value;
}

inline float WeatherFogPuffY(int index, int layer, float time) {
    float value = 0.06f +
                  0.88f *
                      WeatherFogHash01(WeatherFogPuffSeed(index, layer, 2));
    value += 0.035f * std::sin(time * 0.023f +
                               static_cast<float>(index) * 1.31f +
                               static_cast<float>(layer) * 2.7f);
    return std::clamp(value, 0.0f, 1.0f);
}

inline float WeatherFogPuffWidth(int index, int layer) {
    return 0.42f +
           0.40f * WeatherFogHash01(WeatherFogPuffSeed(index, layer, 3));
}

inline float WeatherFogPuffHeight(int index, int layer) {
    return 0.16f +
           0.16f * WeatherFogHash01(WeatherFogPuffSeed(index, layer, 4));
}

inline float WeatherFogNearFade(float distance, float radius,
                                float feather) {
    const float clear = std::clamp(radius, 0.0f, 2.0f);
    const float fade = std::clamp(feather, 0.001f, 2.0f);
    const float d = std::max(distance, 0.0f);
    if (d <= clear) {
        return 0.0f;
    }
    if (d >= clear + fade) {
        return 1.0f;
    }
    const float t = (d - clear) / fade;
    return t * t * (3.0f - 2.0f * t);
}

inline float WeatherFogPuffAlpha(float baseAlpha, int layer,
                                 float rowWeight, float noise,
                                 float nearFade,
                                 const WeatherFogParams& params) {
    float alpha = std::clamp(baseAlpha, 0.0f, 1.0f) *
                  std::clamp(rowWeight, 0.0f, 1.0f) *
                  std::clamp(noise, 0.0f, 1.0f) *
                  std::clamp(nearFade, 0.0f, 1.0f) *
                  std::clamp(params.puffAlphaScale, 0.0f, 2.0f);
    if (layer > 0) {
        alpha *= std::clamp(params.secondLayerScale, 0.0f, 1.0f);
    }
    return std::clamp(alpha, 0.0f, 0.95f);
}

}  // namespace zl::render
