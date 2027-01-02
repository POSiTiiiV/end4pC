#include "gamepad3d.h"

#include <GLES3/gl3.h>
#include <cairo.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "egl_share.h"
#include "gamepad3d_shader.h"

namespace pad3d {
namespace {
struct P { float x, y; };
using Rgb = std::array<float, 3>;
struct Shape {
    std::vector<P> outline;             // the right half, from the middle of the top to the middle of the bottom
    P stick[2];
    P face;                             // the middle of the four keys
    float faceStep, faceR;
    std::array<float, 4> small[5];      // Back, Start, Capture, Turbo, one more: x, y, half width, half height
    std::array<float, 4> dpad;          // x, y, arm, half width
    bool split = false;
    std::array<float, 4> touch{};
    std::array<float, 3> home;          // x, y, radius
    bool ring = false;
    std::array<float, 2> shoulder;
    std::array<float, 4> depth;         // front, back in the middle, back of the grips, rounding
    Rgb body, key, stickC, dpadC, face4[4], ink[4], shoulderC;
    const char* letters;                // of A B X Y: "ABXY", "BAYX", "PS"
    float rough = 0.8f;
    float bar = 0;
};
constexpr Rgb grey(float v) { return {v, v, v * 1.02f}; }

// From the front view in the manual (1 = 100 pixels of it, the middle is HOME's column).
const std::vector<P> kBlitzOutline = {{0, 3.33f}, {1.4f, 3.36f}, {2.4f, 3.52f}, {3.4f, 3.50f}, {4.2f, 3.28f}, {4.75f, 2.75f}, {5.25f, 1.6f}, {5.75f, 0.0f}, {6.15f, -1.6f}, {6.35f, -3.0f}, {6.15f, -4.0f}, {5.65f, -4.55f}, {4.95f, -4.62f}, {4.25f, -4.1f}, {3.4f, -3.05f}, {2.85f, -2.45f}, {2.2f, -2.27f}, {1.1f, -2.27f}, {0, -2.27f}};
Shape shapeOf(Model m) {
    Shape s;
    switch (m) {
    case Blitz:
    case BlitzWhite: {
        s = {kBlitzOutline, {{-3.22f, 1.40f}, {1.67f, -0.60f}}, {3.24f, 1.41f}, 0.83f, 0.40f,
             {{{-1.27f, 2.32f, 0.20f, 0.36f}}, {{1.30f, 2.32f, 0.20f, 0.36f}}, {{0, 1.23f, 0.21f, 0.21f}}, {{0, 0.40f, 0.19f, 0.35f}}, {}}, {-1.73f, -0.66f, 1.05f, 0.36f}, false, {}, {0, 2.31f, 0.43f}, true, {2.75f, 4.72f}, {1.0f, -1.75f, -2.6f, 0.95f},
             grey(0.050f), grey(0.045f), grey(0.022f), grey(0.045f), {grey(0.045f), grey(0.045f), grey(0.045f), grey(0.045f)}, {grey(0.55f), grey(0.55f), grey(0.55f), grey(0.55f)}, grey(0.040f), "ABXY"};
        if (m == BlitzWhite) {
            s.body = {0.44f, 0.45f, 0.47f}; s.key = {0.20f, 0.21f, 0.22f}; s.stickC = {0.16f, 0.17f, 0.17f}; s.dpadC = {0.62f, 0.17f, 0.02f}; s.shoulderC = {0.62f, 0.17f, 0.02f};
            s.face4[0] = {0.06f, 0.42f, 0.10f}; s.face4[1] = {0.75f, 0.05f, 0.04f}; s.face4[2] = {0.03f, 0.16f, 0.72f}; s.face4[3] = {0.62f, 0.17f, 0.02f};
            for (Rgb& i : s.ink) i = grey(0.9f);
        }
        break;
    }
    case XboxPad:
        s = {{{0, 3.30f}, {1.3f, 3.34f}, {2.3f, 3.42f}, {3.3f, 3.30f}, {4.2f, 2.95f}, {4.9f, 2.2f}, {5.45f, 0.9f}, {5.95f, -0.8f}, {6.3f, -2.5f}, {6.25f, -3.7f}, {5.75f, -4.45f}, {5.0f, -4.45f}, {4.2f, -3.7f}, {3.35f, -2.7f}, {2.6f, -2.2f}, {1.6f, -2.1f}, {0, -2.1f}},
             {{-3.45f, 1.25f}, {1.72f, -0.75f}}, {3.45f, 1.28f}, 0.86f, 0.42f, {{{-0.95f, 1.15f, 0.24f, 0.24f}}, {{0.95f, 1.15f, 0.24f, 0.24f}}, {{0, 0.62f, 0.26f, 0.16f}}, {}, {}}, {-1.72f, -0.75f, 0.98f, 0.33f}, false, {}, {0, 2.35f, 0.48f}, false, {2.1f, 4.55f}, {1.0f, -1.7f, -2.6f, 0.95f},
             grey(0.030f), grey(0.045f), grey(0.022f), grey(0.030f), {grey(0.020f), grey(0.020f), grey(0.020f), grey(0.020f)}, {{{0.20f, 0.75f, 0.15f}}, {{0.90f, 0.10f, 0.08f}}, {{0.08f, 0.35f, 0.95f}}, {{0.98f, 0.65f, 0.05f}}}, grey(0.020f), "ABXY"};
        break;
    case DualShock:
        s = {{{0, 3.05f}, {1.7f, 3.05f}, {2.6f, 3.10f}, {3.6f, 3.15f}, {4.5f, 2.95f}, {5.1f, 2.3f}, {5.55f, 1.0f}, {6.0f, -0.9f}, {6.35f, -2.8f}, {6.2f, -4.1f}, {5.5f, -4.7f}, {4.7f, -4.3f}, {4.15f, -3.0f}, {3.6f, -1.9f}, {2.9f, -1.65f}, {2.2f, -1.75f}, {1.2f, -1.55f}, {0, -1.5f}},
             {{-1.85f, -0.75f}, {1.85f, -0.75f}}, {3.85f, 1.15f}, 0.85f, 0.40f, {{{-2.35f, 2.35f, 0.12f, 0.27f}}, {{2.35f, 2.35f, 0.12f, 0.27f}}, {}, {}, {}}, {-3.85f, 1.15f, 1.12f, 0.34f}, true, {0, 1.55f, 1.95f, 1.02f}, {0, -0.75f, 0.33f}, false, {3.0f, 4.75f}, {1.0f, -1.5f, -2.5f, 0.90f},
             grey(0.035f), grey(0.030f), grey(0.022f), grey(0.028f), {grey(0.022f), grey(0.022f), grey(0.022f), grey(0.022f)}, {{{0.35f, 0.60f, 0.95f}}, {{0.95f, 0.22f, 0.20f}}, {{0.90f, 0.42f, 0.70f}}, {{0.15f, 0.75f, 0.60f}}}, grey(0.022f), "PS"};
        s.bar = 1;
        break;
    default:
        s = {{{0, 3.10f}, {1.5f, 3.12f}, {2.8f, 3.25f}, {3.8f, 3.15f}, {4.7f, 2.7f}, {5.3f, 1.8f}, {5.7f, 0.4f}, {6.0f, -1.2f}, {6.15f, -2.8f}, {5.9f, -4.0f}, {5.2f, -4.5f}, {4.5f, -4.1f}, {3.75f, -3.0f}, {3.0f, -2.35f}, {2.0f, -2.2f}, {0, -2.2f}},
             {{-3.35f, 1.25f}, {1.75f, -0.65f}}, {3.40f, 1.25f}, 0.88f, 0.44f, {{{-1.55f, 2.05f, 0.21f, 0.21f}}, {{1.55f, 2.05f, 0.21f, 0.21f}}, {{-0.80f, 1.25f, 0.19f, 0.19f}}, {}, {}}, {-1.75f, -0.65f, 0.95f, 0.34f}, false, {}, {0.80f, 1.25f, 0.24f}, false, {2.3f, 4.75f}, {1.0f, -1.7f, -2.5f, 0.95f},
             grey(0.040f), grey(0.020f), grey(0.020f), grey(0.020f), {grey(0.020f), grey(0.020f), grey(0.020f), grey(0.020f)}, {grey(0.75f), grey(0.75f), grey(0.75f), grey(0.75f)}, grey(0.022f), "BAYX"};
        s.rough = 0.65f;
    }
    return s;
}

// The distance to the outline, 16 x 16 around the middle, a rounded line through its points.
constexpr int kGrid = 256;
std::vector<float> outlineField(const std::vector<P>& half) {
    std::vector<P> pts = half, line;
    for (size_t i = half.size() - 1; i-- > 1;) pts.push_back({-half[i].x, half[i].y});
    const size_t n = pts.size();
    for (size_t i = 0; i < n; i++) {
        const P a = pts[(i + n - 1) % n], b = pts[i], c = pts[(i + 1) % n], d = pts[(i + 2) % n];
        for (int k = 0; k < 6; k++) {
            const float t = static_cast<float>(k) / 6, t2 = t * t, t3 = t2 * t;
            const auto f = [&](float w, float x, float y, float z) { return 0.5f * (2 * x + (y - w) * t + (2 * w - 5 * x + 4 * y - z) * t2 + (3 * x - w - 3 * y + z) * t3); };
            line.push_back({f(a.x, b.x, c.x, d.x), f(a.y, b.y, c.y, d.y)});
        }
    }
    std::vector<float> out(static_cast<size_t>(kGrid) * kGrid);
    for (int y = 0; y < kGrid; y++)
        for (int x = 0; x < kGrid; x++) {
            const P p{(static_cast<float>(x) + 0.5f) / kGrid * 16 - 8, (static_cast<float>(y) + 0.5f) / kGrid * 16 - 8};
            float best = 1e9f;
            bool in = false;
            for (size_t i = 0, j = line.size() - 1; i < line.size(); j = i++) {
                const P a = line[j], b = line[i], e{b.x - a.x, b.y - a.y}, w{p.x - a.x, p.y - a.y};
                const float t = std::clamp((w.x * e.x + w.y * e.y) / (e.x * e.x + e.y * e.y), 0.0f, 1.0f), dx = w.x - e.x * t, dy = w.y - e.y * t;
                best = std::min(best, dx * dx + dy * dy);
                if ((a.y > p.y) != (b.y > p.y) && p.x < (b.x - a.x) * (p.y - a.y) / (b.y - a.y) + a.x) in = !in;
            }
            out[static_cast<size_t>(y) * kGrid + static_cast<size_t>(x)] = std::sqrt(best) * (in ? -1.0f : 1.0f);
        }
    return out;
}

constexpr int kDecalW = 1400, kDecalH = 1000;
cairo_surface_t* decals(const Shape& s, Model model) {
    cairo_surface_t* pic = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, kDecalW, kDecalH);
    cairo_t* c = cairo_create(pic);
    cairo_translate(c, kDecalW / 2.0, kDecalH / 2.0);
    cairo_scale(c, 100, 100);  // (y goes down here)
    cairo_set_line_cap(c, CAIRO_LINE_CAP_ROUND);
    cairo_set_line_join(c, CAIRO_LINE_JOIN_ROUND);
    const auto ink = [&](const Rgb& i) { cairo_set_source_rgb(c, i[0], i[1], i[2]); };
    const auto lines = [&](double x, double y, double size, std::initializer_list<std::initializer_list<P>> strokes) {
        for (const auto& stroke : strokes) {
            bool first = true;
            for (const P& p : stroke) { const double px = x + p.x * size, py = -y + p.y * size; if (first) cairo_move_to(c, px, py); else cairo_line_to(c, px, py); first = false; }
            cairo_stroke(c);
        }
    };
    const P at[4] = {{0, -1}, {1, 0}, {-1, 0}, {0, 1}};  // A below, B right, X left, Y above
    const std::string letters = s.letters;
    cairo_select_font_face(c, "Sans", CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_BOLD);
    for (int i = 0; i < 4; i++) {
        const double x = s.face.x + at[i].x * s.faceStep, y = s.face.y + at[i].y * s.faceStep, r = s.faceR * 0.46;
        ink(s.ink[i]);
        cairo_set_line_width(c, 0.055);
        if (letters == "PS") {
            if (i == 0) lines(x, y, r, {{{-1, -1}, {1, 1}}, {{1, -1}, {-1, 1}}});
            else if (i == 1) { cairo_arc(c, x, -y, r * 1.1, 0, 2 * M_PI); cairo_stroke(c); }
            else if (i == 2) { cairo_rectangle(c, x - r * 0.95, -y - r * 0.95, r * 1.9, r * 1.9); cairo_stroke(c); }
            else lines(x, y, r, {{{0, -1.15f}, {1.1f, 0.75f}, {-1.1f, 0.75f}, {0, -1.15f}}});
            continue;
        }
        const char t[2] = {letters[static_cast<size_t>(i)], 0};
        cairo_text_extents_t e;
        cairo_set_font_size(c, s.faceR * 1.15);
        cairo_text_extents(c, t, &e);
        cairo_move_to(c, x - e.width / 2 - e.x_bearing, -y - e.height / 2 - e.y_bearing);
        cairo_show_text(c, t);
    }
    const bool blitz = model == Blitz || model == BlitzWhite;
    ink(grey(model == BlitzWhite ? 0.8f : 0.5f));
    cairo_set_line_width(c, 0.035);
    if (blitz) {  // as printed: dots, lines, a ring, two arrows; the sign on HOME
        for (const float d : {-0.12f, 0.0f, 0.12f}) { cairo_arc(c, s.small[0][0], -s.small[0][1] + d, 0.028, 0, 2 * M_PI); cairo_fill(c); }
        lines(s.small[1][0], s.small[1][1], 0.1, {{{-1, -0.9f}, {1, -0.9f}}, {{-1, 0}, {1, 0}}, {{-1, 0.9f}, {1, 0.9f}}});
        cairo_arc(c, s.small[2][0], -s.small[2][1], 0.085, 0, 2 * M_PI);
        cairo_stroke(c);
        lines(s.small[3][0], s.small[3][1], 0.09, {{{-1, -1.2f}, {1, -1.2f}}, {{-1, 0}, {1, 0}}, {{-1, 1.2f}, {1, 1.2f}}});
        ink(grey(0.75f));
        cairo_set_line_width(c, 0.05);
        lines(s.home[0], s.home[1], 0.24, {{{0, -1}, {1, 0}, {0, 1}, {-1, 0}, {0, -1}}, {{-0.45f, 0}, {0.1f, 0}}, {{0.1f, -0.5f}, {0.1f, 0.5f}}});
    } else if (model == XboxPad) {
        lines(s.small[0][0], s.small[0][1], 0.09, {{{-1, -1}, {0.4f, -1}, {0.4f, 0.4f}, {-1, 0.4f}, {-1, -1}}, {{1, -0.3f}, {1, 1}, {-0.3f, 1}}});
        lines(s.small[1][0], s.small[1][1], 0.1, {{{-1, -0.8f}, {1, -0.8f}}, {{-1, 0}, {1, 0}}, {{-1, 0.8f}, {1, 0.8f}}});
        ink(grey(0.9f));
        cairo_set_line_width(c, 0.09);
        lines(s.home[0], s.home[1], 0.24, {{{-1, 1}, {1, -1}}, {{1, 1}, {-1, -1}}});
    } else if (model == SwitchPro) {
        ink(grey(0.8f));
        cairo_set_line_width(c, 0.05);
        lines(s.small[0][0], s.small[0][1], 0.1, {{{-1, 0}, {1, 0}}});
        lines(s.small[1][0], s.small[1][1], 0.1, {{{-1, 0}, {1, 0}}, {{0, -1}, {0, 1}}});
        lines(s.home[0], s.home[1], 0.12, {{{-1, 0}, {0, -1}, {1, 0}, {0.7f, 0}, {0.7f, 0.9f}, {-0.7f, 0.9f}, {-0.7f, 0}, {-1, 0}}});
        cairo_arc(c, s.small[2][0], -s.small[2][1], 0.09, 0, 2 * M_PI);
        cairo_stroke(c);
    } else {
        ink(grey(0.6f));
        cairo_set_font_size(c, 0.3);
        cairo_text_extents_t e;
        cairo_text_extents(c, "PS", &e);
        cairo_move_to(c, s.home[0] - e.width / 2 - e.x_bearing, -s.home[1] - e.height / 2 - e.y_bearing);
        cairo_show_text(c, "PS");
    }
    ink(grey(s.dpadC[0] > 0.5f ? 0.95f : 0.35f));  // the arrows on the D-pad
    for (int i = 0; i < 4; i++) {
        const double a = i * M_PI / 2, d = s.dpad[2] * (s.split ? 0.72 : 0.76);
        cairo_save(c);
        cairo_translate(c, s.dpad[0] + d * std::cos(a), -s.dpad[1] + d * std::sin(a));
        cairo_rotate(c, a);
        cairo_move_to(c, 0.10, 0);
        cairo_line_to(c, -0.06, -0.10);
        cairo_line_to(c, -0.06, 0.10);
        cairo_close_path(c);
        cairo_fill(c);
        cairo_restore(c);
    }
    cairo_destroy(c);
    cairo_surface_flush(pic);
    return pic;
}

GLuint compile(GLenum kind, const char* text) {
    const GLuint s = glCreateShader(kind);
    glShaderSource(s, 1, &text, nullptr);
    glCompileShader(s);
    GLint good = 0;
    glGetShaderiv(s, GL_COMPILE_STATUS, &good);
    if (!good) {
        char log[2048] = {};
        glGetShaderInfoLog(s, sizeof log, nullptr, log);
        std::fprintf(stderr, "end4pC: gamepad shader: %s\n", log);
    }
    return s;
}
}  // namespace

