// "Subject first" wallpaper transitions: the person or the object of the new picture arrives before its background. They need its cut-out
// (scripts/cutout.py makes it, once per picture); without one `fallback` plays. Some also use how near everything is: its depth picture, from the
// same script; without one the shaders guess. Lengths and movements follow a preview of skwd-wall (no code of it). Tested by tests/wallpaper/test_effects.cpp and test_subject.cpp.
#pragma once

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "wallpaper_effects.h"

struct _cairo_surface;

namespace wallpaper {

// What a transition below needs besides the two pictures; both of their size, either may be null.
struct SubjectArt { _cairo_surface* mask = nullptr; _cairo_surface* title = nullptr; _cairo_surface* depth = nullptr; float titleBox[4]{};
                    _cairo_surface* old = nullptr; };  // depth: white is near; old: the cut-out of the old picture

// The name of a picture as a title of at most five words, from its file name; empty when the name says nothing (a number, a code, a date).
inline std::string pictureTitle(std::string_view path) {
    path = path.substr(path.find_last_of('/') + 1);
    path = path.substr(0, path.find_last_of('.'));
    std::vector<std::string> words;
    std::string word;
    size_t chars = 0;
    const auto digits = [](const std::string& w) { return static_cast<size_t>(std::count_if(w.begin(), w.end(), [](unsigned char c) { return std::isdigit(c); })); };
    const auto is = [](const std::string& w, std::initializer_list<std::string_view> list) { return std::find(list.begin(), list.end(), w) != list.end(); };
    for (size_t i = 0; i <= path.size() && words.size() < 5; i++) {
        const unsigned char c = i < path.size() ? path[i] : '-';
        if (std::isalnum(c) || c >= 0x80 || c == '\'') { word += static_cast<char>(std::toupper(c)); continue; }
        std::string w;
        w.swap(word);
        if (w.empty()) continue;
        const size_t n = digits(w);
        const bool size = n >= 6 && w.find('X') != w.npos && n == w.size() - 1, year = n == 4 && w.size() == 4 && (w.starts_with("19") || w.starts_with("20"));
        if (size || year || is(w, {"4K", "8K", "5K", "2K", "HD", "UHD", "WALLPAPER", "WALLPAPERS", "UHDPAPER", "UNDATED"})) {  // what follows is about the file
            if (words.empty()) continue;
            break;
        }
        if (is(w, {"WALLHAVEN", "IMG", "DSC", "PXL", "IMAGE", "SCREENSHOT", "UNSPLASH", "PEXELS"})) continue;
        if (n == w.size() ? words.empty() && n > 2 : n > 0 && w.size() >= 5) continue;  // 0231, jekg6w
        if (n == 0 && w.size() >= 6 && w.find_first_of("AEIOUY") == w.npos && static_cast<unsigned char>(w[0]) < 0x80) continue;
        if (!words.empty() && chars + w.size() > 28) break;
        chars += w.size() + 1;
        words.push_back(std::move(w));
    }
    while (!words.empty() && digits(words.back()) == words.back().size()) words.pop_back();  // (city-04)
    std::string title;
    for (const auto& w : words) title += (title.empty() ? "" : " ") + w;
    return title.size() < 2 ? "" : title;
}

// The file name of a picture's cut-out: another one when the picture changes.
inline std::string cutoutName(std::string_view path, int64_t mtime, int64_t size) {
    uint64_t h = 14695981039346656037ull;
    for (const unsigned char c : std::string(path) + "\n" + std::to_string(mtime) + "\n" + std::to_string(size)) h = (h ^ c) * 1099511628211ull;
    static constexpr char kHex[] = "0123456789abcdef";
    std::string out(16, '0');
    for (int i = 15; i >= 0; i--, h >>= 4) out[i] = kHex[h & 15];
    return out + ".png";
}

// Where the subject is (its middle, 0..1), how near on average, and how much to stretch its depth so that every picture gets the same relief.
// Pictures of 4 bytes a pixel; either may be null.
inline void subjectPlace(const unsigned char* mask, const unsigned char* depth, int w, int h, int stride, float out[4]) {
    double n = 0, sx = 0, sy = 0, sd = 0, sq = 0;
    for (int pass = 0; pass < 2 && n < 20; pass++, mask = nullptr) {  // (an empty cut-out: the whole picture)
        n = sx = sy = sd = sq = 0;
        for (int y = h / 270; y < h; y += std::max(1, h / 135)) for (int x = w / 480; x < w; x += std::max(1, w / 240)) {
            const size_t at = static_cast<size_t>(y) * stride + x * 4;
            if (mask && mask[at] < 128) continue;
            const double d = depth ? depth[at] / 255.0 : 0.5;
            n++; sx += x; sy += y; sd += d; sq += d * d;
        }
    }
    n = std::max(n, 1.0);
    const double mean = sd / n, spread = std::sqrt(std::max(0.0, sq / n - mean * mean));
    out[0] = static_cast<float>(sx / n / w);
    out[1] = static_cast<float>(sy / n / h);
    out[2] = static_cast<float>(depth ? mean : 0.45 + 0.35 * out[1]);  // (the guess of depthAt below)
    out[3] = static_cast<float>(depth ? std::clamp(0.45 / std::max(spread, 0.01), 1.5, 5.0) : 2.5);
}

// Where the subject of the old picture is: its middle and how far it spreads (standard deviation), 0..1. Without a cut-out: the whole picture.
inline void subjectSpread(const unsigned char* mask, int w, int h, int stride, float out[4]) {
    double n = 0, x1 = 0, y1 = 0, x2 = 0, y2 = 0;
    for (int y = h / 270; mask && y < h; y += std::max(1, h / 135)) for (int x = w / 480; x < w; x += std::max(1, w / 240)) {
        if (mask[static_cast<size_t>(y) * stride + x * 4] < 128) continue;
        const double u = static_cast<double>(x) / w, v = static_cast<double>(y) / h;
        n++; x1 += u; y1 += v; x2 += u * u; y2 += v * v;
    }
    const float whole[] = {0.5f, 0.5f, 0.29f, 0.29f};
    std::copy(whole, whole + 4, out);
    if (n < 20) return;
    out[0] = static_cast<float>(x1 / n);
    out[1] = static_cast<float>(y1 / n);
    out[2] = static_cast<float>(std::max(0.03, std::sqrt(std::max(0.0, x2 / n - x1 / n * x1 / n))));
    out[3] = static_cast<float>(std::max(0.03, std::sqrt(std::max(0.0, y2 / n - y1 / n * y1 / n))));
}

inline constexpr const char* kSubjectPrelude = R"glsl(uniform sampler2D u_mask;   // the cut-out of the new picture
uniform sampler2D u_title;  // its name in white on black
uniform sampler2D u_depth;  // how near everything is in it (one pixel: not known)
uniform vec4 u_titleBox;    // where the letters are: middle, size (0: no title)
uniform vec4 u_subject;     // subjectPlace()
const float PI = 3.14159265;
const vec3 LUMA = vec3(0.2126, 0.7152, 0.0722);
float span(float t, float a, float b) { return clamp((t - a) / (b - a), 0.0, 1.0); }
float ease(float t) { t = clamp(t, 0.0, 1.0); return t * t * (3.0 - 2.0 * t); }
float easeOut(float t) { return 1.0 - pow(1.0 - clamp(t, 0.0, 1.0), 3.0); }
float back(float t) { t = clamp(t, 0.0, 1.0) - 1.0; return 1.0 + 2.2 * t * t * t + 1.2 * t * t; }
uint uh(uint x) { x ^= x >> 16u; x *= 0x7feb352du; x ^= x >> 15u; x *= 0x846ca68bu; return x ^ (x >> 16u); }
float rnd(uint id, uint salt) { return float(uh(id * 0x9e3779b9u + salt * 0x85ebca6bu)) / 4294967296.0; }
float hash(vec2 p) { return rnd(uint(int(p.x) + 4096) * 8192u + uint(int(p.y) + 4096), 7u); }
float noise(vec2 p) {
    vec2 i = floor(p), f = p - i, s = f * f * (3.0 - 2.0 * f);
    return mix(mix(hash(i), hash(i + vec2(1.0, 0.0)), s.x), mix(hash(i + vec2(0.0, 1.0)), hash(i + vec2(1.0, 1.0)), s.x), s.y);
}
bool outside(vec2 p) { return any(lessThan(p, vec2(0.0))) || any(greaterThan(p, vec2(1.0))); }
vec3 oldAt(vec2 p) { return textureLod(u_tex_old, p, 0.0).rgb; }
vec3 newAt(vec2 p) { return textureLod(u_tex_new, p, 0.0).rgb; }
float cut(vec2 p) { return outside(p) ? 0.0 : smoothstep(0.25, 0.75, textureLod(u_mask, p, 0.0).r); }
// How near this place of the picture is, 0..1. Without a depth picture: what is low is near, and the subject is a cushion in front.
float depthAt(vec2 p, float level) {
    if (textureSize(u_depth, 0).x > 1) return textureLod(u_depth, p, level).r;
    return p.y * 0.5 + textureLod(u_mask, p, 5.5).r * 0.45;
}
// Whether the subject is close by, softly (the cut-out has smaller copies of itself: mipmaps).
float near(vec2 p) {
    float sum = 0.0;
    for (int i = 0; i < 12; i++) {
        float a = float(i) * 2.4, r = 0.035 + 0.011 * float(i);
        sum += textureLod(u_mask, clamp(p + vec2(cos(a) * u_res.y / u_res.x, sin(a)) * r, 0.0, 1.0), log2(u_res.y) - 4.5).r;
    }
    return sum / 12.0;
}
// The title with its middle at `at`, `scale` times as large.
float letters(vec2 p, vec2 at, float scale) {
    vec2 d = (p - at) / scale;
    if (u_titleBox.z <= 0.0 || any(greaterThan(abs(d), u_titleBox.zw * 0.5))) return 0.0;
    return textureLod(u_title, u_titleBox.xy + d, max(0.0, -log2(scale))).r;  // (its own size level: the automatic one draws a line where rows repeat)
}
// A dark empty stage in the colours of the picture.
vec3 stage(float isNew) {
    vec3 sum = vec3(0.0);
    for (int i = 0; i < 4; i++) {
        vec2 p = vec2(float(i % 2), float(i / 2)) * 0.5 + 0.25;
        sum += mix(oldAt(p), newAt(p), isNew);
    }
    return sum / 4.0 * 0.10;
}
vec3 titleColour() { return mix(u_accent, vec3(1.0), 0.12); }
)glsl";

