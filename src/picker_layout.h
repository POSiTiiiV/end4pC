// The movement of the picker styles (src/parts/08d_picker_styles.inc), without any drawing. Slices, hexagons and the sand follow skwd-wall
// (https://github.com/liixini/skwd-wall, MIT License, Copyright (c) 2025-2026 liixini; the licence text is in wallpaper_effects.h).
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <string_view>

namespace picker {

inline int wrap(long i, int n) { return n <= 0 ? 0 : static_cast<int>(((i % n) + n) % n); }

inline double smooth(double t) {
    t = std::clamp(t, 0.0, 1.0);
    return t * t * (3 - 2 * t);
}

struct Spring {
    double x = 0, v = 0, to = 0;
    void snap(double at) { x = to = at; v = 0; }
    bool moving() const { return x != to || v != 0; }
    // speed 1: there after about 0.35 s; bounce makes it swing past once.
    void step(double dt, double speed, bool bounce) {
        const double w = 13 * speed, z = bounce ? 0.62 : 1.0;
        for (dt = std::min(dt, 0.05); dt > 0; dt -= 0.004) {
            const double h = std::min(dt, 0.004);
            v += (w * w * (to - x) - 2 * z * w * v) * h;
            x += v * h;
        }
        if (std::abs(to - x) < 0.0008 && std::abs(v) < 0.02) snap(to);
    }
};

// The row of slices: the card at `cam` is open (wide), the others are narrow; between two cards one closes while the next opens.
struct SliceRow {
    double cam, open, narrow, gap;
    double width(long i) const { return narrow + (open - narrow) * std::max(0.0, 1 - std::abs(i - cam)); }
    // The middle of card i, from the middle of the row.
    double centre(long i) const {
        const long k = static_cast<long>(std::floor(cam));
        const double shift = (cam - k) * (width(k) / 2 + gap + width(k + 1) / 2);
        double at = 0;
        for (long c = k; c < i; c++) at += width(c) / 2 + gap + width(c + 1) / 2;
        for (long c = k; c > i; c--) at -= width(c) / 2 + gap + width(c - 1) / 2;
        return at - shift;
    }
};

// A picture that turns into another one as sand, on the CPU: cells of `grain` pixels lift off, gather into a shape and land as the new picture.
struct Pixels {
    uint32_t* data;
    int w, h, stride;  // stride: in pixels
};
inline uint32_t hash(uint32_t x) {
    x ^= x >> 16; x *= 0x7feb352du;
    x ^= x >> 15; x *= 0x846ca68bu;
    return x ^ (x >> 16);
}
inline float noise(uint32_t id, uint32_t salt) { return static_cast<float>(hash(id * 0x9e3779b9u + salt * 0x85ebca6bu)) / 4294967296.0f; }

inline uint32_t blend(uint32_t a, uint32_t b, float t, float light) {
    const int k = static_cast<int>(t * 256), l = static_cast<int>(light * 256);
    const uint32_t alpha = ((a >> 24) * (256 - k) + (b >> 24) * k) >> 8;
    uint32_t out = alpha << 24;
    for (int s = 0; s < 24; s += 8) {
        const uint32_t c = (((a >> s) & 255) * (256 - k) + ((b >> s) & 255) * k) >> 8;
        out |= std::min(alpha, (c * l) >> 8) << s;
    }
    return out;
}

// from and to have the same size; they lie at (ox, oy) of `out`, which must be cleared. t: 0 (all old) to 1 (all new).
inline void sand(Pixels out, Pixels from, Pixels to, int ox, int oy, float t, std::string_view shape, int grain) {
    constexpr float kTau = 6.2831853f;
    const float W = from.w, H = from.h, cx = W / 2, cy = H / 2, least = std::min(W, H);
    const int cols = (from.w + grain - 1) / grain, rows = (from.h + grain - 1) / grain;
    for (int gy = 0; gy < rows; gy++) for (int gx = 0; gx < cols; gx++) {
        const int hx = gx * grain, hy = gy * grain, cw = std::min(grain, from.w - hx), ch = std::min(grain, from.h - hy);
        const uint32_t id = static_cast<uint32_t>(gy * cols + gx);
        const float u = (gx + 0.5f) / cols, v = (gy + 0.5f) / rows, dx = u - 0.5f, dy = v - 0.5f, h = noise(id, 1);
        const float far = 0.75f * std::max(std::abs(dx), std::abs(dy)) * 2 + 0.25f * std::sqrt(dx * dx + dy * dy) * 1.4142136f;
        const float start = (std::pow(std::min(far, 1.0f), 1.5f) * 0.8f + h * 0.2f) * 0.6f, local = (t - start) / 0.4f;
        if (local <= 0 || local >= 1) {  // still, or landed
            const Pixels& at = local <= 0 ? from : to;
            for (int y = 0; y < ch; y++) {
                const int py = oy + hy + y;
                if (py < 0 || py >= out.h || ox + hx < 0 || ox + hx + cw > out.w) continue;
                std::memcpy(out.data + py * out.stride + ox + hx, at.data + (hy + y) * at.stride + hx, cw * 4);
            }
            continue;
        }
        const float hb = noise(id, 2), hc = noise(id, 3), mid = std::sin(3.14159265f * local);
        const float form = local < 0.3f ? static_cast<float>(smooth(local / 0.3f)) : local < 0.62f ? 1 : static_cast<float>(1 - smooth((local - 0.62f) / 0.38f));
        const float spin = t * kTau * 1.3f;
        float sx, sy, light;
        if (shape == "globe") {
            const float lon = u * kTau + spin, lat = dy * 3.14159265f, c = std::cos(lat), r = least * 0.47f * (1 + (hb - 0.5f) * 0.18f);
            sx = c * std::sin(lon) * r;
            sy = std::sin(lat) * r;
            light = 0.4f + 0.85f * (c * std::cos(lon) * 0.5f + 0.5f);
        } else if (shape == "galaxy") {
            const float r = std::min(1.0f, std::sqrt(dx * dx + dy * dy) * 2), a = std::atan2(dy, dx) + t * kTau * (0.4f + 1.3f * (1 - r));
            sx = std::cos(a) * r * least * 0.62f;
            sy = std::sin(a) * r * least * 0.27f + (hb - 0.5f) * H * 0.08f;
            light = 0.8f + 0.6f * (1 - r);
        } else if (shape == "tornado") {
            const float r = least * 0.5f * (0.12f + 0.88f * (1 - v)) * (1 + (hb - 0.5f) * 0.2f), a = u * kTau + t * kTau * (1.4f + v * 2.2f) + h * 0.3f;
            sx = r * std::cos(a) + std::sin(v * 3.77f + local * kTau * 0.6f) * W * 0.06f;
            sy = dy * H * 0.95f;
            light = 0.45f + 0.8f * (std::sin(a) * 0.5f + 0.5f);
        } else {  // donut
            const float a = std::atan2(dy, dx) + spin * (0.6f + hb * 0.4f), r = H * (0.27f + noise(gy, 6) * 0.13f + hc * 0.06f);
            sx = std::cos(a) * r;
            sy = std::sin(a) * r * 0.82f;
            light = 1.35f;
        }
        const float bend = std::sin(3.14159265f * form) * (0.5f + hb * 1.1f), c = std::cos(bend), s = std::sin(bend);
        const float bx = (dx * W) + (sx - dx * W) * form, by = (dy * H) + (sy - dy * H) * form;
        const float drift = H * (0.02f + hc * 0.025f) * mid;
        const int px = ox + static_cast<int>(cx + bx * c - by * s + std::sin(local * 7 + h * kTau) * drift) - grain / 2;
        const int py = oy + static_cast<int>(cy + bx * s + by * c + std::cos(local * 6 + hb * kTau) * drift) - grain / 2;
        const int sy0 = std::min(hy + grain / 2, from.h - 1), sx0 = std::min(hx + grain / 2, from.w - 1);
        const uint32_t color = blend(from.data[sy0 * from.stride + sx0], to.data[sy0 * to.stride + sx0], static_cast<float>(smooth((local - 0.34f + (h - 0.5f) * 0.05f) / 0.24f)), 1 + (light - 1) * form);
        if (!(color >> 24)) continue;
        for (int y = std::max(0, py); y < std::min(out.h, py + grain); y++)
            for (int x = std::max(0, px); x < std::min(out.w, px + grain); x++) out.data[y * out.stride + x] = color;
    }
}

}  // namespace picker