struct Renderer::Impl {
    EGLDisplay display = EGL_NO_DISPLAY;
    EGLContext context = EGL_NO_CONTEXT;
    GLuint program = 0, outline = 0, decal = 0, frame = 0, target = 0, big = 0, bigTarget = 0, pixels = 0, array = 0;
    GLsync fence = nullptr;
    int w = 0, h = 0, fine = 1, model = -1;  // fine: drawn this much larger and averaged, for smooth edges
    Shape shape;
    Pose drawn;
    bool any = false;
    cairo_surface_t* picture = nullptr;

    bool current() const { return eglMakeCurrent(display, EGL_NO_SURFACE, EGL_NO_SURFACE, context); }
    void done() const { eglMakeCurrent(display, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT); }
    GLint at(const char* name) const { return glGetUniformLocation(program, name); }
    void setModel(int m);
    void setSize(int width, int height);
    void draw(const Pose& pose);
    bool collect(bool wait);
};

Renderer::Renderer(wl_display* native) : p_(std::make_unique<Impl>()) {
    Impl& I = *p_;
    I.display = eglshare::open(native);
    if (I.display == EGL_NO_DISPLAY || !eglBindAPI(EGL_OPENGL_ES_API)) return;
    constexpr EGLint want[]{EGL_RENDERABLE_TYPE, EGL_OPENGL_ES3_BIT, EGL_SURFACE_TYPE, 0, EGL_NONE}, version[]{EGL_CONTEXT_CLIENT_VERSION, 3, EGL_NONE};
    EGLConfig config = nullptr;
    EGLint count = 0;
    if (!eglChooseConfig(I.display, want, &config, 1, &count) || count == 0) return;
    I.context = eglCreateContext(I.display, config, EGL_NO_CONTEXT, version);
    if (I.context == EGL_NO_CONTEXT || !I.current()) return;
    const auto* name = reinterpret_cast<const char*>(glGetString(GL_RENDERER));
    if (native && (!name || std::strstr(name, "llvmpipe") || std::strstr(name, "softpipe"))) { I.done(); return; }  // (the processor would draw it, slowly)
    const GLuint v = compile(GL_VERTEX_SHADER, kPadVertex), f = compile(GL_FRAGMENT_SHADER, kPadFragment);
    const GLuint program = glCreateProgram();
    glAttachShader(program, v);
    glAttachShader(program, f);
    glLinkProgram(program);
    glDeleteShader(v);
    glDeleteShader(f);
    GLint good = 0;
    glGetProgramiv(program, GL_LINK_STATUS, &good);
    if (good) I.program = program; else glDeleteProgram(program);
    glGenVertexArrays(1, &I.array);
    I.done();
}
Renderer::~Renderer() {
    Impl& I = *p_;
    if (I.picture) cairo_surface_destroy(I.picture);
    if (I.context != EGL_NO_CONTEXT) { I.done(); eglDestroyContext(I.display, I.context); }  // (everything made in it goes with it)
    eglshare::close(I.display);
}
bool Renderer::ok() const { return p_->program != 0; }
bool Renderer::busy() const { return p_->fence != nullptr; }
cairo_surface_t* Renderer::picture() const { return p_->picture; }

