// "Subject first" wallpaper transitions: the person or the object of the new picture arrives before its background. They need its cut-out
// (scripts/cutout.py makes it, once per picture); without one `fallback` plays. Tested by tests/wallpaper/test_effects.cpp and test_subject.cpp.
#pragma once

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "wallpaper_effects.h"

struct _cairo_surface;

namespace wallpaper {

// What a transition below needs besides the two pictures; both of their size, either may be null.
struct SubjectArt { _cairo_surface* mask = nullptr; _cairo_surface* title = nullptr; float titleBox[4]{}; };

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

inline constexpr const char* kSubjectPrelude = R"glsl(uniform sampler2D u_mask;   // the cut-out of the new picture
uniform sampler2D u_title;  // its name in white on black
uniform vec4 u_titleBox;    // where the letters are: middle, size (0: no title)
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
// How near the subject is, softly (the cut-out has smaller copies of itself: mipmaps).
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

// The grains: one for each cell of 1920x1080, first those of the old picture, then those of the new one (as in kSandVertex). Both shaders below
// share these times, so that the picture appears exactly where a grain has landed.
inline constexpr const char* kSubjectTimes = R"glsl(const ivec2 GRID = ivec2(1920, 1080);
float leaves(vec2 p, float h) {
    if (u_style == 1) return 0.02 + p.x * 0.27 + h * 0.05;
    vec2 d = abs(p - 0.5) * 2.0;
    return (1.0 - clamp(length(d) * 0.7071, 0.0, 1.0)) * 0.15 + h * 0.06;
}
vec2 lands(vec2 p, float h, bool subject) {  // from, to
    if (u_style == 1) return subject ? vec2(0.14 + p.x * 0.18 + h * 0.08, 0.24 + p.x * 0.2 + h * 0.08) : vec2(0.68 + p.x * 0.14 + h * 0.05, 0.78 + p.x * 0.14 + h * 0.05);
    return subject ? vec2(0.36 + h * 0.12, 0.54 + h * 0.1) : vec2(0.68 + h * 0.12, 0.82 + h * 0.13);
}
)glsl";

inline constexpr const char* kSubjectGrainBase = R"glsl(void main() {
    float t = u_progress;
    ivec2 cell = ivec2(clamp(v_uv, 0.0, 0.99999) * vec2(GRID));
    uint id = uint(cell.y * GRID.x + cell.x);
    vec2 p = (vec2(cell) + 0.5) / vec2(GRID);
    if (t <= leaves(p, rnd(id, 1u))) { frag = vec4(oldAt(v_uv), 1.0); return; }
    bool subject = cut(p) > 0.5;
    vec2 at = lands(p, rnd(id + 7919u, 1u), subject);
    if (!subject && t >= at.y) { frag = vec4(newAt(v_uv), 1.0); return; }
    vec3 colour = stage(ease(span(t, 0.2, 0.5))) * (1.0 - 0.5 * length(v_uv - 0.5));
    if (u_style == 1) {
        float shown = step(0.18 + v_uv.x * 0.32, t) * (1.0 - step(0.66 + v_uv.x * 0.14 + rnd(id, 4u) * 0.04, t));
        float shine = 0.35 * exp(-pow((t - 0.2 - v_uv.x * 0.32) * 16.0, 2.0));
        colour = mix(colour, titleColour() + shine, letters(v_uv, u_titleBox.xy, 1.0) * shown);
    }
    if (t >= at.y) colour = mix(colour, newAt(v_uv), cut(v_uv));
    frag = vec4(mix(colour, newAt(v_uv), ease(span(t, 0.95, 0.995))), 1.0);
}
)glsl";