// The new picture as a relief, seen by a camera that starts beside the place the photo was taken from and moves to it: there every point lies
// exactly where it is in the flat picture. Shared by the relief, the grains that build it and the screen behind.
// Styles: 0 sand-sculpt, 1 spelled-out, 2 relief.
inline constexpr const char* kSubjectTimes = R"glsl(const ivec2 GRID = ivec2(960, 540);  // the grains
const float FOCUS = 1.7, HEIGHT = 0.34;  // of the camera and of the relief, in heights of the screen
// How far the camera still is from its place, 1..0.
float away(float t) { return 1.0 - (u_style == 0 ? ease(span(t, 0.36, 0.92)) : u_style == 1 ? ease(span(t, 0.16, 0.80)) : ease(span(t, -0.22, 0.97))); }
// How high a point stands out. Each layer (the subject, what is behind it) keeps to its own depth at their border, so nothing is stretched there.
float heightOf(vec2 p, bool subject, int taps) {
    float sum = 0.0, all = subject ? 0.0001 : 0.0004;  // (nothing of the background close by: far away)
    for (int i = 0; i < taps; i++) {
        float a = float(i) * PI / 3.0;
        vec2 q = clamp(p + (i == 0 ? vec2(0.0) : vec2(cos(a) * u_res.y / u_res.x, sin(a)) * (i < 7 ? 0.014 : 0.04)), 0.0, 1.0);
        float m = textureLod(u_mask, q, 2.5).r;
        m = subject ? m : 1.0 - m;
        m *= m * m * m * (i < 7 ? 1.0 : 0.02);
        float d = depthAt(q, 1.5);
        if (subject) m *= 0.03 + d * d;  // the near side wins at an edge, so the edge does not fray
        sum += m * d;
        all += m;
    }
    float z = (sum / all - u_subject.z) * u_subject.w;
    return z / (1.0 + abs(z)) * HEIGHT;
}
vec2 mirrored(vec2 p) { return 1.0 - abs(1.0 - abs(p)); }  // the picture goes on beyond its edges, for a camera that looks past them
// Where a point of the picture is seen: x, y (0..1), how far (0..1), how large (1: as in the photo).
vec4 seen(vec2 p, float z, float t) {
    vec2 wide = vec2(u_res.x / u_res.y, 1.0);
    float a = away(t), side = u_subject.x < 0.5 ? 1.0 : -1.0;
    float yaw = side * a * (u_style == 0 ? 0.42 : u_style == 1 ? 0.3 : 0.6), pitch = a * (u_style == 2 ? -0.16 : 0.12);
    vec3 pivot = vec3((u_subject.xy - 0.5) * wide, 0.0), w = vec3((p - 0.5) * wide * (FOCUS - z) / FOCUS, z) - pivot;
    w.xz = vec2(w.x * cos(yaw) + w.z * sin(yaw), w.z * cos(yaw) - w.x * sin(yaw));
    w.yz = vec2(w.y * cos(pitch) + w.z * sin(pitch), w.z * cos(pitch) - w.y * sin(pitch));
    w += pivot * vec3(1.0 - 0.35 * a, 1.0, 1.0);
    w.z += a * (u_style == 2 ? 0.2 : 0.27);
    float k = FOCUS / max(FOCUS - w.z, 0.2);
    return vec4(w.xy * k / wide + 0.5, clamp(0.5 - w.z * 0.3, 0.0, 1.0), k);
}
float leaves(vec2 p, float h) {
    if (u_style == 1) return p.x * 0.17 + h * 0.05;
    vec2 d = abs(p - 0.5) * 2.0;
    return (1.0 - clamp(length(d) * 0.7071, 0.0, 1.0)) * 0.13 + h * 0.05;
}
// From, to. What is near is built first.
vec2 lands(vec2 p, float h, bool subject) {
    float far = 1.0 - depthAt(p, 3.0), from;
    if (u_style == 2) { from = far * 0.5 - 0.03 + h * 0.1 + noise(vec2(p.x * 9.0 + p.y * 5.0, p.y * 8.0 - p.x * 5.0)) * 0.05; return vec2(from, from + 0.17); }
    if (u_style == 1) from = subject ? 0.14 + p.x * 0.12 + h * 0.08 : 0.60 + abs(p.x - 0.5) * 0.1 + far * 0.04 + h * 0.07;
    else from = subject ? 0.28 + p.x * 0.05 + far * 0.05 + h * 0.07 : 0.62 + length(p - 0.5) * 0.15 + far * 0.05 + h * 0.05;
    return vec2(from, from + (subject ? 0.12 : 0.13) + h * 0.03);
}
uint grainAt(ivec2 cell) { return uint(cell.y * GRID.x + cell.x); }
)glsl";

