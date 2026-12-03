#pragma once

// M39-T1：逐格/逐顶点光照数据与传播（纯逻辑，不依赖 world/ECS/渲染后端）。
// 参考 PZ IsoGridSquare 的 lightverts/lightInfo 与 IsoLightSource 的逐格 LosUtil；
// 角点顺序、颜色空间、衰减曲线均为本项目自定，不复制 PZ 常量或命名。
//
// 角点顺序与 SpriteBatch::DrawQuadGradient 一致：
//   0 = NW (gx,   gy  )
//   1 = NE (gx+1, gy  )
//   2 = SW (gx,   gy+1)
//   3 = SE (gx+1, gy+1)
// 每次求值返回的是“乘到精灵顶点上的光照系数”，环境项与各光源贡献相加后饱和到 [0,1]。

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <vector>

#include "render/LightOcclusion.h"
#include "render/Lighting.h"

namespace zl::render {

struct CellLightColor {
    float r = 1.0f;
    float g = 1.0f;
    float b = 1.0f;
};

// 与 SpriteBatch::PackColor 的字节序一致：R 在低字节，G/B 依次，A 忽略。
inline CellLightColor LightColorFromPacked(std::uint32_t color) {
    return {static_cast<float>(color & 0xFFu) / 255.0f,
            static_cast<float>((color >> 8U) & 0xFFu) / 255.0f,
            static_cast<float>((color >> 16U) & 0xFFu) / 255.0f};
}

inline float CellLightLuminance(const CellLightColor& color) {
    return 0.2126f * color.r + 0.7152f * color.g + 0.0722f * color.b;
}

inline CellLightColor SaturateLight(const CellLightColor& color) {
    return {std::clamp(color.r, 0.0f, 1.0f), std::clamp(color.g, 0.0f, 1.0f),
            std::clamp(color.b, 0.0f, 1.0f)};
}

// 打包为 SpriteBatch 顶点色（字节序 R,G,B,A）。alpha 用于保留楼层淡出/透明度。
inline std::uint32_t CellLightPackColor(const CellLightColor& color,
                                        std::uint32_t alpha = 255) {
    const auto quantize = [](float value) {
        return static_cast<std::uint32_t>(std::clamp(value, 0.0f, 1.0f) * 255.0f +
                                          0.5f);
    };
    return quantize(color.r) | (quantize(color.g) << 8U) |
           (quantize(color.b) << 16U) | ((alpha & 0xFFu) << 24U);
}

// 世界空间光源。z 与目标格不一致时不参与（对齐当前 LightReachesFloor 的逐层语义）。
struct CellLightSource {
    float x = 0.0f;
    float y = 0.0f;
    int z = 0;
    float radius = 0.0f;
    float intensity = 0.0f;
    float r = 1.0f;
    float g = 1.0f;
    float b = 1.0f;
    bool cone = false;
    float dirX = 0.0f;
    float dirY = 1.0f;
    float halfAngle = 0.48f;
};

struct CellLightSample {
    std::array<CellLightColor, 4> corner{};
    CellLightColor ambient{};
    bool seen = true;
    bool couldSee = true;
};

// M39-T2：把格四角光照映射到 DrawQuadGradient 的矩形四角（TL/TR/BL/BR）。
// 菱形贴图的四个尖端是 上=NW、右=NE、下=SE、左=SW；矩形四角位于尖端之间。
// 取 TL=TR=NW、BL=2*SW-NW、BR=2*NE-NW，可让四个尖端的双线性插值正好落在
// 对应格角（线性光场下底端也精确等于 SE），同时四角可安全饱和。
inline std::array<std::uint32_t, 4> CellLightQuadColors(
    const CellLightSample& sample, std::uint32_t alpha = 255) {
    const CellLightColor& nw = sample.corner[0];
    const CellLightColor& ne = sample.corner[1];
    const CellLightColor& sw = sample.corner[2];
    const CellLightColor topLeft = nw;
    const CellLightColor topRight = nw;
    const CellLightColor bottomLeft{2.0f * sw.r - nw.r, 2.0f * sw.g - nw.g,
                                    2.0f * sw.b - nw.b};
    const CellLightColor bottomRight{2.0f * ne.r - nw.r, 2.0f * ne.g - nw.g,
                                     2.0f * ne.b - nw.b};
    return {CellLightPackColor(topLeft, alpha),
            CellLightPackColor(topRight, alpha),
            CellLightPackColor(SaturateLight(bottomLeft), alpha),
            CellLightPackColor(SaturateLight(bottomRight), alpha)};
}

// 对象/实体用的单色光照：四角平均，作为该格 lightInfo 的近似。
inline CellLightColor CellLightAverage(const CellLightSample& sample) {
    CellLightColor out{0.0f, 0.0f, 0.0f};
    for (const CellLightColor& corner : sample.corner) {
        out.r += corner.r;
        out.g += corner.g;
        out.b += corner.b;
    }
    out.r *= 0.25f;
    out.g *= 0.25f;
    out.b *= 0.25f;
    return SaturateLight(out);
}

// 乘到已有顶点色上（保留 alpha），用于对象/实体单色光照。
inline std::uint32_t CellLightMultiply(std::uint32_t color,
                                       const CellLightColor& light) {
    const std::uint32_t alpha = color >> 24U;
    const std::uint32_t r = static_cast<std::uint32_t>(
        static_cast<float>(color & 0xFFu) * std::clamp(light.r, 0.0f, 1.0f));
    const std::uint32_t g = static_cast<std::uint32_t>(
        static_cast<float>((color >> 8U) & 0xFFu) * std::clamp(light.g, 0.0f, 1.0f));
    const std::uint32_t b = static_cast<std::uint32_t>(
        static_cast<float>((color >> 16U) & 0xFFu) *
        std::clamp(light.b, 0.0f, 1.0f));
    return (alpha << 24U) | (r & 0xFFu) | ((g & 0xFFu) << 8U) |
           ((b & 0xFFu) << 16U);
}

// M39-T3：墙四角色。PZ 北墙取 0/1 两角、西墙取 0/3 两角（IsoGridSquare
// DoWallLightingN/W）；这里映射为：北墙 左=NW/右=NE，西墙 左=SW/右=NW，
// 墙顶与墙脚同色（本项目的格光只有平面数据，没有 PZ 的竖向 lightverts）。
inline std::array<std::uint32_t, 4> CellLightWallQuadColors(
    const CellLightSample& sample, std::uint32_t alpha, bool north) {
    const CellLightColor& left = north ? sample.corner[0] : sample.corner[2];
    const CellLightColor& right = north ? sample.corner[1] : sample.corner[0];
    return {CellLightPackColor(left, alpha), CellLightPackColor(right, alpha),
            CellLightPackColor(left, alpha), CellLightPackColor(right, alpha)};
}

inline void CellCornerOffset(int corner, float* ox, float* oy) {
    switch (corner) {
        case 0:  // NW
            *ox = 0.0f;
            *oy = 0.0f;
            break;
        case 1:  // NE
            *ox = 1.0f;
            *oy = 0.0f;
            break;
        case 2:  // SW
            *ox = 0.0f;
            *oy = 1.0f;
            break;
        default:  // SE
            *ox = 1.0f;
            *oy = 1.0f;
            break;
    }
}

// 锥形光的边缘权重：半角外为 0，半角内 60% 区域为 1，其余平滑过渡。
inline float CellLightConeFactor(const CellLightSource& source, float px, float py) {
    if (!source.cone) {
        return 1.0f;
    }
    const float dirLength =
        std::sqrt(source.dirX * source.dirX + source.dirY * source.dirY);
    if (!(dirLength > 0.0001f) || !std::isfinite(dirLength)) {
        return 1.0f;
    }
    const float dx = px - source.x;
    const float dy = py - source.y;
    const float distance = std::sqrt(dx * dx + dy * dy);
    if (distance <= 0.0001f) {
        return 1.0f;
    }
    const float dot = (dx * (source.dirX / dirLength) +
                       dy * (source.dirY / dirLength)) /
                      distance;
    const float angle = std::acos(std::clamp(dot, -1.0f, 1.0f));
    const float half = std::clamp(source.halfAngle, 0.02f, 1.55f);
    if (angle >= half) {
        return 0.0f;
    }
    return 1.0f - SmoothStep01((angle - half * 0.6f) / (half * 0.4f));
}

// 单点光照：环境项 + 最多 maxLights 个光源的衰减/锥形/遮挡贡献。
inline CellLightColor EvalCellLightAtPoint(
    const CellLightSource* sources, std::size_t count, float px, float py, int z,
    float ambient, const LightOccluderGrid* grid, float windowTransmission,
    std::size_t maxLights) {
    CellLightColor out{std::clamp(ambient, 0.0f, 1.0f),
                       std::clamp(ambient, 0.0f, 1.0f),
                       std::clamp(ambient, 0.0f, 1.0f)};
    if (sources == nullptr) {
        return out;
    }
    const std::size_t limit = std::min(count, maxLights);
    for (std::size_t i = 0; i < limit; ++i) {
        const CellLightSource& source = sources[i];
        if (source.z != z || !(source.radius > 0.0f) ||
            !(source.intensity > 0.0f) || !std::isfinite(source.x) ||
            !std::isfinite(source.y) || !std::isfinite(source.radius) ||
            !std::isfinite(source.intensity)) {
            continue;
        }
        const float dx = px - source.x;
        const float dy = py - source.y;
        const float distance = std::sqrt(dx * dx + dy * dy);
        if (distance >= source.radius) {
            continue;
        }
        const float cone = CellLightConeFactor(source, px, py);
        if (!(cone > 0.0f)) {
            continue;
        }
        float transmission = 1.0f;
        if (grid != nullptr && distance > 0.0001f) {
            const LightRayHit hit =
                CastLightRay(grid, source.x, source.y, dx, dy,
                             distance + 0.001f, windowTransmission);
            if (hit.distance + 0.001f < distance) {
                continue;
            }
            transmission = hit.transmission;
        }
        const float contribution = source.intensity *
                                   LightFalloff(distance, source.radius) * cone *
                                   transmission;
        if (!(contribution > 0.0f)) {
            continue;
        }
        out.r += source.r * contribution;
        out.g += source.g * contribution;
        out.b += source.b * contribution;
    }
    return SaturateLight(out);
}

// 逐格光照：每格只对格心做一次遮挡射线，四角共用透射率，再按角点距离/锥形插值。
// 这是性能与精度的折中；边缘更精细的逐角遮挡留到 T2/T3 再评估。
inline CellLightSample BuildCellLight(
    int gx, int gy, int z, float ambient, const CellLightSource* sources,
    std::size_t count, const LightOccluderGrid* grid, float windowTransmission,
    std::size_t maxLights, bool seen = true, bool couldSee = true) {
    CellLightSample sample;
    const float base = std::clamp(ambient, 0.0f, 1.0f);
    sample.ambient = {base, base, base};
    sample.corner.fill(CellLightColor{base, base, base});
    sample.seen = seen;
    sample.couldSee = couldSee;
    if (sources == nullptr) {
        return sample;
    }
    const float centerX = static_cast<float>(gx) + 0.5f;
    const float centerY = static_cast<float>(gy) + 0.5f;
    const std::size_t limit = std::min(count, maxLights);
    for (std::size_t i = 0; i < limit; ++i) {
        const CellLightSource& source = sources[i];
        if (source.z != z || !(source.radius > 0.0f) ||
            !(source.intensity > 0.0f) || !std::isfinite(source.x) ||
            !std::isfinite(source.y) || !std::isfinite(source.radius) ||
            !std::isfinite(source.intensity)) {
            continue;
        }
        const float centerDx = centerX - source.x;
        const float centerDy = centerY - source.y;
        const float centerDistance =
            std::sqrt(centerDx * centerDx + centerDy * centerDy);
        if (centerDistance >= source.radius) {
            continue;
        }
        float transmission = 1.0f;
        if (grid != nullptr && centerDistance > 0.0001f) {
            const LightRayHit hit =
                CastLightRay(grid, source.x, source.y, centerDx, centerDy,
                             centerDistance + 0.001f, windowTransmission);
            if (hit.distance + 0.001f < centerDistance) {
                continue;
            }
            transmission = hit.transmission;
        }
        if (!(transmission > 0.0f)) {
            continue;
        }
        for (int corner = 0; corner < 4; ++corner) {
            float ox = 0.0f;
            float oy = 0.0f;
            CellCornerOffset(corner, &ox, &oy);
            const float px = static_cast<float>(gx) + ox;
            const float py = static_cast<float>(gy) + oy;
            const float dx = px - source.x;
            const float dy = py - source.y;
            const float distance = std::sqrt(dx * dx + dy * dy);
            if (distance >= source.radius) {
                continue;
            }
            const float cone = CellLightConeFactor(source, px, py);
            if (!(cone > 0.0f)) {
                continue;
            }
            const float contribution = source.intensity *
                                       LightFalloff(distance, source.radius) *
                                       cone * transmission;
            if (!(contribution > 0.0f)) {
                continue;
            }
            CellLightColor& color = sample.corner[static_cast<std::size_t>(corner)];
            color.r += source.r * contribution;
            color.g += source.g * contribution;
            color.b += source.b * contribution;
        }
    }
    for (CellLightColor& color : sample.corner) {
        color = SaturateLight(color);
    }
    return sample;
}

// 可见格稀疏表；越界访问返回 nullptr，调用方自行决定回退（当前层/环境光）。
class CellLightLayer {
public:
    void Init(int minX, int minY, int width, int height) {
        m_minX = minX;
        m_minY = minY;
        m_width = std::max(0, width);
        m_height = std::max(0, height);
        m_cells.assign(static_cast<std::size_t>(m_width) *
                           static_cast<std::size_t>(m_height),
                       CellLightSample{});
        for (CellLightSample& cell : m_cells) {
            cell.ambient = {1.0f, 1.0f, 1.0f};
            cell.corner.fill(CellLightColor{1.0f, 1.0f, 1.0f});
        }
    }

    bool Empty() const { return m_width <= 0 || m_height <= 0; }
    int MinX() const { return m_minX; }
    int MinY() const { return m_minY; }
    int Width() const { return m_width; }
    int Height() const { return m_height; }
    std::size_t Size() const { return m_cells.size(); }

    bool Contains(int gx, int gy) const {
        return gx >= m_minX && gy >= m_minY && gx < m_minX + m_width &&
               gy < m_minY + m_height;
    }

    CellLightSample* At(int gx, int gy) {
        if (!Contains(gx, gy)) {
            return nullptr;
        }
        return &m_cells[static_cast<std::size_t>(gy - m_minY) *
                            static_cast<std::size_t>(m_width) +
                        static_cast<std::size_t>(gx - m_minX)];
    }

    const CellLightSample* At(int gx, int gy) const {
        if (!Contains(gx, gy)) {
            return nullptr;
        }
        return &m_cells[static_cast<std::size_t>(gy - m_minY) *
                            static_cast<std::size_t>(m_width) +
                        static_cast<std::size_t>(gx - m_minX)];
    }

private:
    int m_minX = 0;
    int m_minY = 0;
    int m_width = 0;
    int m_height = 0;
    std::vector<CellLightSample> m_cells;
};

}  // namespace zl::render
