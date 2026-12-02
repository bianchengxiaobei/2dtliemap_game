#pragma once

// M37-T4：黑暗与局部光源对僵尸视觉的影响（纯逻辑，不依赖 ECS/世界/渲染资源）。
// 行为参考 PZ 的“目标格亮度 vs 环境亮度、手持光源提高暴露”思路，
// 但采用本项目独立的曲线、配置项和数值，不复制原实现常量。

#include <algorithm>
#include <cmath>

#include "render/Lighting.h"

namespace zl::game {

struct LightPerceptionConfig {
    float outdoorNightSightScale = 0.60f;  // 室外深夜视距倍率
    float indoorNightSightScale = 0.52f;   // 室内深夜视距倍率
    float lightExposureBonus = 0.55f;      // 满暴露时对夜间视距的回升比例
    float handheldExposure = 0.90f;        // 手持光源满强度暴露
    float fireExposure = 0.85f;            // 明火满强度暴露
    float floodlightExposure = 0.70f;      // 泛光灯满强度暴露
    float vehicleExposure = 0.60f;         // 车灯满强度暴露
    float vehicleLightRadius = 5.0f;       // 车灯游戏性照明半径（格）
};

inline LightPerceptionConfig SanitizeLightPerceptionConfig(LightPerceptionConfig config) {
    const auto finite = [](float value, float fallback) {
        return std::isfinite(value) ? value : fallback;
    };
    config.outdoorNightSightScale = std::clamp(
        finite(config.outdoorNightSightScale, 0.60f), 0.20f, 1.0f);
    config.indoorNightSightScale = std::clamp(
        finite(config.indoorNightSightScale, 0.52f), 0.20f, 1.0f);
    config.lightExposureBonus = std::clamp(
        finite(config.lightExposureBonus, 0.55f), 0.0f, 1.5f);
    config.handheldExposure = std::clamp(
        finite(config.handheldExposure, 0.90f), 0.0f, 1.5f);
    config.fireExposure = std::clamp(
        finite(config.fireExposure, 0.85f), 0.0f, 1.5f);
    config.floodlightExposure = std::clamp(
        finite(config.floodlightExposure, 0.70f), 0.0f, 1.5f);
    config.vehicleExposure = std::clamp(
        finite(config.vehicleExposure, 0.60f), 0.0f, 1.5f);
    config.vehicleLightRadius = std::clamp(
        finite(config.vehicleLightRadius, 5.0f), 1.0f, 12.0f);
    return config;
}

// 纯时段黑暗倍率：白天 1，深夜按室内/室外分别压低。
inline float NightSightScale(float nightStrength, bool indoor,
                             const LightPerceptionConfig& config) {
    const float night = std::clamp(std::isfinite(nightStrength) ? nightStrength : 0.0f,
                                   0.0f, 1.0f);
    const float nightScale = indoor ? config.indoorNightSightScale
                                   : config.outdoorNightSightScale;
    return 1.0f - night * (1.0f - nightScale);
}

// 目标最终视觉倍率：黑暗压低视距，局部光源按暴露把视距拉回；白天封顶 1。
inline float LightSightScale(float nightStrength, bool indoor, float exposure,
                             const LightPerceptionConfig& config) {
    const float base = NightSightScale(nightStrength, indoor, config);
    const float lit = std::clamp(std::isfinite(exposure) ? exposure : 0.0f, 0.0f, 1.0f);
    const float bonus = config.lightExposureBonus * lit;
    return std::clamp(base * (1.0f + bonus), 0.15f, 1.0f);
}

// 单光源在目标点的暴露：同层才生效，按半径二次软边衰减。
inline float LightIntensityAt(float px, float py, int pz, float lx, float ly, int lz,
                              float radius, float intensity) {
    if (pz != lz || !(radius > 0.0f) || !(intensity > 0.0f) ||
        !std::isfinite(px) || !std::isfinite(py) || !std::isfinite(lx) ||
        !std::isfinite(ly) || !std::isfinite(radius) || !std::isfinite(intensity)) {
        return 0.0f;
    }
    const float dx = px - lx;
    const float dy = py - ly;
    const float distance = std::sqrt(dx * dx + dy * dy);
    return intensity * render::LightFalloff(distance, radius);
}

}  // namespace zl::game