// Behind the relief: the old picture where it has not left yet, else a dark stage, with the letters.
inline constexpr const char* kSubjectGrainBase = R"glsl(void main() {
    float t = u_progress;
    if (t >= 0.99) { frag = vec4(newAt(v_uv), 1.0); return; }
    ivec2 cell = ivec2(clamp(v_uv, 0.0, 0.99999) * vec2(GRID));
    if (u_style == 2) { frag = vec4(oldAt(v_uv) * (1.0 - 0.75 * ease(span(t, 0.0, 0.5))), 1.0); return; }
    if (t <= leaves((vec2(cell) + 0.5) / vec2(GRID), rnd(grainAt(cell), 1u))) { frag = vec4(oldAt(v_uv), 1.0); return; }
    vec3 colour = stage(ease(span(t, 0.2, 0.5))) * (1.0 - 0.5 * length(v_uv - 0.5));
    if (u_style == 1) {
        float shown = step(0.13 + v_uv.x * 0.2 + rnd(grainAt(cell), 5u) * 0.03, t) * step(t, 0.60 + abs(v_uv.x - 0.5) * 0.1 + rnd(grainAt(cell), 4u) * 0.08);
        float shine = 0.35 * exp(-pow((t - 0.16 - v_uv.x * 0.22) * 16.0, 2.0));
        colour = mix(colour, titleColour() + shine, letters(v_uv, u_titleBox.xy, 1.0) * shown);
    }
    frag = vec4(colour, 1.0);
}
)glsl";

// The relief: a grid of kReliefVertices without a buffer, once for what is behind the subject and once for the subject.
inline constexpr const char* kReliefVertex = R"glsl(flat out int v_layer;
const ivec2 PATCHES = ivec2(192, 108);
void main() {
    int patch_ = gl_VertexID / 6, k = gl_VertexID % 6;
    v_uv = vec2(ivec2(patch_ % PATCHES.x, patch_ / PATCHES.x) + ivec2(k == 1 || k == 2 || k == 4, k == 2 || k == 4 || k == 5)) / vec2(PATCHES) * 1.24 - 0.12;
    v_layer = gl_InstanceID;
    vec4 s = seen(v_uv, heightOf(mirrored(v_uv), v_layer == 1, 13), u_progress);
    if (v_layer == 0) s.z = min(s.z + 0.25 * textureLod(u_mask, mirrored(v_uv), 3.0).r, 0.999);  // never before the subject
    gl_Position = vec4(s.x * 2.0 - 1.0, 1.0 - s.y * 2.0, s.z * 2.0 - 1.0, 1.0) / s.w;
}
)glsl";
inline constexpr const char* kReliefFragment = R"glsl(flat in int v_layer;
void main() {
    vec2 p = mirrored(v_uv);
    float t = u_progress, c = cut(p), a = away(t);
    bool subject = v_layer == 1;
    vec2 tx = dFdx(v_uv) * u_res, ty = dFdy(v_uv) * u_res;
    if (subject ? c < 0.02 || outside(v_uv) : c > 0.6 && a < 0.01) discard;
    ivec2 cell = ivec2(clamp(p, 0.0, 0.99999) * vec2(GRID));
    uint id = grainAt(cell) + 7919u;
    vec3 colour = newAt(p);
    if (!subject && c > 0.6) {  // the camera sees a little behind the subject: there goes what is beside it
        vec2 e = vec2(0.012, 0.0), out_ = vec2(textureLod(u_mask, p - e.xy, 4.0).r - textureLod(u_mask, p + e.xy, 4.0).r, textureLod(u_mask, p - e.yx, 4.0).r - textureLod(u_mask, p + e.yx, 4.0).r);
        out_ = normalize(out_ + 0.00001) * 0.009 * (0.8 + 0.4 * rnd(id, 8u));
        for (int i = 0; i < 6 && cut(p) > 0.05; i++) p += out_;
        p = clamp(p + out_, 0.0, 1.0);
        colour = newAt(p) * 0.8;
    }
    float landed = t - lands(c > 0.6 ? p : (vec2(cell) + 0.5) / vec2(GRID), rnd(id, 1u), subject).y;
    if (!subject && c > 0.6) landed += 0.15 * rnd(id, 6u);  // (no grain flies to what the photo does not show)
    float steep = smoothstep(0.5, 0.2, abs(tx.x * ty.y - tx.y * ty.x));  // seen from the side: in its own shade, and dusty
    if (landed < 0.0) {
        float dawn = subject || u_style == 2 ? 0.0 : ease(span(t, 0.64, 0.88));  // the background is there faintly before its sand
        if (dawn <= 0.0) discard;
        frag = vec4(colour * 0.5, dawn);
        return;
    }
    float loose = u_style != 0 || !subject ? 0.0 : 0.3 * smoothstep(0.02, 0.3, a) * smoothstep(0.65, 0.35, a);  // the sand gives way while the camera moves
    if (rnd(id, 9u) < max(loose, steep * (subject ? 0.12 : 0.35))) discard;
    frag = vec4(colour * (1.0 - 0.4 * steep) * (1.0 + 0.5 * exp(-landed * 30.0) * step(0.001, a)), subject ? c : 1.0);
}
)glsl";

