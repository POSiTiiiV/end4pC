#pragma once
// The pad as distances. 1 = about 1 cm; x right, y up, z out of the front. Outline, letters and sizes come from gamepad3d.cpp.
constexpr const char* kPadVertex = R"(#version 300 es
out vec2 v;
void main() { v = vec2(gl_VertexID == 1 ? 3.0 : -1.0, gl_VertexID == 2 ? 3.0 : -1.0); gl_Position = vec4(v, 0.0, 1.0); }
)";
constexpr const char* kPadFragment = R"(#version 300 es
precision highp float;
precision highp sampler2D;
in vec2 v;
out vec4 color;
uniform sampler2D outline, decals;
uniform mat3 turn;
uniform vec2 aspect;
uniform float zoom, pixel;
uniform vec4 stick[2];      // x, y, and how far it leans
uniform vec2 stickIn;
uniform vec4 face[4];       // x, y, radius, pressed
uniform vec4 small[5];      // x, y, half width, half height (0: none)
uniform float smallIn[5];
uniform vec4 dpad;          // x, y, length of an arm, half its width
uniform vec2 dpadLean;
uniform vec4 dpadIn;        // up, down, left, right
uniform float dpadSplit;    // four keys instead of a cross
uniform vec4 touch;         // the touchpad: x, y, half sizes (0: none)
uniform vec4 home;          // x, y, radius, pressed
uniform vec4 ring;          // the quarters of the ring (x < 0: no ring)
uniform vec2 shoulder;      // from, to (x)
uniform vec4 pull;          // LB, RB, LT, RT
uniform vec4 depth;         // front, back in the middle, back of the grips, rounding
uniform vec3 cBody, cKey, cStick, cDpad, cFace[4], cShoulder, accent, cBar;
uniform vec2 finish;        // roughness 0..1, light bar

float skip;  // how far it is at least to a part that was left out: a step may not be longer, but it is no surface
float smin(float a, float b, float k) { float h = max(k - abs(a - b), 0.0) / k; return min(a, b) - h * h * k * 0.25; }
float smax(float a, float b, float k) { return -smin(-a, -b, k); }
float box(vec3 p, vec3 b, float r) { vec3 q = abs(p) - b + r; return length(max(q, 0.0)) + min(max(q.x, max(q.y, q.z)), 0.0) - r; }
float disc(vec3 p, float r, float h, float e) { vec2 q = vec2(length(p.xy) - r, abs(p.z) - h) + e; return length(max(q, 0.0)) + min(max(q.x, q.y), 0.0) - e; }
float slab(float d, float z, float h, float e) { vec2 q = vec2(d, abs(z) - h) + e; return length(max(q, 0.0)) + min(max(q.x, q.y), 0.0) - e; }
float pill(vec2 p, vec2 h) { float r = min(h.x, h.y); vec2 q = abs(p) - h + r; return length(max(q, 0.0)) + min(max(q.x, q.y), 0.0) - r; }
float cross2(vec2 p, float l, float w) { p = abs(p); p = p.y > p.x ? p.yx : p; vec2 q = p - vec2(l, w); float k = max(q.y, q.x); vec2 m = k > 0.0 ? q : vec2(w - p.x, -k); return sign(k) * length(max(m, 0.0)); }
float edge(vec2 p) { vec2 q = abs(p) - 7.9; return texture(outline, p / 16.0 + 0.5).r + length(max(q, 0.0)); }