inline constexpr const char* kSubjectGrainVertex = R"glsl(
// A leaning cloud with waves at its edge, that drifts.
vec2 cloud(vec2 p, uint id, float t) {
    float r = sqrt(rnd(id, 11u)), a = rnd(id, 12u) * 2.0 * PI;
    vec2 d = mix((p - 0.5) * 2.0, vec2(cos(a), sin(a)) * r, 0.75) * vec2(0.42, 0.24);
    d.y += d.x * 0.34 + sin(d.x * 11.0 + t * 5.0) * 0.035 + sin(d.x * 23.0 - t * 4.0) * 0.012;
    d += (vec2(rnd(id, 13u), rnd(id, 14u)) - 0.5) * 0.05;
    return (vec2(0.5) + d * (1.0 + 0.06 * sin(t * 6.0))) * u_res;
}
void hide() { gl_Position = vec4(2.0, 2.0, 0.0, 1.0); }
void main() {
    gl_PointSize = 1.0;  // before any return: an off-screen grain without a size can be drawn at any size, which hung an AMD card
    v_alpha = 0.0; v_bright = 1.0; v_mix = 0.0; v_uv = vec2(0.0); v_tint = 0.0;
    float t = u_progress;
    bool fresh = gl_VertexID >= GRID.x * GRID.y;
    int cell = gl_VertexID % (GRID.x * GRID.y);
    uint id = uint(cell) + (fresh ? 7919u : 0u);
    vec2 p = (vec2(float(cell % GRID.x), float(cell / GRID.x)) + 0.5) / vec2(GRID), home = p * u_res, from, to, at;
    float h = rnd(id, 1u), h2 = rnd(id, 2u), h3 = rnd(id, 3u), k;
    v_uv = p;
    if (!fresh) {
        float start = leaves(p, h);
        if (t <= start) { hide(); return; }
        if (u_style == 1) {  // into the letters: the first of a few random places that is one
            k = (t - start) / 0.17;
            if (k >= 1.0) { hide(); return; }
            to = vec2(p.x, u_titleBox.y);
            float hit = 0.0;
            for (uint i = 0u; i < 6u && hit < 0.5; i++) {
                to = u_titleBox.xy + (vec2(clamp(p.x + (rnd(id, 20u + i) - 0.5) * 0.12, 0.0, 1.0), rnd(id, 30u + i)) - 0.5) * u_titleBox.zw;
                hit = textureLod(u_title, to, 0.0).r;
            }
            v_tint = smoothstep(0.35, 0.9, k) * step(0.5, hit);
            v_alpha = hit > 0.5 ? 1.0 - smoothstep(0.75, 1.0, k) * cut(to) : 1.0 - smoothstep(0.5, 0.9, k);
            at = mix(home, to * u_res, ease(k));
            at += vec2(sin(k * 6.0 + h2 * 6.3) * 0.5 - 0.5, sin(k * 5.0 + h * 6.3)) * u_res.y * 0.06 * sin(PI * k);
        } else {
            k = ease((t - start) / 0.2);
            at = mix(home, cloud(p, id, t), k);
            v_bright = mix(1.0, 0.55 + 0.6 * h2, k);
            v_alpha = 1.0 - smoothstep(0.42 + h3 * 0.16, 0.5 + h3 * 0.16, t);
            if (v_alpha < 0.004) { hide(); return; }
        }
    } else {
        bool subject = cut(p) > 0.5;
        vec2 when = lands(p, h, subject);
        if (t <= when.x || t >= when.y) { hide(); return; }
        k = (t - when.x) / (when.y - when.x);
        if (u_style == 1) from = subject ? vec2(home.x + (h2 - 0.3) * u_res.x * 0.12, mix(home.y, u_titleBox.y * u_res.y, 0.35) + (h3 - 0.5) * u_res.y * 0.25)
                                         : vec2(home.x - (0.05 + h2 * 0.14) * u_res.x, mix(home.y, u_titleBox.y * u_res.y, 0.8) + (h3 - 0.5) * u_res.y * 0.12);
        else if (subject) from = cloud(p, id, t);
        else from = home + (home - u_res * 0.5) * 0.18 + vec2(cos(h2 * 6.3), sin(h2 * 6.3)) * u_res.y * (0.04 + h3 * 0.1);
        at = mix(from, home, easeOut(k));
        at += vec2(sin(k * 7.0 + h * 6.3), cos(k * 6.0 + h2 * 6.3)) * u_res.y * 0.025 * sin(PI * k);
        v_mix = 1.0;
        v_alpha = smoothstep(0.0, 0.25, k);
        v_bright = 1.0 + 0.35 * sin(PI * k);
    }
    vec2 size = u_res / vec2(GRID) * 1.15;
    gl_PointSize = min(max(size.x, size.y), 16.0);
    gl_Position = vec4(at.x / u_res.x * 2.0 - 1.0, 1.0 - at.y / u_res.y * 2.0, 0.0, 1.0);
}
)glsl";

inline constexpr const char* kSubjectGrainFragment = R"glsl(in float v_alpha;
in float v_bright;
in float v_mix;
in float v_tint;
void main() {
    if (v_alpha < 0.004) discard;
    vec2 p = clamp(v_uv + (gl_PointCoord - 0.5) * 1.15 / vec2(1920.0, 1080.0), 0.0, 1.0);
    frag = vec4(mix(v_mix > 0.5 ? newAt(p) : oldAt(p), titleColour(), v_tint) * v_bright, v_alpha);
}
)glsl";