inline constexpr const char* kSubjectGrainVertex = R"glsl(
// A leaning cloud, a sheet with folds that drifts.
vec3 cloud(vec2 p, uint id, float t) {  // x, y, light
    float r = sqrt(rnd(id, 11u)), a = rnd(id, 12u) * 2.0 * PI;
    vec2 q = mix((p - 0.5) * 2.0, vec2(cos(a), sin(a)) * r, 0.7);
    float fold = sin(q.x * 5.2 + q.y * 1.7 + t * 3.0), fine = sin(q.x * 12.0 - q.y * 5.0 - t * 5.0);
    vec2 d = vec2(q.x * 0.45 + 0.03 * sin(q.y * 4.0 + t * 2.0), q.y * (0.29 + 0.06 * fold) + q.x * 0.17 + 0.05 * fold + 0.015 * fine);
    d += (vec2(rnd(id, 13u), rnd(id, 14u)) - 0.5) * 0.05 * (1.0 + 2.0 * step(0.93, rnd(id, 15u)));
    return vec3(0.5 + d, 1.0 + 0.4 * fold * q.y + 0.15 * fine);
}
vec2 inLetters(vec2 near, uint id, out float hit) {  // the first of a few random places that is on a letter
    vec2 to = u_titleBox.xy;
    hit = 0.0;
    for (uint i = 0u; i < 6u && hit < 0.5; i++) {
        to = u_titleBox.xy + (vec2(clamp(near.x + (rnd(id, 20u + i) - 0.5) * 0.12, 0.0, 1.0), rnd(id, 30u + i)) - 0.5) * u_titleBox.zw;
        hit = textureLod(u_title, to, 0.0).r;
    }
    return to;
}
void hide() { gl_Position = vec4(2.0, 2.0, 0.0, 1.0); }
void main() {
    gl_PointSize = 1.0;  // before any return: an off-screen grain without a size can be drawn at any size, which hung an AMD card
    v_uv = vec2(0.0);
    v_colour = vec4(0.0);
    float t = u_progress, light = 1.0, alpha = 1.0, tint = 0.0, size = 1.0, k;
    int count = GRID.x * GRID.y, i = gl_VertexID % count;
    bool fresh = gl_VertexID >= count;
    ivec2 cell = ivec2(i % GRID.x, i / GRID.x);
    uint id = grainAt(cell) + (fresh ? 7919u : 0u);
    vec2 p = (vec2(cell) + 0.5) / vec2(GRID), at;
    float h = rnd(id, 1u), h2 = rnd(id, 2u), h3 = rnd(id, 3u);
    if (!fresh) {
        float start = leaves(p, h);
        if (t <= start) { hide(); return; }
        if (u_style == 1) {
            k = (t - start) / 0.13;
            if (k >= 1.0) { hide(); return; }
            float hit;
            vec2 to = inLetters(p, id, hit);
            tint = smoothstep(0.35, 0.9, k) * step(0.5, hit);
            alpha = hit > 0.5 ? 1.0 : 1.0 - smoothstep(0.5, 0.9, k);
            at = mix(p, to, ease(k)) + vec2(sin(k * 6.0 + h2 * 6.3) * 0.5 - 0.5, sin(k * 5.0 + h * 6.3)) * vec2(u_res.y / u_res.x, 1.0) * 0.06 * sin(PI * k);
        } else {
            k = ease((t - start) / 0.2);
            if (h3 > 1.15 - 0.75 * k) { hide(); return; }  // where they crowd, fewer and larger ones look the same and cost half
            size = 1.0 + 0.4 * k;
            vec3 c = cloud(p, id, t);
            at = mix(p, c.xy, k);
            light = mix(1.0, c.z * (0.6 + 0.6 * h2), k);
            alpha = 1.0 - smoothstep(0.32 + h3 * 0.16, 0.38 + h3 * 0.16, t);
        }
        if (alpha < 0.004) { hide(); return; }
    } else {
        bool subject = cut(p) > 0.5;
        vec2 when = lands(p, h, subject);
        if (t <= when.x || t >= when.y) { hide(); return; }
        k = (t - when.x) / (when.y - when.x);
        vec4 home = seen(p, heightOf(p, subject, 7), t);
        vec2 from, round_ = vec2(u_res.y / u_res.x, 1.0), any_ = vec2(cos(h2 * 6.3), sin(h2 * 6.3)) * round_;
        if (u_style == 2) from = home.xy + (home.xy - 0.5) * (0.25 + 0.5 * h3) + any_ * 0.05;  // from the side of the viewer
        else if (u_style == 1 && subject) from = home.xy + vec2((h2 - 0.7) * 0.14, (0.5 - p.y) * 0.4 + (h3 - 0.5) * 0.25);
        else if (u_style == 1) {
            float hit;
            from = inLetters(p, id, hit);
            tint = 1.0 - smoothstep(0.05, 0.55, k);
        } else if (subject) { vec3 c = cloud(p, id, t); from = c.xy; light = mix(c.z, 1.0, k); }
        else from = home.xy + (home.xy - 0.5) * 0.22 + any_ * (0.03 + h3 * 0.09);
        at = mix(from, home.xy, easeOut(k)) + vec2(sin(k * 7.0 + h * 6.3), cos(k * 6.0 + h2 * 6.3)) * round_ * 0.025 * sin(PI * k);
        alpha = smoothstep(0.0, 0.25, k);
        light *= 1.0 + 0.4 * sin(PI * k);
        size = mix(1.0, home.w, k);
    }
    v_colour = vec4(mix(fresh ? newAt(p) : oldAt(p), titleColour(), tint) * light, alpha);
    gl_PointSize = clamp(max(u_res.x / float(GRID.x), u_res.y / float(GRID.y)) * size, 1.0, 16.0);
    gl_Position = vec4(at.x * 2.0 - 1.0, 1.0 - at.y * 2.0, 0.0, 1.0);
}
)glsl";
inline constexpr const char* kSubjectGrainFragment = "in vec4 v_colour;\nvoid main() { frag = v_colour; }\n";