float body(vec3 p, float e) {
    // The grips reach further back, and their ends bend away from the front.
    float x = abs(p.x), grip = smoothstep(2.4, 4.6, x) * smoothstep(3.6, -1.5, p.y), low = smoothstep(-1.2, -5.0, p.y);
    float front = depth.x - 0.55 * low - 0.10 * smoothstep(3.0, 6.2, x), back = mix(depth.y, depth.z, grip) - 0.35 * low;
    float mid = (front + back) * 0.5, h = (front - back) * 0.5;
    return slab(e, p.z - mid, h, depth.w) * 0.86;
}
vec3 lean(vec3 p, vec4 s, float push, float z0) {
    p -= vec3(s.xy, z0 - push * 0.14);
    vec2 a = s.zw * 0.36;
    p.xz = mat2(cos(a.x), sin(a.x), -sin(a.x), cos(a.x)) * p.xz;
    p.yz = mat2(cos(a.y), sin(a.y), -sin(a.y), cos(a.y)) * p.yz;
    return p;
}
// x: distance, y: what it is
//  1 body, 2 collar of a stick, 3 stick, 4 stem, 10.. face keys, 20.. small keys, 30 D-pad, 40 touchpad, 50 home, 51 ring, 60.. LB RB LT RT, 70 inside
vec2 near(vec2 a, float d, float m) { return d < a.x ? vec2(d, m) : a; }
vec2 map(vec3 p) {
    skip = 1e3;
    float e = edge(p.xy);
    vec2 r = vec2(body(p, e), 1.0);
    float top = depth.x;
    if (p.z > top - 0.8) {
        for (int i = 0; i < 2; i++) {  // the swell around a stick, its hole, the stick
            vec2 q = p.xy - stick[i].xy;
            float l = length(q);
            if (l > 1.7) { skip = min(skip, l - 1.5); continue; }
            r.x = smin(r.x, max(disc(p - vec3(stick[i].xy, top - 0.15), 1.06, 0.30, 0.16), -(l - 0.88)), 0.28);
            float hole = max(l - 0.88, top - 0.55 - p.z);
            if (-hole > r.x) r = vec2(-hole, 70.0);
            vec3 s = lean(p, stick[i], stickIn[i], top - 0.6);
            r = near(r, max(length(s - vec3(0, 0, -0.35)) - 0.84, -(s.z + 0.3)), 4.0);
            r = near(r, disc(s - vec3(0, 0, 0.75), 0.36, 0.55, 0.05), 4.0);
            float a = atan(s.y, s.x), sl = length(s.xy), knurl = 0.014 * cos(a * 46.0) * smoothstep(0.62, 0.72, sl);
            float cap = disc(s - vec3(0, 0, 1.40), 0.80 + knurl, 0.17, 0.14);
            cap = smax(cap, -(length(s - vec3(0, 0, 2.62)) - 1.16), 0.08);  // the dish
            r = near(r, cap * 0.9, 3.0);
        }
        for (int i = 0; i < 4; i++) {
            vec3 q = p - vec3(face[i].xy, top + 0.06 - 0.17 * face[i].w);
            float l = length(q.xy);
            if (l < face[i].z + 0.5) {
                float gap = max(l - face[i].z - 0.045, top - 0.3 - p.z);
                if (-gap > r.x) r = vec2(-gap, 70.0);
                float k = disc(q, face[i].z, 0.24, 0.10);
                r = near(r, smax(k, length(q - vec3(0, 0, -2.0)) - 2.235, 0.04), 10.0 + float(i));
            } else skip = min(skip, l - face[i].z - 0.2);
        }
        for (int i = 0; i < 5; i++) {
            if (small[i].w <= 0.0) continue;
            vec3 q = p - vec3(small[i].xy, top + 0.03 - 0.09 * smallIn[i]);
            float d = pill(q.xy, small[i].zw);
            if (d < 0.4) {
                float gap = max(d - 0.035, top - 0.2 - p.z);
                if (-gap > r.x) r = vec2(-gap, 70.0);
                r = near(r, slab(d, q.z, 0.10, 0.05), 20.0 + float(i));
            } else skip = min(skip, d - 0.15);
        }
        vec3 q = p - vec3(dpad.xy, top + 0.07);
        q.z += dot(q.xy, dpadLean) * 0.11 + 0.05 * max(abs(dpadLean.x), abs(dpadLean.y));
        float l = max(abs(q.x), abs(q.y));
        if (l < dpad.z + 0.6) {
            if (dpadSplit < 0.5) {
                float d = cross2(q.xy, dpad.z - 0.07, dpad.w - 0.07) - 0.07;
                float gap = max(d - 0.05, top - 0.3 - p.z);
                if (-gap > r.x) r = vec2(-gap, 70.0);
                float dish = 0.16 * exp(-dot(q.xy, q.xy) * 1.5);
                r = near(r, slab(d, q.z + dish, 0.24, 0.07) * 0.85, 30.0);
            } else {
                vec2 f = abs(q.xy);
                bool side = f.x > f.y;
                vec2 w = side ? vec2(f.x, q.y) : vec2(f.y, q.x);
                float in1 = side ? (q.x > 0.0 ? dpadIn.w : dpadIn.z) : (q.y > 0.0 ? dpadIn.x : dpadIn.y);
                float d = max(pill(w - vec2(dpad.z * 0.66, 0.0), vec2(dpad.z * 0.34, dpad.w)), (abs(w.y) - w.x + 0.16) * 0.707);
                r = near(r, slab(d, p.z - top - 0.05 + 0.12 * in1, 0.16, 0.06) * 0.85, 30.0);
            }
        } else skip = min(skip, l - dpad.z - 0.3);
        if (touch.z > 0.0) {
            vec2 tq = abs(p.xy - touch.xy) - touch.zw + 0.22;
            float d = length(max(tq, 0.0)) + min(max(tq.x, tq.y), 0.0) - 0.22;
            float groove = max(abs(d) - 0.03, top - 0.06 - p.z);
            if (-groove > r.x) r = vec2(-groove, 70.0);
            if (d < 0.0 && r.y == 1.0) r.y = 40.0;
        }
        vec3 hq = p - vec3(home.xy, top + 0.03 - 0.10 * home.w);
        float hl = length(hq.xy);
        if (hl < home.z + 0.5) {
            if (ring.x >= 0.0) r = near(r, max(abs(hl - home.z - 0.09) - 0.075, abs(p.z - top) - 0.05) - 0.01, 51.0);
            else { float gap = max(hl - home.z - 0.035, top - 0.2 - p.z); if (-gap > r.x) r = vec2(-gap, 70.0); }
            r = near(r, disc(hq, home.z, 0.11, 0.05), 50.0);
        } else skip = min(skip, hl - home.z - 0.3);
    }
    if (p.y > 0.8 && p.z < top && e < 1.6) {  // bumpers and triggers follow the upper edge
        float s = p.x < 0.0 ? 0.0 : 1.0, x = abs(p.x), mid = (shoulder.x + shoulder.y) * 0.5, half_ = (shoulder.y - shoulder.x) * 0.5;
        float bIn = s < 0.5 ? pull.x : pull.y, tIn = s < 0.5 ? pull.z : pull.w;
        float across = abs(x - mid) - half_;
        vec2 q = vec2(across, abs(p.z + 0.35) - 0.55);
        float b = max(max(q.x, q.y), e - 0.17 + 0.11 * bIn);
        b = smax(smax(b, e - 0.17 + 0.11 * bIn, 0.16), 0.8 - p.y, 0.1);
        float groove = max(max(q.x, q.y) - 0.05, -e - 0.10);
        if (-groove > r.x && groove < 0.0) r = vec2(-groove, 70.0);
        r = near(r, b * 0.8, 60.0 + s);
        // the trigger turns around its upper end and has a lip at the back
        vec2 yz = vec2(p.y - 2.5, p.z + 1.1);
        float a = 0.26 * tIn;
        yz = mat2(cos(a), sin(a), -sin(a), cos(a)) * yz;
        float te = e + (p.y - 2.5 - yz.x) * -0.9, z = yz.y - 1.1 + 1.1;
        float lip = 0.12 + 0.34 * smoothstep(-0.9, -2.0, z) - 0.20 * tIn;
        float narrow = across + 0.10 + 0.34 * smoothstep(-0.6, -2.0, z);
        float t = smax(smax(narrow, abs(z + 1.02) - 0.98, 0.35), e - lip, 0.22);
        t = smax(t, 0.9 - p.y, 0.1);
        float g2 = max(max(narrow - 0.07, abs(z + 1.02) - 1.04), -e - 0.14);
        if (-g2 > r.x && g2 < 0.0) r = vec2(-g2, 70.0);
        r = near(r, t * 0.7, 62.0 + s);
    }
    return r;
}
vec3 normal(vec3 p) {
    const vec2 k = vec2(1, -1) * 0.006;
    return normalize(k.xyy * map(p + k.xyy).x + k.yyx * map(p + k.yyx).x + k.yxy * map(p + k.yxy).x + k.xxx * map(p + k.xxx).x);
}
vec2 enter(vec3 o, vec3 d, vec3 lo, vec3 hi) { vec3 a = (lo - o) / d, b = (hi - o) / d, n = min(a, b), f = max(a, b); return vec2(max(n.x, max(n.y, n.z)), min(f.x, min(f.y, f.z))); }
float shade(vec3 o, vec3 d) {
    float r = 1.0, t = 0.05;
    for (int i = 0; i < 20; i++) {
        float h = map(o + d * t).x;
        r = min(r, 5.0 * h / t);
        t += clamp(min(h, skip), 0.05, 0.22);
        if (r < 0.02 || t > 3.0) break;
    }
    r = clamp(r, 0.0, 1.0);
    return r * r * (3.0 - 2.0 * r);
}
float hollow(vec3 p, vec3 n) { float o = 0.0, w = 1.0; for (int i = 1; i <= 4; i++) { float h = 0.09 * float(i); o += (h - map(p + n * h).x) * w; w *= 0.7; } return clamp(1.0 - 1.5 * o, 0.0, 1.0); }

