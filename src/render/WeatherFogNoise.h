#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

#include "render/WeatherFog.h"

namespace zl::render {

inline constexpr int kWeatherFogPzNoiseTextureSize = 512;

struct WeatherFogNoiseStats {
    float mean = 0.5f;
    float stddev = 0.0f;
    float min = 0.0f;
    float max = 1.0f;
};

inline constexpr WeatherFogNoiseStats kWeatherFogPzNoiseStats[4] = {
    {0.5483f, 0.0684f, 0.341f, 0.753f},
    {0.4046f, 0.1209f, 0.169f, 0.835f},
    {0.4446f, 0.1505f, 0.078f, 0.902f},
    {0.4386f, 0.1533f, 0.012f, 1.000f},
};

inline int WeatherFogPzNoiseWrap(int value, int period) {
    if (period <= 0) {
        return 0;
    }
    int wrapped = value % period;
    if (wrapped < 0) {
        wrapped += period;
    }
    return wrapped;
}

inline float WeatherFogPzNoiseLattice(int x, int y, int period, int seed) {
    const int wx = WeatherFogPzNoiseWrap(x, period);
    const int wy = WeatherFogPzNoiseWrap(y, period);
    std::uint32_t h =
        static_cast<std::uint32_t>(wx) * 0x8da6b343U +
        static_cast<std::uint32_t>(wy) * 0xd8163841U +
        static_cast<std::uint32_t>(seed) * 0xcb1ab31fU;
    h = (h ^ (h >> 13U)) * 0x7feb352dU;
    h = (h ^ (h >> 15U)) * 0x846ca68bU;
    h ^= h >> 16U;
    return static_cast<float>(h & 0x00ffffffU) / 16777215.0f;
}

struct WeatherFogNoiseTable {
    int period = 1;
    std::vector<float> values;
};

inline WeatherFogNoiseTable WeatherFogBuildNoiseTable(int period, int seed) {
    WeatherFogNoiseTable table;
    table.period = std::max(period, 1);
    table.values.resize(static_cast<std::size_t>(table.period) *
                        static_cast<std::size_t>(table.period));
    for (int y = 0; y < table.period; ++y) {
        for (int x = 0; x < table.period; ++x) {
            table.values[static_cast<std::size_t>(y) *
                             static_cast<std::size_t>(table.period) +
                         static_cast<std::size_t>(x)] =
                WeatherFogPzNoiseLattice(x, y, table.period, seed);
        }
    }
    return table;
}

inline int WeatherFogPzNoiseTableIndex(int value, int period) {
    if (value >= period) {
        return value - period;
    }
    if (value < 0) {
        return value + period;
    }
    return value;
}

inline float WeatherFogPzNoiseTableValue(const WeatherFogNoiseTable& table,
                                        int x, int y) {
    const int wx = WeatherFogPzNoiseTableIndex(x, table.period);
    const int wy = WeatherFogPzNoiseTableIndex(y, table.period);
    return table.values[static_cast<std::size_t>(wy) *
                            static_cast<std::size_t>(table.period) +
                        static_cast<std::size_t>(wx)];
}

inline float WeatherFogPzNoiseValue(int x, int y, int size,
                                    const WeatherFogNoiseTable& table) {
    if (size <= 0 || table.period <= 0) {
        return 0.5f;
    }
    const float px =
        (static_cast<float>(x) + 0.5f) * static_cast<float>(table.period) /
        static_cast<float>(size);
    const float py =
        (static_cast<float>(y) + 0.5f) * static_cast<float>(table.period) /
        static_cast<float>(size);
    const int x0 = static_cast<int>(std::floor(px));
    const int y0 = static_cast<int>(std::floor(py));
    const float fx = px - static_cast<float>(x0);
    const float fy = py - static_cast<float>(y0);
    const float sx = fx * fx * (3.0f - 2.0f * fx);
    const float sy = fy * fy * (3.0f - 2.0f * fy);
    const float a = WeatherFogPzNoiseTableValue(table, x0, y0);
    const float b = WeatherFogPzNoiseTableValue(table, x0 + 1, y0);
    const float c = WeatherFogPzNoiseTableValue(table, x0, y0 + 1);
    const float d = WeatherFogPzNoiseTableValue(table, x0 + 1, y0 + 1);
    const float top = a + (b - a) * sx;
    const float bottom = c + (d - c) * sx;
    return top + (bottom - top) * sy;
}

inline float WeatherFogPzNoiseFbm(int x, int y, int size,
                                  const WeatherFogNoiseTable& first,
                                  const WeatherFogNoiseTable& second,
                                  const WeatherFogNoiseTable& third) {
    return 0.62f * WeatherFogPzNoiseValue(x, y, size, first) +
           0.26f * WeatherFogPzNoiseValue(x, y, size, second) +
           0.12f * WeatherFogPzNoiseValue(x, y, size, third);
}

inline void WeatherFogPzNoiseNormalize(std::vector<float>& values, int channel,
                                       const WeatherFogNoiseStats& target) {
    const std::size_t count = values.size() / 4;
    if (count == 0) {
        return;
    }
    double sum = 0.0;
    double sumSq = 0.0;
    for (std::size_t i = 0; i < count; ++i) {
        const double value = values[i * 4 + static_cast<std::size_t>(channel)];
        sum += value;
        sumSq += value * value;
    }
    const double mean = sum / static_cast<double>(count);
    const double variance =
        std::max(0.0, sumSq / static_cast<double>(count) - mean * mean);
    const double stddev = std::sqrt(variance);
    const float clampMin = std::min(target.min, target.max);
    const float clampMax = std::max(target.min, target.max);
    for (std::size_t i = 0; i < count; ++i) {
        float value = target.mean;
        if (stddev > 1.0e-9) {
            value += static_cast<float>(
                         (static_cast<double>(
                              values[i * 4 + static_cast<std::size_t>(channel)]) -
                          mean) /
                         stddev) *
                     target.stddev;
        }
        values[i * 4 + static_cast<std::size_t>(channel)] =
            std::clamp(value, clampMin, clampMax);
    }
}

inline std::vector<std::uint8_t> WeatherFogBuildPzNoiseTexture(int size) {
    if (size < 8 || size > 2048) {
        return {};
    }
    const std::size_t pixelCount =
        static_cast<std::size_t>(size) * static_cast<std::size_t>(size);
    struct ChannelConfig {
        int period;
        int seed;
    };
    constexpr ChannelConfig kChannels[4] = {
        {6, 101},
        {7, 211},
        {8, 307},
        {64, 401},
    };
    WeatherFogNoiseTable tables[4][3];
    for (int channel = 0; channel < 4; ++channel) {
        for (int octave = 0; octave < 3; ++octave) {
            tables[channel][octave] = WeatherFogBuildNoiseTable(
                kChannels[channel].period << octave,
                kChannels[channel].seed + octave);
        }
    }
    std::vector<float> values(pixelCount * 4);
    for (int y = 0; y < size; ++y) {
        for (int x = 0; x < size; ++x) {
            const std::size_t base =
                (static_cast<std::size_t>(y) * static_cast<std::size_t>(size) +
                 static_cast<std::size_t>(x)) *
                4;
            for (int channel = 0; channel < 4; ++channel) {
                values[base + static_cast<std::size_t>(channel)] =
                    WeatherFogPzNoiseFbm(x, y, size, tables[channel][0],
                                         tables[channel][1],
                                         tables[channel][2]);
            }
        }
    }
    for (int channel = 0; channel < 4; ++channel) {
        WeatherFogPzNoiseNormalize(values, channel, kWeatherFogPzNoiseStats[channel]);
    }
    std::vector<std::uint8_t> pixels(pixelCount * 4);
    for (std::size_t i = 0; i < pixelCount * 4; ++i) {
        pixels[i] = static_cast<std::uint8_t>(
            std::clamp(values[i], 0.0f, 1.0f) * 255.0f + 0.5f);
    }
    return pixels;
}

inline std::vector<std::uint8_t> WeatherFogBuildPzNoiseTexture() {
    return WeatherFogBuildPzNoiseTexture(kWeatherFogPzNoiseTextureSize);
}

}  // namespace zl::render