// The subject of the old picture crumbles and the wind takes it (an idea of the user's, after a film). Styles: 3 snap (the new picture is behind the
// old one, the crumbling spreads from the subject and uncovers it), 4 snap-form (the old background stays; out of the dust the new subject forms in
// front of it, then its background comes).
inline constexpr const char* kSnap = R"glsl(uniform sampler2D u_maskOld;  // the cut-out of the old picture (one pixel: not known, then all of it is the subject)
uniform vec4 u_old;         // subjectSpread()
const ivec2 GRID = ivec2(960, 540);
bool known() { return textureSize(u_maskOld, 0).x > 1; }
float cutOld(vec2 p) { return !known() ? 1.0 : outside(p) ? 0.0 : smoothstep(0.25, 0.75, textureLod(u_maskOld, p, 0.0).r); }
vec2 wide() { return vec2(u_res.x / u_res.y, 1.0); }
float pieces(vec2 p) { vec2 q = p * wide(); return noise(q * 8.0) * 0.5 + noise(q * 22.0 + 9.0) * 0.3 + noise(q * 70.0 + 3.0) * 0.2 - 0.5; }
// When a place of the old picture comes off: the subject from the side the wind blows to, then what is around it.
float crumbles(vec2 p, bool subject) {
    if (subject) {
        vec2 d = clamp(0.5 + (p - u_old.xy) / (u_old.zw * 4.4), 0.0, 1.0);
        return max(0.01, 0.06 + 0.27 * ((1.0 - d.x) * 0.72 + d.y * 0.28) + 0.17 * pieces(p));
    }
    return max(0.01, 0.32 + 0.36 * min(length((p - u_old.xy) * wide()) / 1.2, 1.0) + 0.16 * pieces(p));
}
// Snap-form: when a place of the new subject, and of its background, has landed.
float forms(vec2 p) { return 0.47 + 0.16 * clamp(0.5 + (p.x - u_subject.x) * 1.6, 0.0, 1.0) + 0.12 * pieces(p); }
float arrives(vec2 p) { return 0.72 + 0.17 * min(length((p - u_subject.xy) * wide()) / 1.2, 1.0) + 0.09 * pieces(p); }
vec3 ash(vec3 c) { return mix(vec3(dot(c, LUMA)), c, 0.25) * vec3(0.66, 0.60, 0.56) + 0.03; }
)glsl";
inline constexpr const char* kSnapBase = R"glsl(// What is behind the old subject: the colours around it, drawn inwards.
vec3 filled(vec2 p) {
    vec3 sum = vec3(0.0);
    float all = 0.0, turn = hash(floor(p * vec2(GRID))) * 0.5;
    for (int i = 0; i < 12; i++) {
        float a = (float(i) + turn) * PI / 6.0, r = 0.012;
        for (int j = 0; j < 10; j++, r *= 1.42) {
            vec2 q = p + vec2(cos(a), sin(a)) / wide() * r;
            if (outside(q)) break;
            if (textureLod(u_maskOld, q, 2.0).r > 0.06) continue;
            sum += oldAt(q) / (r * r);
            all += 1.0 / (r * r);
            break;
        }
    }
    return all > 0.0 ? sum / all * 0.92 : stage(0.0);
}
void main() {
    float t = u_progress;
    if (t <= 0.0) { frag = vec4(oldAt(v_uv), 1.0); return; }
    if (t >= 0.99) { frag = vec4(newAt(v_uv), 1.0); return; }
    vec2 p = (floor(v_uv * vec2(GRID)) + 0.5) / vec2(GRID);
    bool subject = cutOld(v_uv) > 0.35;
    float age = u_style == 4 && !subject ? -1.0 : t - crumbles(p, subject);
    float back = u_style == 4 ? t - arrives(p) : -1.0, front = u_style == 4 ? t - forms(p) : -1.0, shown = front >= 0.0 ? cut(v_uv) : 0.0;
    vec3 colour = oldAt(v_uv);
    if (back >= 0.0 || shown >= 1.0) colour = vec3(0.0);  // (covered below)
    else if (age < 0.0) colour = mix(colour, ash(colour) * 0.75, 0.8 * smoothstep(-0.05, 0.0, age));  // it dries out first
    else if (u_style == 3) colour = newAt(v_uv) * mix(0.5, 1.0, ease(age / 0.16));               // in the shade of the dust
    else colour = known() ? filled(v_uv) : stage(1.0);
    if (back >= 0.0) colour = newAt(v_uv) * (1.0 + 0.5 * exp(-back * 40.0) * step(t, 0.97));
    else if (front >= 0.0) colour = mix(colour, newAt(v_uv) * (1.0 + 0.6 * exp(-front * 30.0)), shown);
    frag = vec4(colour, 1.0);
}
)glsl";
inline constexpr const char* kSnapDust = R"glsl(void hide() { gl_Position = vec4(2.0, 2.0, 0.0, 1.0); }
void main() {
    gl_PointSize = 1.0;  // (before any return, see above)
    v_uv = vec2(0.0);
    v_colour = vec4(0.0);
    float t = u_progress, k, alpha, size;
    int count = GRID.x * GRID.y, i = gl_VertexID % count;
    bool fresh = gl_VertexID >= count;
    ivec2 cell = ivec2(i % GRID.x, i / GRID.x), flake = cell / 6;
    uint id = uint(i) + (fresh ? 7919u : 0u), piece = uint(flake.y * 160 + flake.x) + 700001u;
    vec2 p = (vec2(cell) + 0.5) / vec2(GRID), at;
    float h = rnd(id, 1u), h2 = rnd(id, 2u), h3 = rnd(id, 3u), c = rnd(piece, 1u), c2 = rnd(piece, 2u), c3 = rnd(piece, 3u);
    vec3 colour;
    if (!fresh) {
        bool subject = cutOld(p) > 0.35;
        if (u_style == 4 && !subject) { hide(); return; }
        k = (t - crumbles(p, subject)) / (0.20 + 0.16 * c3);
        if (k <= 0.0 || k >= 1.0 || h > 1.5 - k) { hide(); return; }
        // A flake comes loose, turns, and falls apart while the wind takes it.
        vec2 middle = (vec2(flake) + 0.5) * 6.0 / vec2(GRID), d = (p - middle) * wide();
        float a = (c - 0.5) * 7.0 * k;
        d = mat2(cos(a), sin(a), -sin(a), cos(a)) * d * (1.0 + 2.5 * k * k);
        vec2 wind = vec2(0.40 + 0.35 * c2, -0.10 - 0.30 * c) * pow(k, 1.7);
        wind += vec2(sin(k * 5.0 + c * 6.3 + p.y * 9.0), cos(k * 4.0 + p.x * 11.0 + c2 * 3.0)) * 0.05 * k + (vec2(h2, h3) - 0.5) * 0.12 * k * k;
        at = middle + (d + wind) / wide();
        colour = oldAt(p);
        colour = mix(colour, ash(colour), min(1.0, 0.45 + k));
        alpha = 1.0 - smoothstep(0.5, 1.0, k);
        size = mix(1.25, 0.8, k);
    } else {
        if (u_style == 3) { hide(); return; }
        bool subject = cut(p) > 0.5;
        float end = subject ? forms(p) : arrives(p), lasts = subject ? 0.16 + 0.10 * h : 0.05 + 0.04 * h;
        k = (t - end + lasts) / lasts;
        if (k <= 0.0 || k >= 1.0) { hide(); return; }
        // The new subject comes out of the dust of the old one; its background is blown in from the side.
        vec2 from = subject ? u_old.xy + vec2(0.10 + 0.22 * (c2 - 0.3), -0.10 + 0.30 * (c - 0.5)) + (vec2(h2, h3) - 0.5) * vec2(0.24, 0.34) + (p - u_subject.xy) * 0.25
                            : p - vec2(0.05 + 0.10 * h2, (h3 - 0.5) * 0.06);
        at = mix(from, p, easeOut(k)) + vec2(sin(k * 6.0 + c * 6.3), cos(k * 5.0 + c2 * 6.3)) / wide() * 0.04 * sin(PI * k);
        colour = newAt(p);
        colour = mix(ash(colour), colour * 1.15, smoothstep(0.35, 1.0, k));
        alpha = smoothstep(0.0, 0.3, k);
        size = 1.05;
    }
    v_colour = vec4(colour, alpha);
    gl_PointSize = clamp(max(u_res.x / float(GRID.x), u_res.y / float(GRID.y)) * size, 1.0, 16.0);
    gl_Position = vec4(at.x * 2.0 - 1.0, 1.0 - at.y * 2.0, 0.0, 1.0);
}
)glsl";

