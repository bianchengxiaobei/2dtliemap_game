#pragma once

#include <algorithm>
#include <cmath>

namespace zl::render {

struct WeatherFogCircleProfile {
    float alphaFloor = 0.10f;
    float radius = 2.50f;
};

struct WeatherFogQualityProfile {
    WeatherFogCircleProfile circle;
    float borderTop = 0.38f;
    float borderBottom = 0.24f;
    float secondLayerScale = 0.5f;
    int rowStep = 1;
};

inline WeatherFogCircleProfile WeatherFogCircleProfileFor(
    bool highQuality, bool indoor, float configuredAlpha,
    float configuredRadius, bool inVehicle = false,
    bool thunderStorm = false) {
    const float alpha = std::clamp(
        std::isfinite(configuredAlpha) ? configuredAlpha : 0.10f, 0.0f, 1.0f);
    const float radius = std::clamp(
        std::isfinite(configuredRadius) ? configuredRadius : 2.50f, 0.10f,
        8.0f);
    if (inVehicle) {
        return {0.0f, highQuality ? 2.0f : 2.6f};
    }
    if (indoor) {
        return {0.0f, std::min(radius, highQuality ? 1.25f : 1.50f)};
    }
    float outdoorRadius = highQuality ? radius : std::max(radius, 3.0f);
    if (thunderStorm) {
        outdoorRadius *= 0.6f;
    }
    return {highQuality ? alpha : std::max(alpha, 0.16f), outdoorRadius};
}

inline WeatherFogQualityProfile WeatherFogQualityProfileFor(
    bool highQuality, bool indoor, float configuredAlpha,
    float configuredRadius, float configuredBorderTop,
    float configuredBorderBottom, int configuredRowStep,
    bool inVehicle = false, bool thunderStorm = false) {
    const float top = std::clamp(
        std::isfinite(configuredBorderTop) ? configuredBorderTop : 0.38f,
        0.01f, 0.49f);
    const float bottom = std::clamp(
        std::isfinite(configuredBorderBottom) ? configuredBorderBottom : 0.24f,
        0.01f, 0.49f);
    const int step = std::max(1, configuredRowStep);
    WeatherFogQualityProfile profile;
    profile.circle =
        WeatherFogCircleProfileFor(highQuality, indoor, configuredAlpha,
                                   configuredRadius, inVehicle, thunderStorm);
    if (highQuality) {
        profile.borderTop = top;
        profile.borderBottom = bottom;
        profile.secondLayerScale = 0.5f;
        profile.rowStep = step;
    } else {
        profile.borderTop = 0.32f;
        profile.borderBottom = 0.32f;
        profile.secondLayerScale = 1.0f;
        profile.rowStep = std::max(2, step);
    }
    return profile;
}

}  // namespace zl::render
