#pragma once

// M37-T7/T8/T9：墙体/窗户可见性、窗向与窗台/窗帘光学近似（纯逻辑）。
// 参考 PZ IsoLightSource 逐格 LosUtil 与 TorchCone 的前向锥形；这里用整数格
// DDA 近似逐格遮挡，墙格截断，窗格按配置衰减后继续。

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <string_view>
#include <vector>

namespace zl::render {

enum class LightCellOccluder : std::uint8_t {
    Clear = 0,
    Window = 1,
    Wall = 2,
    WindowNorth = 3,
    WindowWest = 4,
};

inline bool IsLightWindow(LightCellOccluder cell) {
    return cell == LightCellOccluder::Window ||
           cell == LightCellOccluder::WindowNorth ||
           cell == LightCellOccluder::WindowWest;
}

struct WindowLightAnchor {
    float x = 0.0f;
    float y = 0.0f;
    int z = 0;
    float dirX = 0.0f;
    float dirY = 0.0f;
    bool north = false;
};

inline float WindowLightTransmission(float baseTransmission,
                                     float sillThickness,
                                     float curtainThickness) {
    const float base = std::clamp(baseTransmission, 0.0f, 1.0f);
    const float sill = std::clamp(sillThickness, 0.0f, 0.45f);
    const float curtain = std::clamp(curtainThickness, 0.0f, 1.0f);
    const float sillFactor = 1.0f - 0.35f * sill;
    const float curtainFactor = 1.0f - 0.82f * curtain;
    return std::clamp(base * sillFactor * curtainFactor, 0.0f, 1.0f);
}

inline float WindowLightHalfAngle(float baseHalfAngle, float sillThickness) {
    const float base = std::clamp(baseHalfAngle, 0.05f, 1.55f);
    const float sill = std::clamp(sillThickness, 0.0f, 0.45f);
    return std::max(0.20f, base * (1.0f - 0.45f * sill));
}

inline float WindowLightStartOffset(float sillThickness) {
    const float sill = std::clamp(sillThickness, 0.0f, 0.45f);
    return 0.12f + 0.75f * sill;
}

inline LightCellOccluder LightWindowOccluderForName(std::string_view logical) {
    if (logical.find("window_h") != std::string_view::npos) {
        return LightCellOccluder::WindowNorth;
    }
    if (logical.find("window_v") != std::string_view::npos) {
        return LightCellOccluder::WindowWest;
    }
    return LightCellOccluder::Window;
}

// 以格为单位的光源局部遮挡图；格子 [x,x+1) × [y,y+1)。
// 越界按墙体处理，避免未加载/越界区域漏光。
class LightOccluderGrid {
public:
    void Init(int minX, int minY, int width, int height) {
        m_minX = minX;
        m_minY = minY;
        m_width = std::max(0, width);
        m_height = std::max(0, height);
        m_cells.assign(static_cast<std::size_t>(m_width) *
                           static_cast<std::size_t>(m_height),
                       static_cast<std::uint8_t>(LightCellOccluder::Clear));
    }

    bool Empty() const { return m_width <= 0 || m_height <= 0; }
    int MinX() const { return m_minX; }
    int MinY() const { return m_minY; }
    int Width() const { return m_width; }
    int Height() const { return m_height; }

    LightCellOccluder At(int x, int y) const {
        if (x < m_minX || y < m_minY || x >= m_minX + m_width ||
            y >= m_minY + m_height) {
            return LightCellOccluder::Wall;
        }
        return static_cast<LightCellOccluder>(
            m_cells[static_cast<std::size_t>(y - m_minY) *
                        static_cast<std::size_t>(m_width) +
                    static_cast<std::size_t>(x - m_minX)]);
    }