void main() {
    vec3 eye = turn * vec3(0.0, 0.0, 34.0), dir = normalize(turn * vec3(v * aspect * zoom, -34.0));
    vec2 span = enter(eye, dir, vec3(-7.0, -5.6, -4.6), vec3(7.0, 4.4, depth.x + 2.0));
    color = vec4(0.0);
    if (span.x > span.y) return;
    float t = span.x, closest = 1e3, px = pixel;
    vec2 hit = vec2(1e3, 0.0);
    for (int i = 0; i < 90; i++) {
        hit = map(eye + dir * t);
        closest = min(closest, hit.x);
        if (hit.x < 0.004 || t > span.y) break;
        t += min(hit.x, skip);
    }
    float cover = 1.0;
    if (hit.x >= 0.02) { cover = clamp(1.0 - closest / px, 0.0, 1.0); if (cover <= 0.0) return; }  // (a soft edge)
    vec3 p = eye + dir * t;
    if (hit.x >= 0.02) { color = vec4(cBody * 0.25, 1.0) * cover; return; }
    vec3 n = normal(p), base = cBody, glow = vec3(0.0);
    float m = hit.y, rough = finish.x, in1 = 0.0;
    vec2 at = p.xy;
    if (m < 1.5) { vec2 g = p.xy * 21.0; n = normalize(n + 0.016 * vec3(sin(g.x + sin(g.y * 1.3)), sin(g.y + sin(g.x * 1.7)), 0.0)); }  // (matt plastic)
    else if (m < 4.5) { base = m < 3.5 ? cStick : cStick * 0.8; vec2 d = p.xy; int i = distance(d, stick[0].xy) < distance(d, stick[1].xy) ? 0 : 1; in1 = m < 3.5 ? max(stickIn[i], 0.35 * length(stick[i].zw)) : 0.0; rough = 0.75; }
    else if (m < 19.5) { int i = int(m - 9.5); base = cFace[i]; in1 = face[i].w; rough = 0.34; }
    else if (m < 29.5) { int i = int(m - 19.5); base = cKey; in1 = smallIn[i]; rough = 0.45; }
    else if (m < 39.5) {
        vec2 q = p.xy - dpad.xy;
        base = cDpad; rough = 0.45;
        in1 = abs(q.x) > abs(q.y) ? (q.x > 0.0 ? dpadIn.w : dpadIn.z) * smoothstep(0.2, 0.45, abs(q.x)) : (q.y > 0.0 ? dpadIn.x : dpadIn.y) * smoothstep(0.2, 0.45, abs(q.y));
    }
    else if (m < 49.5) { base = cKey; rough = 0.5; }
    else if (m < 50.5) { base = cKey; in1 = home.w; rough = 0.3; }
    else if (m < 51.5) {
        vec2 q = p.xy - home.xy;
        float a = q.y > 0.0 ? (q.x < 0.0 ? ring.x : ring.y) : (q.x < 0.0 ? ring.z : ring.w);
        float cut = smoothstep(0.03, 0.06, min(abs(q.x), abs(q.y)));
        base = vec3(0.05);
        glow = vec3(1.0, 0.62, 0.10) * (0.10 + 1.5 * a) * cut;
    }
    else if (m < 65.5) { int i = int(m - 59.5); base = cShoulder; in1 = i == 0 ? pull.x : i == 1 ? pull.y : i == 2 ? pull.z : pull.w; rough = 0.42; }
    else base = vec3(0.012);
    if (n.z > 0.35 && m < 51.0 && m > 1.0 && (m < 2.0 || m > 9.0)) {  // letters and signs
        vec4 d = texture(decals, at / vec2(14.0, -10.0) + 0.5);
        base = mix(base, d.rgb / max(d.a, 0.01), d.a);
    }
    if (m < 1.5 && finish.y > 0.0) { float bar = smoothstep(0.05, 0.0, abs(edge(p.xy) + 0.02) - 0.10) * step(abs(p.x), 1.5) * step(1.0, p.y); glow += cBar * bar * 1.4 * step(abs(p.z + 0.55), 0.16); }
    base = mix(base, accent * 0.62, in1 * 0.8);
    glow += accent * in1 * 0.12;

    vec3 key = normalize(turn * vec3(-0.45, 0.75, 0.75)), fill = normalize(turn * vec3(0.8, 0.1, 0.55)), view = -dir;
    float ao = hollow(p, n), sh = shade(p + n * 0.03, key);
    float d1 = max(dot(n, key), 0.0) * sh, d2 = max(dot(n, fill), 0.0), sky = 0.5 + 0.5 * dot(n, normalize(turn * vec3(0.0, 1.0, 0.25)));
    float gloss = mix(90.0, 9.0, rough), spec = mix(0.50, 0.10, rough);
    vec3 h1 = normalize(key + view), h2 = normalize(fill + view);
    float s1 = pow(max(dot(n, h1), 0.0), gloss) * sh, s2 = pow(max(dot(n, h2), 0.0), gloss), rim = pow(1.0 - max(dot(n, view), 0.0), 3.5);
    vec3 c = base * (1.55 * d1 + 0.42 * d2 + 0.55 * sky * ao) + spec * (s1 + 0.35 * s2) * mix(vec3(1.0), base, 0.2) + rim * ao * 0.16 * (0.4 + base) + glow;
    c *= mix(0.55, 1.0, ao);
    c = c / (1.0 + 0.25 * c);
    color = vec4(pow(clamp(c, 0.0, 1.0), vec3(1.0 / 2.2)), 1.0);
}
)";