// mask, title: it cannot play without. depth: it is nicer with. No source: the relief and the grains above, in that style; otherwise a shader for the whole
// screen. dust: with grains of its own over that, and with the cut-out of the old picture.
struct Subject { const char* name; int minMs; const char* fallback; bool mask, title, depth; int style; const char* source; const char* dust = nullptr; };
inline constexpr Subject kSubjects[] = {
    {"sand-sculpt", 2800, "sand-bloom", true, false, true, 0, nullptr},
    {"snap", 2800, "snap", false, false, false, 3, kSnapBase, kSnapDust},
    {"snap-form", 3200, "snap", true, false, false, 4, kSnapBase, kSnapDust},
    {"spelled-out", 3400, "sand-sculpt", true, true, true, 1, nullptr},
    {"papercut", 2700, "photo-cutout", true, false, false, -1, R"glsl(
// The new subject is stuck on with a white paper edge, the old picture is torn into strips that are pulled away, then the paper is gone.
float grown(vec2 p, float px) {  // the cut-out, `px` larger all round
    float m = cut(p);
    float soft = textureLod(u_mask, clamp(p, 0.0, 1.0), 5.0).r;  // (far from any edge there is nothing to look for)
    if (m > 0.99 || soft < 0.004) return m;
    for (int i = 0; i < 14; i++) {
        float a = float(i) * 2.0 * PI / 14.0;
        m = max(m, cut(p + vec2(cos(a), sin(a)) * px * (i % 2 == 0 ? 1.0 : 0.96) / u_res));
    }
    return m;
}
float tear(float x, float n) { return (noise(vec2(x * 9.0, n * 17.0)) - 0.5) * 0.03 + (noise(vec2(x * 60.0, n * 31.0)) - 0.5) * 0.008; }
void main() {
    float t = u_progress, unit = u_res.y / 1080.0;
    vec3 colour = newAt(v_uv);
    float dim = 1.0 - 0.3 * ease(span(t, 0.0, 0.25));
    for (int i = 4; i >= 0; i--) {  // the strips, the lowest one leaves first
        float n = float(i), start = 0.34 + (4.0 - n) * 0.075, pull = pow(span(t, start, start + 0.3), 2.2), moved = smoothstep(start - 0.08, start, t);
        vec2 q = v_uv + vec2((i % 2 == 0 ? 1.0 : -1.0) * pull * 1.2, -pull * 0.03 * (v_uv.x - 0.5));
        float top = i == 0 ? -1.0 : n / 5.0 + tear(q.x, n), bottom = i == 4 ? 2.0 : (n + 1.0) / 5.0 + tear(q.x, n + 1.0);
        float in_y = min(q.y - top, bottom - q.y), in_x = min(q.x, 1.0 - q.x);
        colour *= 1.0 - 0.45 * moved * step(0.0001, pull) * smoothstep(-0.018, 0.0, min(in_y, in_x));
        if (min(in_y, in_x) >= 0.0) colour = mix(oldAt(q) * dim, vec3(0.96, 0.95, 0.92) * (0.92 + 0.08 * hash(floor(q * u_res * 0.5))), smoothstep(0.0065, 0.0045, in_y) * moved);
    }
    float in_ = span(t, 0.04, 0.3), gone = ease(span(t, 0.8, 0.96)), lift = back(in_);
    if (in_ > 0.0) {
        float angle = (1.0 - lift) * 0.16 + 0.012 * (1.0 - gone) * (in_ < 1.0 ? lift : 1.0), scale = mix(0.86, 1.0, lift) + 0.015 * (1.0 - gone);
        vec2 d = (v_uv - vec2(0.5, 0.5 + (1.0 - lift) * 1.05)) * u_res;
        d = vec2(d.x * cos(angle) + d.y * sin(angle), d.y * cos(angle) - d.x * sin(angle)) / scale;
        vec2 p = d / u_res + 0.5;
        float border = 13.0 * unit * (1.0 - gone);
        colour *= 1.0 - 0.5 * (1.0 - gone) * grown(p - vec2(9.0, 16.0) * unit / u_res, border * 1.25);
        float paper = border > 0.3 ? grown(p, border) : 0.0;
        colour = mix(colour, vec3(0.97, 0.96, 0.94), paper * (1.0 - gone));
        colour = mix(colour, newAt(clamp(p, 0.0, 1.0)), cut(p));
    }
    frag = vec4(mix(colour, newAt(v_uv), ease(span(t, 0.95, 0.995))), 1.0);
}
)glsl"},
    {"cover", 2900, "crop-relay", true, false, false, -1, R"glsl(
// A magazine: the page comes up over the old picture, its subject in two colours with the name behind the head, then the photo takes the page.
void main() {
    float t = u_progress, up = ease(span(t, 0.02, 0.24)), full = ease(span(t, 0.66, 0.92)), colourIn = ease(span(t, 0.56, 0.76));
    vec3 paper = mix(vec3(0.95, 0.93, 0.89), u_accent, 0.16), ink = mix(vec3(0.09), u_accent * 0.35, 0.5);
    vec3 colour = oldAt(vec2(v_uv.x, min(v_uv.y + up * 0.12, 1.0))) * (1.0 - 0.45 * up);
    float page = 1.0 - up;
    colour *= 1.0 - 0.45 * smoothstep(page - 0.04, page, v_uv.y) * step(v_uv.y, page);
    if (v_uv.y >= page) {
        vec2 p = vec2(v_uv.x, v_uv.y - page), margin = vec2(0.03, 0.03 * u_res.x / u_res.y) * (1.0 - full);
        colour = paper;
        vec2 frame = abs(p - 0.5) - (0.5 - margin);
        float line = max(frame.x, frame.y), aa = fwidth(line);
        colour = mix(colour, ink, (1.0 - smoothstep(aa, 2.0 * aa, abs(line))) * (1.0 - full));
        float name = letters(p, vec2(0.5, 0.06 + u_titleBox.w * 0.55 + 0.05), 1.0) * ease(span(t, 0.2, 0.32));
        colour = mix(colour, mix(ink, u_accent, 0.75), name * (1.0 - full));
        // the background opens from the middle of the page
        float reach = full * 0.75, d = max(abs(p.x - 0.5), abs(p.y - 0.5) * 0.98);
        colour = mix(colour, newAt(p), smoothstep(reach + 0.002, reach - 0.002, d) * step(0.0001, full));
        float in_ = easeOut(span(t, 0.16, 0.44));
        vec2 q = vec2(p.x, p.y - (1.0 - in_) * 0.35);
        vec3 photo = newAt(clamp(q, 0.0, 1.0));
        float grey = smoothstep(0.02, 0.85, dot(photo, LUMA));
        vec3 print = mix(ink, mix(paper, vec3(1.0), 0.6), grey);
        colour = mix(colour, mix(print, photo, colourIn), cut(q) * smoothstep(0.0, 0.3, in_));
    }
    frag = vec4(mix(t <= 0.0 ? oldAt(v_uv) : colour, newAt(v_uv), ease(span(t, 0.93, 0.99))), 1.0);
}
)glsl"},
    {"topo-lines", 2700, "ripple", true, false, false, -1, R"glsl(
// A map: height lines grow outwards from the subject, and the picture fills in between them.
float height(vec2 p) {
    vec2 q = p * vec2(u_res.x / u_res.y, 1.0);
    return clamp(near(p) * 0.66 + noise(q * 3.0 + 5.0) * 0.27 + noise(q * 6.0) * 0.07, 0.0, 1.0);
}
void main() {
    float t = u_progress;
    float h = height(v_uv), front = 1.0 - span(t, 0.04, 0.5) * 1.12, fill = 1.0 - span(t, 0.34, 0.9) * 1.15;
    float lines = h * 16.0, w = max(fwidth(lines), 0.0001), d = abs(fract(lines) - 0.5);
    float line = 1.0 - smoothstep(0.9 * w, 1.9 * w, 0.5 - d), level = (floor(lines + 0.5)) / 16.0;
    vec3 colour = oldAt(v_uv);
    float seen = smoothstep(front - 0.01, front + 0.05, h);
    colour = mix(colour, stage(1.0) * 1.2 + u_accent * 0.05 * h, seen * 0.94);
    float glow = exp(-pow((h - front) * 16.0, 2.0));
    colour += u_accent * line * seen * (0.55 + 0.8 * glow);
    float subject = cut(v_uv) * smoothstep(0.24, 0.42, t);
    colour = mix(colour, newAt(v_uv), subject);
    float shown = smoothstep(fill - 0.004, fill + 0.004, floor(lines) / 16.0);
    colour = mix(colour, newAt(v_uv), shown);
    colour += u_accent * line * shown * (1.0 - ease(span(t, 0.72, 0.94))) * 0.45 * (1.0 - subject);
    frag = vec4(mix(t <= 0.0 ? oldAt(v_uv) : colour, newAt(v_uv), ease(span(t, 0.9, 0.99))), 1.0);
}
)glsl"},
    {"orbit", 3000, "circle", true, false, false, -1, R"glsl(
// The old picture shrinks to a disc that goes round the new subject, behind it and before it; the background opens where it ends.
void main() {
    float t = u_progress, aspect = u_res.x / u_res.y;
    vec2 m = u_subject.xy, p = vec2(v_uv.x * aspect, v_uv.y), c = vec2(m.x * aspect, m.y);
    vec3 colour = stage(1.0) * 1.3;
    vec2 star = floor(v_uv * u_res / u_res.y * 90.0);
    colour += step(0.988, hash(star)) * smoothstep(0.4, 0.0, length(fract(v_uv * u_res / u_res.y * 90.0) - 0.5)) * 0.5 * hash(star + 9.0);
    float a = ease(span(t, 0.16, 0.76)) * 2.0 * PI, wide = 0.52;
    c.x = clamp(c.x, wide + 0.1, aspect - wide - 0.1);
    vec2 path = c + vec2(cos(a) * wide, sin(a) * 0.17);
    float ring = abs(length((p - c) / vec2(wide, 0.17)) - 1.0), ra = fwidth(ring), behind = step(p.y, c.y);
    float drawn = ease(span(t, 0.1, 0.3)) * (1.0 - ease(span(t, 0.7, 0.84)));
    float track = (1.0 - smoothstep(0.6 * ra, 1.8 * ra, ring)) * drawn;
    float shrink = ease(span(t, 0.0, 0.26)), open = ease(span(t, 0.72, 0.96));
    vec2 at = mix(vec2(aspect * 0.5, 0.5), path, shrink);
    float radius = mix(length(vec2(aspect, 1.0)) * 0.52, 0.1 * (1.0 + 0.35 * sin(a)), shrink), front = step(a, PI);
    vec2 d = p - at;
    float r = length(d), ea = fwidth(r), disc = 1.0 - smoothstep(radius - ea, radius + ea, r);
    vec2 q = vec2(0.5) + d / vec2(aspect, 1.0) * mix(1.0, 0.5 / max(radius, 0.001) * 0.98, shrink);
    vec3 planet = oldAt(clamp(q, 0.0, 1.0)) * mix(1.0, 0.45 + 0.75 * sqrt(max(0.0, 1.0 - r * r / (radius * radius))), shrink);
    float subject = cut(v_uv) * ease(span(t, 0.12, 0.34));
    colour = mix(colour, u_accent, track * 0.7 * behind);
    if (front < 0.5) colour = mix(colour, planet, disc);
    float grow = open * length(vec2(aspect, 1.0)) * 1.1;
    colour = mix(colour, newAt(v_uv), (1.0 - smoothstep(grow - 0.01, grow + 0.01, length(p - path))) * step(0.0001, open));
    colour = mix(colour, newAt(v_uv), subject);
    colour = mix(colour, u_accent, track * 0.7 * (1.0 - behind) * (1.0 - disc));
    if (front > 0.5) colour = mix(colour, planet, disc);
    frag = vec4(mix(t <= 0.0 ? oldAt(v_uv) : colour, newAt(v_uv), ease(span(t, 0.95, 0.995))), 1.0);
}
)glsl"},
    {"outline-type", 3100, "topo-lines", true, true, false, -1, R"glsl(
// Rows of the name in outline run past behind the subject; row by row the letters fill with the picture and grow until it is whole.
void main() {
    float t = u_progress, dark = ease(span(t, 0.0, 0.16));
    vec3 colour = mix(oldAt(v_uv), stage(1.0), dark);
    float lineH = min(u_titleBox.w * 0.62, 0.3), rows = ceil(1.0 / (lineH * 1.12)), rowH = 1.0 / rows, row = floor(v_uv.y * rows), way = mod(row, 2.0) * 2.0 - 1.0;
    float scale = rowH / 1.12 / u_titleBox.w, wide = (u_titleBox.z + 0.05) * scale;
    float x = v_uv.x + way * (t * 0.55 + (1.0 - easeOut(span(t, 0.03 + row * 0.02, 0.3 + row * 0.02))) * 1.1) + row * 0.37;
    vec2 p = vec2((fract(x / wide) - 0.5) * wide, (fract(v_uv.y * rows) - 0.5) * rowH);
    vec2 px = vec2(1.3) / u_res;
    float c = letters(p, vec2(0.0), scale), lo = c, hi = c;
    for (int i = 0; i < 8; i++) {
        float a = float(i) * PI / 4.0, s = letters(p + vec2(cos(a), sin(a)) * px, vec2(0.0), scale);
        lo = min(lo, s);
        hi = max(hi, s);
    }
    float filled = ease(span(t, 0.46 + row * 0.035, 0.62 + row * 0.035));
    colour = mix(colour, newAt(v_uv), c * filled);
    colour = mix(colour, titleColour(), clamp(hi - lo, 0.0, 1.0) * dark * (1.0 - filled * 0.6));
    float whole = ease(span(t, 0.7 + row * 0.02, 0.86 + row * 0.02));
    colour = mix(colour, newAt(v_uv), smoothstep(1.0 - whole - 0.02, 1.0 - whole + 0.02, 1.0 - abs(fract(v_uv.y * rows) - 0.5) * 2.0) * step(0.0001, whole));
    colour = mix(colour, newAt(v_uv), cut(v_uv) * ease(span(t, 0.2, 0.4)));
    frag = vec4(mix(colour, newAt(v_uv), ease(span(t, 0.95, 0.995))), 1.0);
}
)glsl"},
    {"relief", 2200, "relief", false, false, true, 2, nullptr},
    {"sand-wave", 2500, "sand-wave", false, false, true, -1, R"glsl(
// A wave of sand goes up the screen and leaves the new picture behind. What is near in it is reached first, so the crest follows its shapes.
float reached(vec2 p) {  // when, 0..1
    float x = p.x * u_res.x / u_res.y, d = mix(depthAt(p, 2.0), depthAt(p, 6.0), 0.35);
    float swell = noise(vec2(x * 1.4 + 3.0, p.y * 1.2)) * 0.10 + noise(vec2(x * 5.0, p.y * 4.0 + 9.0)) * 0.03;
    return (1.0 - p.y) * 0.54 + (1.0 - d) * 0.33 + swell - 0.04;
}
void main() {
    float t = u_progress, front = mix(t, ease(t), 0.3) * 1.07, THICK = 0.13;
    vec2 cell = floor(v_uv * u_res / max(u_res.y / 540.0, 1.0));
    float a = hash(cell), b = hash(cell + 77.0), c = hash(cell + 191.0), d = front - reached(v_uv);
    if (t <= 0.0) { frag = vec4(oldAt(v_uv), 1.0); return; }
    vec3 colour = d < 0.0 ? oldAt(v_uv) : newAt(v_uv);
    vec2 stray = (vec2(a, b) - 0.5) * vec2(0.03, 0.05);
    vec3 tone = mix(oldAt(clamp(v_uv + stray, 0.0, 1.0)), newAt(clamp(v_uv + stray, 0.0, 1.0)), 0.35 + 0.5 * step(c, d / THICK));
    float lum = dot(tone, LUMA);
    vec3 sand = mix(vec3(lum), tone, 0.6) * 0.8 + 0.2 + 0.18 * a;
    if (d < 0.0) {
        colour *= 1.0 - 0.5 * exp(d * 45.0);  // the shadow before the wave
        // loose grains fly off the crest: two sheets of them that move at their own pace
        for (int i = 0; i < 2; i++) {
            vec2 q = v_uv * u_res / max(u_res.y / 540.0, 1.0) + vec2(sin(t * 9.0 + v_uv.x * 20.0) * 4.0 + float(i) * 13.0, t * (170.0 + 120.0 * float(i)));
            float e = front - reached(v_uv + vec2(0.0, 0.004)), chance = 0.55 * exp(e * 70.0) * smoothstep(0.35, 0.8, noise(vec2(v_uv.x * 14.0 + float(i) * 7.0, t * 7.0)));
            if (hash(floor(q)) < chance) colour = sand * 1.1;
        }
    } else if (d < THICK) {
        float k = d / THICK;
        sand *= mix(0.35, 1.0, smoothstep(0.0, 0.22, k));                                   // the crest is round: dark, then in the light
        sand *= 1.0 - 0.45 * smoothstep(0.3, 0.42, k + (a - 0.5) * 0.16) * smoothstep(0.75, 0.6, k);  // a fold in its shade
        float hole = 0.32 * smoothstep(0.08, 0.5, k);
        colour = mix(sand, colour * (1.0 - 0.3 * (1.0 - k)), step(b * 0.62 + 0.36, k));
        if (hash(cell + vec2(0.0, floor(t * 60.0)) + 401.0) < hole * (1.0 - smoothstep(0.6, 1.0, k))) colour *= 0.22;
    }
    frag = vec4(colour, 1.0);
}
)glsl"},
};