// kGrain: drawn with the grains above (style 0, 1), otherwise a shader for the whole screen.
struct Subject { const char* name; int minMs; const char* fallback; bool mask, title; int style; const char* source; };
inline constexpr Subject kSubjects[] = {
    {"sand-sculpt", 4500, "sand-bloom", true, false, 0, nullptr},
    {"spelled-out", 5000, "sand-sculpt", true, true, 1, nullptr},
    {"papercut", 3200, "photo-cutout", true, false, -1, R"glsl(
// The new subject is stuck on with a white paper edge, the old picture is torn into strips that are pulled away, then the paper is gone.
float grown(vec2 p, float px) {  // the cut-out, `px` larger all round
    float m = cut(p);
    for (int i = 0; i < 20; i++) {
        float a = float(i) * 2.0 * PI / 20.0;
        m = max(m, max(cut(p + vec2(cos(a), sin(a)) * px / u_res), cut(p + vec2(cos(a), sin(a)) * px * 0.55 / u_res)));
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
    {"cover", 3400, "crop-relay", true, false, -1, R"glsl(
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
    {"topo-lines", 3200, "ripple", true, false, -1, R"glsl(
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
    {"orbit", 3600, "circle", true, false, -1, R"glsl(
// The old picture shrinks to a disc that goes round the new subject, behind it and before it; the background opens where it ends.
vec2 middle() {  // of the subject, from a coarse look at the cut-out
    vec3 sum = vec3(0.0001 * 0.5, 0.0001 * 0.5, 0.0001);
    for (int y = 0; y < 7; y++) for (int x = 0; x < 11; x++) {
        vec2 p = (vec2(float(x), float(y)) + 0.5) / vec2(11.0, 7.0);
        sum += vec3(p, 1.0) * cut(p);
    }
    return sum.xy / sum.z;
}
void main() {
    float t = u_progress, aspect = u_res.x / u_res.y;
    vec2 m = middle(), p = vec2(v_uv.x * aspect, v_uv.y), c = vec2(m.x * aspect, m.y);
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
    {"outline-type", 3800, "topo-lines", true, true, -1, R"glsl(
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
    {"sand-wave", 3400, "sand-wave", false, false, -1, R"glsl(
// A wave of sand goes up the screen; it follows the shapes of the new picture, and is ahead where the subject is.
void main() {
    float t = u_progress, aspect = u_res.x / u_res.y;
    float swell = (noise(vec2(v_uv.x * aspect * 1.3 + 3.0, t * 1.5)) - 0.5) * 0.3 + (noise(vec2(v_uv.x * aspect * 4.0, t * 3.0 + 9.0)) - 0.5) * 0.07;
    float edge = 1.28 - t * 1.62 + swell - near(v_uv) * 0.12, d = v_uv.y - edge, thick = 0.13;
    if (d <= 0.0) { frag = vec4(oldAt(v_uv) * (1.0 - 0.45 * smoothstep(-0.05, 0.0, d) * step(0.001, t)), 1.0); return; }
    vec3 colour = newAt(v_uv);
    float k = d / thick;
    if (k < 1.0) {
        vec2 cell = floor(v_uv * u_res / max(u_res.y / 720.0, 1.0));
        cell.y += floor(t * 260.0 * (0.5 + hash(vec2(cell.x, 3.0))));  // the grains run down the back of the wave
        float a = hash(cell), b = hash(cell + 77.0);
        vec3 grain = mix(oldAt(vec2(v_uv.x + (a - 0.5) * 0.02, clamp(edge - b * 0.09, 0.0, 1.0))), newAt(clamp(v_uv + (vec2(a, b) - 0.5) * vec2(0.02, 0.06), 0.0, 1.0)), step(1.0 - k, b));
        grain *= (0.62 + 0.75 * a) * (0.8 + 0.45 * sin(k * 9.0 + swell * 30.0) * (1.0 - k)) + 0.05;
        grain += 0.22 * exp(-k * 14.0);
        colour = mix(grain, colour, step(0.55 + 0.45 * a, k) * smoothstep(0.4, 1.0, k));
        colour *= 1.0 - 0.75 * step(0.86, b) * (1.0 - k);
    } else colour *= 1.0 - 0.3 * smoothstep(1.35, 1.0, k) * (1.0 - span(t, 0.85, 1.0));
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
    return s.source ? effectFragment(kSubjectPrelude, s.source) : effectFragment((std::string(kSubjectPrelude) + kSubjectTimes).c_str(), kSubjectGrainBase);
}
inline std::string subjectGrainFragment() { return effectFragment(kSubjectPrelude, kSubjectGrainFragment, true); }
inline std::string subjectGrainVertex() {
    return std::string("#version 300 es\nprecision highp float;\nprecision highp int;\nuniform sampler2D u_tex_old;\nuniform sampler2D u_tex_new;\nuniform float u_progress;\n"
                       "uniform vec2 u_res;\nuniform int u_style;\nuniform vec3 u_accent;\nout vec2 v_uv;\nout float v_alpha;\nout float v_bright;\nout float v_mix;\nout float v_tint;\n") +
           kSubjectPrelude + kSubjectTimes + kSubjectGrainVertex;
}
// The grains to draw: first the old picture's, then the new one's.
struct GrainRange { int first, count; };
inline GrainRange subjectGrains(const Subject& s, float t) {
    const bool old = s.style == 1 ? t < 0.55f : t < 0.7f, fresh = s.style == 1 ? t > 0.13f : t > 0.35f;
    return {old ? 0 : kGrains, (old + fresh) * kGrains};
}

}  // namespace wallpaper