    void SetCell(int x, int y, LightCellOccluder value) {
        if (x < m_minX || y < m_minY || x >= m_minX + m_width ||
            y >= m_minY + m_height) {
            return;
        }
        m_cells[static_cast<std::size_t>(y - m_minY) *
                    static_cast<std::size_t>(m_width) +
                static_cast<std::size_t>(x - m_minX)] =
            static_cast<std::uint8_t>(value);
    }

private:
    int m_minX = 0;
    int m_minY = 0;
    int m_width = 0;
    int m_height = 0;
    std::vector<std::uint8_t> m_cells;
};

// 一次射线的结果：distance 是光线在世界格坐标中前进的距离；
// transmission 是穿过 n 个窗格后的剩余强度。
struct LightRayHit {
    float distance = 0.0f;
    float transmission = 1.0f;
};

inline LightRayHit CastLightRay(const LightOccluderGrid* grid, float originX,
                                float originY, float dirX, float dirY,
                                float maxDistance, float windowTransmission) {
    if (!(maxDistance > 0.0f) || !std::isfinite(maxDistance)) {
        return {};
    }
    const float length = std::sqrt(dirX * dirX + dirY * dirY);
    if (!(length > 0.0001f) || !std::isfinite(length)) {
        return {};
    }
    dirX /= length;
    dirY /= length;
    const float transmissionScale = std::clamp(windowTransmission, 0.0f, 1.0f);
    if (grid == nullptr || grid->Empty()) {
        return {maxDistance, 1.0f};
    }

    int cellX = static_cast<int>(std::floor(originX));
    int cellY = static_cast<int>(std::floor(originY));
    float transmission = 1.0f;
    const LightCellOccluder start = grid->At(cellX, cellY);
    if (start == LightCellOccluder::Wall) {
        return {0.0f, 1.0f};
    }
    if (start == LightCellOccluder::WindowNorth) {
        if (std::abs(dirY) < std::abs(dirX)) {
            return {0.0f, 1.0f};
        }
        transmission *= transmissionScale;
    } else if (start == LightCellOccluder::WindowWest) {
        if (std::abs(dirX) < std::abs(dirY)) {
            return {0.0f, 1.0f};
        }
        transmission *= transmissionScale;
    } else if (start == LightCellOccluder::Window) {
        transmission *= transmissionScale;
    }

    const int stepX = dirX > 0.0f ? 1 : (dirX < 0.0f ? -1 : 0);
    const int stepY = dirY > 0.0f ? 1 : (dirY < 0.0f ? -1 : 0);
    constexpr float kInf = std::numeric_limits<float>::infinity();
    const float deltaX = stepX != 0 ? std::abs(1.0f / dirX) : kInf;
    const float deltaY = stepY != 0 ? std::abs(1.0f / dirY) : kInf;
    float nextX = kInf;
    float nextY = kInf;
    if (stepX > 0) {
        nextX = (static_cast<float>(cellX + 1) - originX) / dirX;
    } else if (stepX < 0) {
        nextX = (static_cast<float>(cellX) - originX) / dirX;
    }
    if (stepY > 0) {
        nextY = (static_cast<float>(cellY + 1) - originY) / dirY;
    } else if (stepY < 0) {
        nextY = (static_cast<float>(cellY) - originY) / dirY;
    }

    const int maxSteps =
        static_cast<int>(std::ceil(maxDistance * 2.0f)) + 8;
    float entered = 0.0f;
    for (int step = 0; step < maxSteps; ++step) {
        float next = std::min(nextX, nextY);
        if (!(next < maxDistance) || !std::isfinite(next)) {
            break;
        }
        const bool enteredThroughVerticalEdge = nextX <= nextY;
        if (enteredThroughVerticalEdge) {
            cellX += stepX;
            nextX += deltaX;
        } else {
            cellY += stepY;
            nextY += deltaY;
        }
        entered = next;
        const LightCellOccluder cell = grid->At(cellX, cellY);
        if (cell == LightCellOccluder::Wall) {
            return {entered, transmission};
        }
        if (cell == LightCellOccluder::WindowNorth) {
            if (enteredThroughVerticalEdge) {
                return {entered, transmission};
            }
            transmission *= transmissionScale;
        } else if (cell == LightCellOccluder::WindowWest) {
            if (!enteredThroughVerticalEdge) {
                return {entered, transmission};
            }
            transmission *= transmissionScale;
        } else if (cell == LightCellOccluder::Window) {
            transmission *= transmissionScale;
        }
    }
    return {maxDistance, transmission};
}

struct LightVisibilityPoint {
    float x = 0.0f;
    float y = 0.0f;
    float transmission = 1.0f;
    float edgeWeight = 1.0f;
};

inline std::vector<LightVisibilityPoint> BuildRadialLightVisibility(
    float originX, float originY, float radius, int rayCount,
    const LightOccluderGrid* grid, float windowTransmission) {
    std::vector<LightVisibilityPoint> points;
    if (!(radius > 0.0f) || !std::isfinite(radius)) {
        return points;
    }
    const int count = std::clamp(rayCount, 8, 128);
    points.reserve(static_cast<std::size_t>(count));
    constexpr float kTwoPi = 6.28318530717958647692f;
    for (int i = 0; i < count; ++i) {
        const float angle =
            kTwoPi * static_cast<float>(i) / static_cast<float>(count);
        const float dirX = std::cos(angle);
        const float dirY = std::sin(angle);
        const LightRayHit hit = CastLightRay(
            grid, originX, originY, dirX, dirY, radius, windowTransmission);
        points.push_back({originX + dirX * hit.distance,
                          originY + dirY * hit.distance, hit.transmission,
                          1.0f});
    }
    return points;
}

inline std::vector<LightVisibilityPoint> BuildConeLightVisibility(
    float originX, float originY, float radius, float dirX, float dirY,
    float halfAngle, int rayCount, const LightOccluderGrid* grid,
    float windowTransmission) {
    std::vector<LightVisibilityPoint> points;
    if (!(radius > 0.0f) || !std::isfinite(radius)) {
        return points;
    }
    const float length = std::sqrt(dirX * dirX + dirY * dirY);
    if (!(length > 0.0001f) || !std::isfinite(length)) {
        dirX = 0.0f;
        dirY = 1.0f;
    } else {
        dirX /= length;
        dirY /= length;
    }
    const float half = std::clamp(halfAngle, 0.02f, 1.5f);
    const int count = std::clamp(rayCount, 3, 128);
    points.reserve(static_cast<std::size_t>(count));
    constexpr float kPi = 3.14159265358979323846f;
    const float centerAngle = std::atan2(dirY, dirX);
    for (int i = 0; i < count; ++i) {
        const float t =
            static_cast<float>(i) / static_cast<float>(count - 1);
        const float angle = centerAngle - half + 2.0f * half * t;
        const float rayX = std::cos(angle);
        const float rayY = std::sin(angle);
        const LightRayHit hit = CastLightRay(
            grid, originX, originY, rayX, rayY, radius, windowTransmission);
        const float edgeWeight = 0.18f + 0.82f * std::sin(kPi * t);
        points.push_back({originX + rayX * hit.distance,
                          originY + rayY * hit.distance, hit.transmission,
                          edgeWeight});
    }
    return points;
}

}  // namespace zl::render