inline const Subject* subjectEffect(std::string_view kind) {
    for (const Subject& s : kSubjects) if (kind == s.name) return &s;
    return nullptr;
}
// How long a transition of the graphics card has to last at least, or -1: not one of these.
inline int transitionMinMs(std::string_view kind) {
    const Subject* s = subjectEffect(kind);
    return s ? s->minMs : effectMinMs(kind);
}
// What can really play: the asked transition, or the one that stands in for it without a cut-out or a title.
inline std::string_view playable(std::string_view kind, bool mask, bool title) {
    for (int i = 0; i < 3; i++) {
        const Subject* s = subjectEffect(kind);
        if (!s || ((mask || !s->mask) && (title || !s->title))) break;
        kind = s->fallback;
    }
    return kind;
}
inline std::string subjectFragment(const Subject& s) {
    if (s.dust) return effectFragment((std::string(kSubjectPrelude) + kSnap).c_str(), s.source);
    return s.source ? effectFragment(kSubjectPrelude, s.source) : effectFragment((std::string(kSubjectPrelude) + kSubjectTimes).c_str(), kSubjectGrainBase);
}
inline std::string subjectVertex(const char* extra, const char* source, const char* shared = kSubjectTimes) {
    return std::string("#version 300 es\nprecision highp float;\nprecision highp int;\nuniform sampler2D u_tex_old;\nuniform sampler2D u_tex_new;\nuniform float u_progress;\n"
                       "uniform vec2 u_res;\nuniform int u_style;\nuniform vec3 u_accent;\nout vec2 v_uv;\n") + extra + kSubjectPrelude + shared + source;
}
inline std::string subjectGrainVertex() { return subjectVertex("out vec4 v_colour;\n", kSubjectGrainVertex); }
inline std::string subjectDustVertex(const Subject& s) { return subjectVertex("out vec4 v_colour;\n", s.dust, kSnap); }
inline std::string subjectGrainFragment() { return effectFragment("", kSubjectGrainFragment, true); }
inline std::string reliefVertex() { return subjectVertex("", kReliefVertex); }
inline std::string reliefFragment() { return effectFragment((std::string(kSubjectPrelude) + kSubjectTimes).c_str(), kReliefFragment, true); }
// What to draw at a moment, in this order: the old picture's grains, the relief (kReliefVertices, two layers; not with dust), the new picture's grains.
inline constexpr int kSubjectGrains = 960 * 540, kReliefVertices = 192 * 108 * 6;
struct SubjectParts { bool old, fresh; };
inline SubjectParts subjectParts(const Subject& s, float t) {
    constexpr float gone[] = {0.54f, 0.36f, 0.f, 0.99f, 0.79f}, from[] = {0.28f, 0.14f, 0.f, 1.f, 0.14f};
    return {t > 0 && t < gone[s.style], t > from[s.style] && t < 0.99f};
}

}  // namespace wallpaper
