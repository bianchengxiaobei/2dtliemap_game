#pragma once

// M37-T1/T2/T5：光照/暗度、局部光预算与耗时统计纯逻辑（不依赖 world/ECS/渲染后端）。
// 参考 PZ 的昼夜与室内外明暗行为，曲线、颜色和阈值均为本项目自定。

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <string_view>

namespace zl::render {

// M39-T4：光照绘制模式。overlay=旧整屏暗度+光斑（M38 基线）；
// vertex=逐格/逐顶点光照（M39-T1/T2/T3）。旧配置 render.vertexLighting 仍作为回退别名。
enum class LightingMode : std::uint8_t {
    Overlay = 0,
    Vertex = 1,
};

inline LightingMode LightingModeFromString(std::string_view mode,
                                           bool legacyVertexLighting) {
    if (mode == "vertex") {
        return LightingMode::Vertex;
    }
    if (mode == "overlay") {
        return LightingMode::Overlay;
    }
    return legacyVertexLighting ? LightingMode::Vertex : LightingMode::Overlay;
}

inline const char* LightingModeName(LightingMode mode) {
    return mode == LightingMode::Vertex ? "vertex" : "overlay";
}

inline constexpr std::size_t kMaxLightingCandidates = 32;
inline constexpr std::size_t kMaxLightingDraws = 24;

inline std::size_t LightingCandidateLimit(std::size_t configured, bool glowsEnabled) {
    if (!glowsEnabled) {
        return 0;
    }
    return std::min(configured, kMaxLightingCandidates);
}

inline std::size_t LightingDrawBudget(std::size_t candidates) {
    return std::min(candidates, kMaxLightingDraws);
}

inline float SmoothStep01(float t) {
    t = std::clamp(t, 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

// 0=白天，1=深夜。05:00–07:00 天亮，17:00–20:00 入夜。
inline float NightStrength(int hour, int minute) {
    const float t = static_cast<float>(std::clamp(hour, 0, 23)) +
                    static_cast<float>(std::clamp(minute, 0, 59)) / 60.0f;
    if (t < 5.0f) {
        return 1.0f;
    }
    if (t < 7.0f) {
        return 1.0f - SmoothStep01((t - 5.0f) / 2.0f);
    }
    if (t < 17.0f) {
        return 0.0f;
    }
    if (t < 20.0f) {
        return SmoothStep01((t - 17.0f) / 3.0f);
    }
    return 1.0f;
}

// 最终环境暗度 alpha：室外只受夜晚影响；室内白天也有轻微暗度。
inline bool IndoorAmbientAt(int roomId, int floorZ) {
    return floorZ < 0 || roomId >= 0;
}

inline float AmbientDarkness(float nightStrength, bool indoor, float outdoorNightAlpha,
                             float indoorNightAlpha, float indoorDayAlpha) {
    const float night = std::clamp(nightStrength, 0.0f, 1.0f);
    const float outdoor = std::clamp(outdoorNightAlpha, 0.0f, 1.0f);
    if (!indoor) {
        return night * outdoor;
    }
    const float indoorNight = std::clamp(indoorNightAlpha, 0.0f, 1.0f);
    const float indoorDay = std::clamp(indoorDayAlpha, 0.0f, 1.0f);
    return std::max(night * indoorNight, indoorDay);
}

// 局部光源软边：distance/radius 内二次衰减，半径外为 0。
inline float LightFalloff(float distance, float radius) {
    if (!(radius > 0.0f) || distance >= radius) {
        return 0.0f;
    }
    if (distance <= 0.0f) {
        return 1.0f;
    }
    const float edge = 1.0f - distance / radius;
    return edge * edge;
}

class LightingPerfWindow {
public:
    static constexpr std::size_t kCapacity = 600;

    void Add(double milliseconds) {
        if (!std::isfinite(milliseconds) || milliseconds < 0.0) {
            return;
        }
        m_samples[m_next] = milliseconds;
        m_next = (m_next + 1) % kCapacity;
        if (m_count < kCapacity) {
            ++m_count;
        }
    }

    void Reset() {
        m_count = 0;
        m_next = 0;
    }

    bool Empty() const { return m_count == 0; }
    std::size_t Size() const { return m_count; }

    double Percentile(double percentile) const {
        if (m_count == 0) {
            return 0.0;
        }
        std::array<double, kCapacity> sorted{};
        std::copy_n(m_samples.begin(), m_count, sorted.begin());
        std::sort(sorted.begin(), sorted.begin() + m_count);
        if (percentile <= 0.0) {
            return sorted[0];
        }
        const double clamped = std::clamp(percentile, 0.0, 1.0);
        const std::size_t index = static_cast<std::size_t>(
            std::ceil(clamped * static_cast<double>(m_count)) - 1.0);
        return sorted[std::min(index, m_count - 1)];
    }

    double Max() const {
        double value = 0.0;
        for (std::size_t i = 0; i < m_count; ++i) {
            value = std::max(value, m_samples[i]);
        }
        return value;
    }

    double Average() const {
        if (m_count == 0) {
            return 0.0;
        }
        double total = 0.0;
        for (std::size_t i = 0; i < m_count; ++i) {
            total += m_samples[i];
        }
        return total / static_cast<double>(m_count);
    }

private:
    std::array<double, kCapacity> m_samples{};
    std::size_t m_count = 0;
    std::size_t m_next = 0;
};

}  // namespace zl::render
