#pragma once

// M39-T12：可选的 2D 角色/载具椭圆阴影（纯几何，不依赖 bgfx）。
// 默认 render.characterShadows=false：关闭时完全不生成阴影 DrawItem。

#include <algorithm>
#include <cstdint>

#include "render/DrawList.h"

namespace zl::render {

struct ShadowRectStyle {
    float widthScale = 0.85f;   // 相对角色精灵宽度
    float heightScale = 0.30f;  // 相对角色精灵高度
    float bottomInset = 0.10f;  // 阴影中心离精灵底边的比例
};

inline SpriteRect CharacterShadowRect(const SpriteRect& actor, const ShadowRectStyle& style) {
    const float w = std::max(1.0f, actor.w * style.widthScale);
    const float h = std::max(1.0f, actor.h * style.heightScale);
    const float centerX = actor.x + actor.w * 0.5f;
    const float bottom = actor.y + actor.h;
    const float centerY = bottom - actor.h * style.bottomInset;
    return {centerX - w * 0.5f, centerY - h * 0.5f, w, h};
}

inline std::uint32_t CharacterShadowColor(float alpha) {
    const auto a = static_cast<std::uint32_t>(
        std::clamp(alpha, 0.0f, 1.0f) * 255.0f + 0.5f);
    return (a << 24) | 0x00000000u;
}

}  // namespace zl::render