void Renderer::Impl::setModel(int m) {
    if (m == model) return;
    model = m;
    shape = shapeOf(static_cast<Model>(m));
    const auto texture = [](GLuint& t, GLint filter) {
        if (!t) glGenTextures(1, &t);
        glBindTexture(GL_TEXTURE_2D, t);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, filter);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    };
    const std::vector<float> field = outlineField(shape.outline);
    texture(outline, GL_LINEAR);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_R16F, kGrid, kGrid, 0, GL_RED, GL_FLOAT, field.data());
    cairo_surface_t* pic = decals(shape, static_cast<Model>(m));
    texture(decal, GL_LINEAR_MIPMAP_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_SWIZZLE_R, GL_BLUE);  // (cairo's order)
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_SWIZZLE_B, GL_RED);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, kDecalW, kDecalH, 0, GL_RGBA, GL_UNSIGNED_BYTE, cairo_image_surface_get_data(pic));
    glGenerateMipmap(GL_TEXTURE_2D);
    cairo_surface_destroy(pic);
}
void Renderer::Impl::setSize(int width, int height) {
    if (width == w && height == h && frame) return;
    w = width;
    h = height;
    if (!frame) { glGenFramebuffers(1, &frame); glGenRenderbuffers(1, &target); glGenFramebuffers(1, &big); glGenRenderbuffers(1, &bigTarget); glGenBuffers(1, &pixels); }
    fine = w * h < 400'000 ? 2 : 1;
    const auto room = [&](GLuint fb, GLuint rb, int scale) {
        glBindRenderbuffer(GL_RENDERBUFFER, rb);
        glRenderbufferStorage(GL_RENDERBUFFER, GL_RGBA8, w * scale, h * scale);
        glBindFramebuffer(GL_FRAMEBUFFER, fb);
        glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, rb);
    };
    room(frame, target, 1);
    room(big, bigTarget, fine);
    glBindBuffer(GL_PIXEL_PACK_BUFFER, pixels);
    glBufferData(GL_PIXEL_PACK_BUFFER, static_cast<GLsizeiptr>(w) * h * 4, nullptr, GL_STREAM_READ);
}
void Renderer::Impl::draw(const Pose& p) {
    const Shape& s = shape;
    glBindFramebuffer(GL_FRAMEBUFFER, big);
    glViewport(0, 0, w * fine, h * fine);
    glDisable(GL_BLEND);
    glClearColor(0, 0, 0, 0);
    glClear(GL_COLOR_BUFFER_BIT);
    glUseProgram(program);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, outline);
    glActiveTexture(GL_TEXTURE1);
    glBindTexture(GL_TEXTURE_2D, decal);
    glUniform1i(at("outline"), 0);
    glUniform1i(at("decals"), 1);
    const float a = std::clamp(0.38f + p.pitch, -1.2f, 1.45f), y = p.yaw, ca = std::cos(a), sa = std::sin(a), cy = std::cos(y), sy = std::sin(y);
    const float turn[9] = {cy, 0, -sy, -sa * sy, ca, -sa * cy, ca * sy, sa, ca * cy};  // the eye goes up by a, around by y
    glUniformMatrix3fv(at("turn"), 1, GL_FALSE, turn);
    const float ratio = static_cast<float>(w) / static_cast<float>(h), zoom = std::max(4.75f, 6.75f / ratio) * (1 + 0.16f * std::min(1.0f, std::abs(std::sin(y)) + std::abs(p.pitch)));  // (turned, it is taller)
    glUniform2f(at("aspect"), ratio, 1);
    glUniform1f(at("zoom"), zoom);
    glUniform1f(at("pixel"), 2 * zoom / static_cast<float>(h * fine));
    const float stick[8] = {s.stick[0].x, s.stick[0].y, p.lx, -p.ly, s.stick[1].x, s.stick[1].y, p.rx, -p.ry};
    glUniform4fv(at("stick"), 2, stick);
    glUniform2f(at("stickIn"), p.press[L3], p.press[R3]);
    const float d = s.faceStep;
    const float face[16] = {s.face.x, s.face.y - d, s.faceR, p.press[A], s.face.x + d, s.face.y, s.faceR, p.press[B], s.face.x - d, s.face.y, s.faceR, p.press[X], s.face.x, s.face.y + d, s.faceR, p.press[Y]};
    glUniform4fv(at("face"), 4, face);
    glUniform4fv(at("small"), 5, s.small[0].data());
    const float smallIn[5] = {p.press[Back], p.press[Start], p.press[Capture], p.press[Turbo], 0};
    glUniform1fv(at("smallIn"), 5, smallIn);
    glUniform4fv(at("dpad"), 1, s.dpad.data());
    glUniform2f(at("dpadLean"), p.press[Right] - p.press[Left], p.press[Up] - p.press[Down]);
    glUniform4f(at("dpadIn"), p.press[Up], p.press[Down], p.press[Left], p.press[Right]);
    glUniform1f(at("dpadSplit"), s.split ? 1 : 0);
    glUniform4fv(at("touch"), 1, s.touch.data());
    glUniform4f(at("home"), s.home[0], s.home[1], s.home[2], p.press[Home]);
    if (s.ring) glUniform4f(at("ring"), p.led == 0, p.led == 1, p.led == 2, p.led == 3); else glUniform4f(at("ring"), -1, 0, 0, 0);
    glUniform2fv(at("shoulder"), 1, s.shoulder.data());
    glUniform4f(at("pull"), p.press[LB], p.press[RB], p.lt, p.rt);
    glUniform4fv(at("depth"), 1, s.depth.data());
    const auto rgb = [&](const char* name, const Rgb& c) { glUniform3fv(at(name), 1, c.data()); };
    rgb("cBody", s.body);
    rgb("cKey", s.key);
    rgb("cStick", s.stickC);
    rgb("cDpad", s.dpadC);
    rgb("cShoulder", s.shoulderC);
    rgb("accent", p.accent);
    rgb("cBar", {0.05f, 0.20f, 1.0f});
    glUniform3fv(at("cFace"), 4, s.face4[0].data());
    glUniform2f(at("finish"), s.rough, s.bar);
    glBindVertexArray(array);
    glDrawArrays(GL_TRIANGLES, 0, 3);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, frame);
    glBlitFramebuffer(0, 0, w * fine, h * fine, 0, 0, w, h, GL_COLOR_BUFFER_BIT, GL_LINEAR);
    glBindFramebuffer(GL_FRAMEBUFFER, frame);
    glBindBuffer(GL_PIXEL_PACK_BUFFER, pixels);
    glReadPixels(0, 0, w, h, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
    fence = glFenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE, 0);
    glFlush();
}
bool Renderer::Impl::collect(bool wait) {
    const GLenum r = glClientWaitSync(fence, GL_SYNC_FLUSH_COMMANDS_BIT, wait ? 2'000'000'000ull : 0);
    if (r == GL_TIMEOUT_EXPIRED) return false;
    glDeleteSync(fence);
    fence = nullptr;
    if (r == GL_WAIT_FAILED) return false;
    glBindBuffer(GL_PIXEL_PACK_BUFFER, pixels);
    const auto* from = static_cast<const uint8_t*>(glMapBufferRange(GL_PIXEL_PACK_BUFFER, 0, static_cast<GLsizeiptr>(w) * h * 4, GL_MAP_READ_BIT));
    if (!from) return false;
    if (!picture || cairo_image_surface_get_width(picture) != w || cairo_image_surface_get_height(picture) != h) {
        if (picture) cairo_surface_destroy(picture);
        picture = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, w, h);
    }
    cairo_surface_flush(picture);
    unsigned char* to = cairo_image_surface_get_data(picture);
    const int stride = cairo_image_surface_get_stride(picture);
    for (int y = 0; y < h; y++) {
        const uint8_t* a = from + static_cast<size_t>(h - 1 - y) * static_cast<size_t>(w) * 4;
        auto* b = reinterpret_cast<uint32_t*>(to + static_cast<size_t>(y) * static_cast<size_t>(stride));
        for (int x = 0; x < w; x++, a += 4) b[x] = static_cast<uint32_t>(a[3]) << 24 | static_cast<uint32_t>(a[0]) << 16 | static_cast<uint32_t>(a[1]) << 8 | a[2];
    }
    cairo_surface_mark_dirty(picture);
    glUnmapBuffer(GL_PIXEL_PACK_BUFFER);
    return true;
}

bool Renderer::update(int w, int h, Model model, const Pose& pose, bool wait) {
    Impl& I = *p_;
    if (!I.program || w < 8 || h < 8 || w > 4096 || h > 4096) return false;
    const bool changed = !I.any || w != I.w || h != I.h || model != I.model || !(pose == I.drawn);
    if (!changed && !I.fence) return false;
    if (!I.current()) return false;
    bool fresh = I.fence && I.collect(wait);
    if (!I.fence && changed) {
        I.setModel(model);
        I.setSize(w, h);
        I.draw(pose);
        I.drawn = pose;
        I.any = true;
        if (wait) fresh = I.collect(true);
    }
    I.done();
    return fresh;
}

}  // namespace pad3d
