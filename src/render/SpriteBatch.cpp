#include "render/SpriteBatch.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>
#include <vector>

#include "core/Log.h"
#include "render/WeatherFogNoise.h"
#include "render/shaders_generated/fs_fog.bin.h"
#include "render/shaders_generated/fs_fog.glsl.bin.h"
#include "render/shaders_generated/fs_sprite.bin.h"
#include "render/shaders_generated/fs_sprite.glsl.bin.h"
#include "render/shaders_generated/vs_fog.bin.h"
#include "render/shaders_generated/vs_fog.glsl.bin.h"
#include "render/shaders_generated/vs_sprite.bin.h"
#include "render/shaders_generated/vs_sprite.glsl.bin.h"

namespace zl::render {
namespace {

bgfx::ShaderHandle CreateShaderForBackend(const uint8_t* dx11Data, size_t dx11Size,
                                          const uint8_t* glslData, size_t glslSize,
                                          const char* what) {
    switch (bgfx::getRendererType()) {
        case bgfx::RendererType::Direct3D11:
            return bgfx::createShader(bgfx::copy(dx11Data, static_cast<uint32_t>(dx11Size)));
        case bgfx::RendererType::OpenGL:
            return bgfx::createShader(bgfx::copy(glslData, static_cast<uint32_t>(glslSize)));
        default:
            ZL_ERROR("render", "{} 着色器不支持当前后端: {}", what,
                     bgfx::getRendererName(bgfx::getRendererType()));
            return BGFX_INVALID_HANDLE;
    }
}

}  // namespace

bool SpriteBatch::Init() {
    const bgfx::ShaderHandle vs =
        CreateShaderForBackend(_vs_sprite_dx11, sizeof(_vs_sprite_dx11), _vs_sprite_glsl,
                               sizeof(_vs_sprite_glsl), "vs_sprite");
    const bgfx::ShaderHandle fs =
        CreateShaderForBackend(_fs_sprite_dx11, sizeof(_fs_sprite_dx11), _fs_sprite_glsl,
                               sizeof(_fs_sprite_glsl), "fs_sprite");
    if (!bgfx::isValid(vs) || !bgfx::isValid(fs)) {
        return false;
    }
    m_program = bgfx::createProgram(vs, fs, true);
    if (!bgfx::isValid(m_program)) {
        ZL_ERROR("render", "sprite 着色器程序创建失败");
        return false;
    }
    m_texSampler = bgfx::createUniform("s_texColor", bgfx::UniformType::Sampler);

    m_layout.begin()
        .add(bgfx::Attrib::Position, 2, bgfx::AttribType::Float)
        .add(bgfx::Attrib::TexCoord0, 2, bgfx::AttribType::Float)
        .add(bgfx::Attrib::Color0, 4, bgfx::AttribType::Uint8, true)
        .end();

    const bgfx::ShaderHandle vsFog =
        CreateShaderForBackend(_vs_fog_dx11, sizeof(_vs_fog_dx11),
                               _vs_fog_glsl, sizeof(_vs_fog_glsl), "vs_fog");
    const bgfx::ShaderHandle fsFog =
        CreateShaderForBackend(_fs_fog_dx11, sizeof(_fs_fog_dx11),
                               _fs_fog_glsl, sizeof(_fs_fog_glsl), "fs_fog");
    if (bgfx::isValid(vsFog) && bgfx::isValid(fsFog)) {
        m_fogProgram = bgfx::createProgram(vsFog, fsFog, true);
        m_fogScreenUniform =
            bgfx::createUniform("u_fogScreen", bgfx::UniformType::Vec4);
        m_fogNearUniform =
            bgfx::createUniform("u_fogNear", bgfx::UniformType::Vec4);
        m_fogShapeUniform =
            bgfx::createUniform("u_fogShape", bgfx::UniformType::Vec4);
        m_fogWindUniform =
            bgfx::createUniform("u_fogWind", bgfx::UniformType::Vec4);
        m_fogNoiseSampler =
            bgfx::createUniform("s_fogNoise", bgfx::UniformType::Sampler);
        const auto noiseStart = std::chrono::steady_clock::now();
        const std::vector<std::uint8_t> noisePixels =
            WeatherFogBuildPzNoiseTexture();
        if (!noisePixels.empty()) {
            m_fogNoiseTexture = bgfx::createTexture2D(
                static_cast<std::uint16_t>(kWeatherFogPzNoiseTextureSize),
                static_cast<std::uint16_t>(kWeatherFogPzNoiseTextureSize),
                false, 1, bgfx::TextureFormat::RGBA8, BGFX_TEXTURE_NONE,
                bgfx::copy(noisePixels.data(),
                           static_cast<std::uint32_t>(noisePixels.size())));
        }
        const auto noiseMs = std::chrono::duration_cast<std::chrono::milliseconds>(
                                 std::chrono::steady_clock::now() - noiseStart)
                                 .count();
        if (bgfx::isValid(m_fogNoiseTexture)) {
            ZL_INFO("render", "PZ 雾噪声纹理：{}x{}，生成 {} ms",
                    kWeatherFogPzNoiseTextureSize,
                    kWeatherFogPzNoiseTextureSize, noiseMs);
        }
        if (!bgfx::isValid(m_fogProgram) ||
            !bgfx::isValid(m_fogScreenUniform) ||
            !bgfx::isValid(m_fogNearUniform) ||
            !bgfx::isValid(m_fogShapeUniform) ||
            !bgfx::isValid(m_fogWindUniform) ||
            !bgfx::isValid(m_fogNoiseSampler) ||
            !bgfx::isValid(m_fogNoiseTexture)) {
            ZL_WARN("render", "逐像素天气雾着色器不可用，回退 T12 雾团");
        }
    } else {
        if (bgfx::isValid(vsFog)) {
            bgfx::destroy(vsFog);
        }
        if (bgfx::isValid(fsFog)) {
            bgfx::destroy(fsFog);
        }
        ZL_WARN("render", "逐像素天气雾着色器不可用，回退 T12 雾团");
    }

    m_vertices.resize(static_cast<size_t>(kMaxQuadsPerFlush) * 4);
    m_fanVertices.reserve(4096);
    m_fanIndices.reserve(8192);

    const uint32_t whitePixel = 0xffffffff;
    m_whiteTexture = bgfx::createTexture2D(1, 1, false, 1, bgfx::TextureFormat::RGBA8,
                                           BGFX_TEXTURE_NONE | BGFX_SAMPLER_POINT |
                                               BGFX_SAMPLER_U_CLAMP | BGFX_SAMPLER_V_CLAMP,
                                           bgfx::copy(&whitePixel, sizeof(whitePixel)));

    constexpr int kSoftSize = 96;
    std::vector<uint32_t> softPixels(
        static_cast<size_t>(kSoftSize) * kSoftSize, 0);
    const float center = (kSoftSize - 1) * 0.5f;
    const float radius = kSoftSize * 0.5f - 1.0f;
    for (int y = 0; y < kSoftSize; ++y) {
        const float dy = (static_cast<float>(y) - center) / radius;
        for (int x = 0; x < kSoftSize; ++x) {
            const float dx = (static_cast<float>(x) - center) / radius;
            const float distance = std::sqrt(dx * dx + dy * dy);
            if (distance >= 1.0f) {
                continue;
            }
            const float angle = std::atan2(dy, dx);
            const float wisp =
                0.90f + 0.08f * std::sin(angle * 5.0f + distance * 7.0f) +
                0.04f * std::sin(angle * 11.0f - distance * 13.0f);
            const float edge =
                std::clamp((1.0f - distance) / 0.45f, 0.0f, 1.0f);
            const float alpha =
                edge * edge * (3.0f - 2.0f * edge) * wisp;
            const uint8_t a = static_cast<uint8_t>(
                std::clamp(alpha, 0.0f, 1.0f) * 255.0f + 0.5f);
            softPixels[static_cast<size_t>(y) * kSoftSize + x] =
                PackColor(255, 255, 255, a);
        }
    }
    m_softParticleTexture = bgfx::createTexture2D(
        kSoftSize, kSoftSize, false, 1, bgfx::TextureFormat::RGBA8,
        BGFX_TEXTURE_NONE | BGFX_SAMPLER_U_CLAMP |
            BGFX_SAMPLER_V_CLAMP,
        bgfx::copy(softPixels.data(),
                   static_cast<uint32_t>(softPixels.size() *
                                         sizeof(uint32_t))));

    const bool softOk = bgfx::isValid(m_softParticleTexture);
    if (!softOk) {
        ZL_WARN("render", "软粒子纹理创建失败，载具烟雾回退矩形烟团");
    }

    constexpr int kFogSize = 128;
    std::vector<uint32_t> fogPixels(
        static_cast<size_t>(kFogSize) * kFogSize, 0);
    const auto fogHash = [](int x, int y) {
        uint32_t h = static_cast<uint32_t>(x) * 0x8da6b343u +
                     static_cast<uint32_t>(y) * 0xd8163841u;
        h = (h ^ (h >> 13U)) * 0x7feb352du;
        h = (h ^ (h >> 15U)) * 0x846ca68bu;
        return h ^ (h >> 16U);
    };
    const auto fogRandom = [&fogHash](int x, int y) {
        return static_cast<float>(fogHash(x, y) & 0x00ffffffU) /
               16777215.0f;
    };
    const auto fogSmooth = [](float t) {
        return t * t * (3.0f - 2.0f * t);
    };
    const auto fogNoise = [&fogRandom, &fogSmooth](float x, float y) {
        const int x0 = static_cast<int>(std::floor(x));
        const int y0 = static_cast<int>(std::floor(y));
        const float fx = fogSmooth(x - static_cast<float>(x0));
        const float fy = fogSmooth(y - static_cast<float>(y0));
        const float a = fogRandom(x0, y0);
        const float b = fogRandom(x0 + 1, y0);
        const float c = fogRandom(x0, y0 + 1);
        const float d = fogRandom(x0 + 1, y0 + 1);
        const float top = a + (b - a) * fx;
        const float bottom = c + (d - c) * fx;
        return top + (bottom - top) * fy;
    };
    const float fogCenter = (kFogSize - 1) * 0.5f;
    const float fogRadius = kFogSize * 0.5f - 1.0f;
    for (int y = 0; y < kFogSize; ++y) {
        for (int x = 0; x < kFogSize; ++x) {
            const float dx = (static_cast<float>(x) - fogCenter) / fogRadius;
            const float dy = (static_cast<float>(y) - fogCenter) / fogRadius;
            const float distance = std::sqrt(dx * dx + dy * dy);
            if (distance >= 1.0f) {
                continue;
            }
            const float noise =
                0.55f * fogNoise(static_cast<float>(x) * 0.055f,
                                 static_cast<float>(y) * 0.055f) +
                0.30f * fogNoise(static_cast<float>(x) * 0.13f + 9.0f,
                                 static_cast<float>(y) * 0.13f + 4.0f) +
                0.15f * fogNoise(static_cast<float>(x) * 0.27f + 21.0f,
                                 static_cast<float>(y) * 0.27f + 13.0f);
            const float edge =
                std::clamp((1.0f - distance) / 0.55f, 0.0f, 1.0f);
            const float softEdge = edge * edge * (3.0f - 2.0f * edge);
            const float alpha =
                softEdge * (0.18f + 0.82f * std::clamp(noise, 0.0f, 1.0f));
            const uint8_t a = static_cast<uint8_t>(
                std::clamp(alpha, 0.0f, 1.0f) * 255.0f + 0.5f);
            fogPixels[static_cast<size_t>(y) * kFogSize + x] =
                PackColor(255, 255, 255, a);
        }
    }
    m_weatherFogTexture = bgfx::createTexture2D(
        kFogSize, kFogSize, false, 1, bgfx::TextureFormat::RGBA8,
        BGFX_TEXTURE_NONE | BGFX_SAMPLER_U_CLAMP |
            BGFX_SAMPLER_V_CLAMP,
        bgfx::copy(fogPixels.data(),
                   static_cast<uint32_t>(fogPixels.size() *
                                         sizeof(uint32_t))));
    if (!bgfx::isValid(m_weatherFogTexture)) {
        ZL_WARN("render", "weather fog texture unavailable; fallback soft particle");
    }

    const bool ok = bgfx::isValid(m_whiteTexture);
    ZL_INFO("render", "SpriteBatch 初始化{}（单批上限 {} 四边形）",
            ok ? "完成" : "失败", kMaxQuadsPerFlush);
    return ok;
}

void SpriteBatch::Shutdown() {
    if (bgfx::isValid(m_whiteTexture)) {
        bgfx::destroy(m_whiteTexture);
        m_whiteTexture = BGFX_INVALID_HANDLE;
    }
    if (bgfx::isValid(m_softParticleTexture)) {
        bgfx::destroy(m_softParticleTexture);
        m_softParticleTexture = BGFX_INVALID_HANDLE;
    }
    if (bgfx::isValid(m_weatherFogTexture)) {
        bgfx::destroy(m_weatherFogTexture);
        m_weatherFogTexture = BGFX_INVALID_HANDLE;
    }
    if (bgfx::isValid(m_fogNoiseTexture)) {
        bgfx::destroy(m_fogNoiseTexture);
        m_fogNoiseTexture = BGFX_INVALID_HANDLE;
    }
    if (bgfx::isValid(m_program)) {
        bgfx::destroy(m_program);
        m_program = BGFX_INVALID_HANDLE;
    }
    if (bgfx::isValid(m_fogProgram)) {
        bgfx::destroy(m_fogProgram);
        m_fogProgram = BGFX_INVALID_HANDLE;
    }
    if (bgfx::isValid(m_texSampler)) {
        bgfx::destroy(m_texSampler);
        m_texSampler = BGFX_INVALID_HANDLE;
    }
    if (bgfx::isValid(m_fogScreenUniform)) {
        bgfx::destroy(m_fogScreenUniform);
        m_fogScreenUniform = BGFX_INVALID_HANDLE;
    }
    if (bgfx::isValid(m_fogNearUniform)) {
        bgfx::destroy(m_fogNearUniform);
        m_fogNearUniform = BGFX_INVALID_HANDLE;
    }
    if (bgfx::isValid(m_fogShapeUniform)) {
        bgfx::destroy(m_fogShapeUniform);
        m_fogShapeUniform = BGFX_INVALID_HANDLE;
    }
    if (bgfx::isValid(m_fogWindUniform)) {
        bgfx::destroy(m_fogWindUniform);
        m_fogWindUniform = BGFX_INVALID_HANDLE;
    }
    if (bgfx::isValid(m_fogNoiseSampler)) {
        bgfx::destroy(m_fogNoiseSampler);
        m_fogNoiseSampler = BGFX_INVALID_HANDLE;
    }
}

void SpriteBatch::FrameBegin() {
    m_frameQuads = 0;
    m_frameDrawCalls = 0;
}

void SpriteBatch::Begin(bgfx::ViewId view) {
    m_view = view;
    m_quads = 0;
    m_currentTexture = BGFX_INVALID_HANDLE;
    m_fanVertices.clear();
    m_fanIndices.clear();
    m_fanTexture = BGFX_INVALID_HANDLE;
}

void SpriteBatch::End() {
    Flush();
    FlushFan();
}

void SpriteBatch::PushQuad(const glm::vec2& p0, const glm::vec2& p1, const glm::vec2& p2,
                           const glm::vec2& p3, float u0, float v0, float u1, float v1,
                           uint32_t color) {
    SpriteVertex* verts = m_vertices.data() + static_cast<size_t>(m_quads) * 4;
    verts[0] = {p0.x, p0.y, u0, v0, color};
    verts[1] = {p1.x, p1.y, u1, v0, color};
    verts[2] = {p2.x, p2.y, u0, v1, color};
    verts[3] = {p3.x, p3.y, u1, v1, color};
    ++m_quads;
}

void SpriteBatch::DrawQuad(bgfx::TextureHandle texture, float x, float y, float w, float h,
                           float u0, float v0, float u1, float v1, uint32_t color, bool flipX) {
    if (!m_fanVertices.empty()) {
        FlushFan();
    }
    if (m_quads >= kMaxQuadsPerFlush || (m_quads > 0 && texture.idx != m_currentTexture.idx)) {
        Flush();
    }
    m_currentTexture = texture;
    if (flipX) {
        const float t = u0;
        u0 = u1;
        u1 = t;
    }
    PushQuad({x, y}, {x + w, y}, {x, y + h}, {x + w, y + h}, u0, v0, u1, v1, color);
}

void SpriteBatch::DrawQuadGradient(bgfx::TextureHandle texture, float x,
                                   float y, float w, float h, float u0,
                                   float v0, float u1, float v1,
                                   uint32_t topLeft, uint32_t topRight,
                                   uint32_t bottomLeft,
                                   uint32_t bottomRight) {
    if (!m_fanVertices.empty()) {
        FlushFan();
    }
    if (m_quads >= kMaxQuadsPerFlush ||
        (m_quads > 0 && texture.idx != m_currentTexture.idx)) {
        Flush();
    }
    m_currentTexture = texture;
    SpriteVertex* verts = m_vertices.data() + static_cast<size_t>(m_quads) * 4;
    verts[0] = {x, y, u0, v0, topLeft};
    verts[1] = {x + w, y, u1, v0, topRight};
    verts[2] = {x, y + h, u0, v1, bottomLeft};
    verts[3] = {x + w, y + h, u1, v1, bottomRight};
    ++m_quads;
}

void SpriteBatch::DrawSprite(bgfx::TextureHandle texture, const SpriteRect& rect, float u0,
                             float v0, float u1, float v1, uint32_t color, bool flipX) {
    DrawQuad(texture, rect.x, rect.y, rect.w, rect.h, u0, v0, u1, v1, color, flipX);
}

void SpriteBatch::DrawTriangleFan(bgfx::TextureHandle texture,
                                  const SpriteVertex& center,
                                  const std::vector<SpriteVertex>& perimeter) {
    if (perimeter.size() < 3 || !bgfx::isValid(texture)) {
        return;
    }
    if (m_quads > 0) {
        Flush();  // 保持四边形画家序在该扇区之前
    }
    if (!m_fanVertices.empty() && texture.idx != m_fanTexture.idx) {
        FlushFan();
    }
    if (m_fanVertices.size() + perimeter.size() + 1 > 0xFFFFu) {
        FlushFan();
    }
    m_fanTexture = texture;
    const uint16_t base = static_cast<uint16_t>(m_fanVertices.size());
    m_fanVertices.push_back(center);
    m_fanVertices.insert(m_fanVertices.end(), perimeter.begin(), perimeter.end());
    const uint16_t count = static_cast<uint16_t>(perimeter.size());
    for (uint16_t i = 1; i < count; ++i) {
        m_fanIndices.push_back(base);
        m_fanIndices.push_back(static_cast<uint16_t>(base + i));
        m_fanIndices.push_back(static_cast<uint16_t>(base + i + 1));
    }
    // 闭合环：中心、末顶点、首顶点。
    m_fanIndices.push_back(base);
    m_fanIndices.push_back(static_cast<uint16_t>(base + count));
    m_fanIndices.push_back(static_cast<uint16_t>(base + 1));
}

bool SpriteBatch::DrawWeatherFogSegments(
    const std::vector<WeatherFogVertex>& vertices,
    const glm::vec2& screenSize, const glm::vec2& worldOffset,
    const WeatherFogShape& shape, const glm::vec2& windScaling) {
    if (!WeatherFogPerPixelReady() || vertices.empty() ||
        vertices.size() % 4 != 0 || !(screenSize.x > 0.0f) ||
        !(screenSize.y > 0.0f)) {
        return false;
    }
    static const bgfx::VertexLayout fogLayout = [] {
        bgfx::VertexLayout layout;
        layout.begin()
            .add(bgfx::Attrib::Position, 2, bgfx::AttribType::Float)
            .add(bgfx::Attrib::TexCoord0, 2, bgfx::AttribType::Float)
            .add(bgfx::Attrib::Color0, 4, bgfx::AttribType::Uint8, true)
            .add(bgfx::Attrib::TexCoord2, 1, bgfx::AttribType::Float)
            .end();
        return layout;
    }();
    FlushFan();
    Flush();

    const uint32_t quadCount =
        static_cast<uint32_t>(vertices.size() / 4);
    const uint32_t vertexCount = quadCount * 4;
    const uint32_t indexCount = quadCount * 6;
    if (bgfx::getAvailTransientVertexBuffer(vertexCount, m_layout) <
            vertexCount ||
        bgfx::getAvailTransientIndexBuffer(indexCount) < indexCount) {
        if (!m_transientFailed) {
            m_transientFailed = true;
            ZL_WARN("render", "transient 缓冲不足，逐像素天气雾未绘制（{} 顶点 / {} 索引）",
                    vertexCount, indexCount);
        }
        return false;
    }

    bgfx::TransientVertexBuffer tvb;
    bgfx::allocTransientVertexBuffer(&tvb, vertexCount, fogLayout);
    std::memcpy(tvb.data, vertices.data(),
                static_cast<std::size_t>(vertexCount) *
                    sizeof(WeatherFogVertex));

    bgfx::TransientIndexBuffer tib;
    bgfx::allocTransientIndexBuffer(&tib, indexCount);
    auto* indices = reinterpret_cast<uint16_t*>(tib.data);
    for (uint32_t q = 0; q < quadCount; ++q) {
        const uint16_t base = static_cast<uint16_t>(q * 4);
        uint16_t* dst = indices + static_cast<std::size_t>(q) * 6;
        dst[0] = base;
        dst[1] = static_cast<uint16_t>(base + 1);
        dst[2] = static_cast<uint16_t>(base + 2);
        dst[3] = static_cast<uint16_t>(base + 2);
        dst[4] = static_cast<uint16_t>(base + 1);
        dst[5] = static_cast<uint16_t>(base + 3);
    }

    bgfx::setVertexBuffer(0, &tvb);
    bgfx::setIndexBuffer(&tib);
    bgfx::setState(BGFX_STATE_WRITE_RGB | BGFX_STATE_WRITE_A |
                   BGFX_STATE_BLEND_FUNC(BGFX_STATE_BLEND_SRC_ALPHA,
                                         BGFX_STATE_BLEND_INV_SRC_ALPHA));
    const float screen[4] = {screenSize.x, screenSize.y, 0.0f, 0.0f};
    const float near[4] = {worldOffset.x, worldOffset.y,
                           std::clamp(shape.circleAlpha, 0.0f, 1.0f),
                           std::clamp(shape.circleRadius, 0.0f, 8.0f)};
    const float fogShape[4] = {
        std::clamp(shape.borderSidePixels, 0.0f, 256.0f),
        std::clamp(shape.borderTop, 0.001f, 0.49f),
        std::clamp(shape.borderBottom, 0.001f, 0.49f),
        std::clamp(shape.zoom, 0.25f, 4.0f)};
    const glm::vec2 wind =
        std::isfinite(windScaling.x) && std::isfinite(windScaling.y)
            ? windScaling
            : glm::vec2{0.0f, 0.0f};
    const float circleCenterX =
        std::isfinite(shape.circleCenterX) ? shape.circleCenterX : 0.5f;
    const float circleCenterY =
        std::isfinite(shape.circleCenterY) ? shape.circleCenterY : 0.5f;
    const float windUniform[4] = {wind.x, wind.y, circleCenterX,
                                  circleCenterY};
    bgfx::setUniform(m_fogScreenUniform, screen);
    bgfx::setUniform(m_fogNearUniform, near);
    bgfx::setUniform(m_fogShapeUniform, fogShape);
    bgfx::setUniform(m_fogWindUniform, windUniform);
    bgfx::setTexture(1, m_fogNoiseSampler, m_fogNoiseTexture);
    bgfx::submit(m_view, m_fogProgram);

    m_frameQuads += quadCount;
    ++m_frameDrawCalls;
    return true;
}

void SpriteBatch::DrawLine(const glm::vec2& p0, const glm::vec2& p1, float thickness,
                           uint32_t color) {
    glm::vec2 d = p1 - p0;
    const float len = glm::length(d);
    if (len < 0.001f) {
        return;
    }
    d /= len;
    const glm::vec2 n(-d.y * thickness * 0.5f, d.x * thickness * 0.5f);
    // 采样白纹理中心
    const float c = 0.5f;
    if (m_quads >= kMaxQuadsPerFlush || (m_quads > 0 && m_whiteTexture.idx != m_currentTexture.idx)) {
        Flush();
    }
    m_currentTexture = m_whiteTexture;
    PushQuad(p0 - n, p0 + n, p1 - n, p1 + n, c, c, c, c, color);
}

void SpriteBatch::DrawRectFill(float x, float y, float w, float h, uint32_t color) {
    DrawQuad(m_whiteTexture, x, y, w, h, 0.5f, 0.5f, 0.5f, 0.5f, color);
}

void SpriteBatch::FlushFan() {
    if (m_fanVertices.empty() || m_fanIndices.empty() ||
        !bgfx::isValid(m_fanTexture)) {
        m_fanVertices.clear();
        m_fanIndices.clear();
        m_fanTexture = BGFX_INVALID_HANDLE;
        return;
    }
    const uint32_t vertexCount =
        static_cast<uint32_t>(m_fanVertices.size());
    const uint32_t indexCount =
        static_cast<uint32_t>(m_fanIndices.size());
    if (bgfx::getAvailTransientVertexBuffer(vertexCount, m_layout) <
            vertexCount ||
        bgfx::getAvailTransientIndexBuffer(indexCount) < indexCount) {
        if (!m_transientFailed) {
            m_transientFailed = true;
            ZL_WARN("render", "transient 缓冲不足，本帧部分光扇形未绘制（{} 顶点 / {} 索引）",
                    vertexCount, indexCount);
        }
        m_fanVertices.clear();
        m_fanIndices.clear();
        m_fanTexture = BGFX_INVALID_HANDLE;
        return;
    }

    bgfx::TransientVertexBuffer tvb;
    bgfx::allocTransientVertexBuffer(&tvb, vertexCount, m_layout);
    std::memcpy(tvb.data, m_fanVertices.data(),
                static_cast<std::size_t>(vertexCount) * sizeof(SpriteVertex));

    bgfx::TransientIndexBuffer tib;
    bgfx::allocTransientIndexBuffer(&tib, indexCount);
    std::memcpy(tib.data, m_fanIndices.data(),
                static_cast<std::size_t>(indexCount) * sizeof(uint16_t));

    bgfx::setVertexBuffer(0, &tvb);
    bgfx::setIndexBuffer(&tib);
    bgfx::setState(BGFX_STATE_WRITE_RGB | BGFX_STATE_WRITE_A |
                   BGFX_STATE_BLEND_FUNC(BGFX_STATE_BLEND_SRC_ALPHA,
                                         BGFX_STATE_BLEND_INV_SRC_ALPHA));
    bgfx::setTexture(0, m_texSampler, m_fanTexture);
    bgfx::submit(m_view, m_program);

    ++m_frameDrawCalls;
    m_fanVertices.clear();
    m_fanIndices.clear();
    m_fanTexture = BGFX_INVALID_HANDLE;
}

void SpriteBatch::Flush() {
    if (m_quads == 0 || !bgfx::isValid(m_currentTexture)) {
        return;
    }
    const uint32_t vertexCount = m_quads * 4;
    const uint32_t indexCount = m_quads * 6;
    if (bgfx::getAvailTransientVertexBuffer(vertexCount, m_layout) <
            vertexCount ||
        bgfx::getAvailTransientIndexBuffer(indexCount) < indexCount) {
        if (!m_transientFailed) {
            m_transientFailed = true;
            ZL_WARN("render", "transient 缓冲不足，本帧部分精灵未绘制（配额 {} 顶点 / {} 索引）",
                    vertexCount, indexCount);
        }
        m_quads = 0;
        return;
    }

    bgfx::TransientVertexBuffer tvb;
    bgfx::allocTransientVertexBuffer(&tvb, vertexCount, m_layout);
    std::memcpy(tvb.data, m_vertices.data(),
                static_cast<size_t>(vertexCount) * sizeof(SpriteVertex));

    bgfx::TransientIndexBuffer tib;
    bgfx::allocTransientIndexBuffer(&tib, indexCount);
    auto* indices = reinterpret_cast<uint16_t*>(tib.data);
    for (uint32_t q = 0; q < m_quads; ++q) {
        const uint16_t base = static_cast<uint16_t>(q * 4);
        uint16_t* dst = indices + static_cast<size_t>(q) * 6;
        dst[0] = base;
        dst[1] = static_cast<uint16_t>(base + 1);
        dst[2] = static_cast<uint16_t>(base + 2);
        dst[3] = static_cast<uint16_t>(base + 2);
        dst[4] = static_cast<uint16_t>(base + 1);
        dst[5] = static_cast<uint16_t>(base + 3);
    }

    bgfx::setVertexBuffer(0, &tvb);
    bgfx::setIndexBuffer(&tib);
    bgfx::setState(BGFX_STATE_WRITE_RGB | BGFX_STATE_WRITE_A |
                   BGFX_STATE_BLEND_FUNC(BGFX_STATE_BLEND_SRC_ALPHA, BGFX_STATE_BLEND_INV_SRC_ALPHA));
    bgfx::setTexture(0, m_texSampler, m_currentTexture);
    bgfx::submit(m_view, m_program);

    m_frameQuads += m_quads;
    ++m_frameDrawCalls;
    m_quads = 0;
}

}  // namespace zl::render
