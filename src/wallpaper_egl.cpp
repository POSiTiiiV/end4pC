#include "wallpaper_egl.h"
#include "wallpaper_kinds.h"
#include "wallpaper_pace.h"

#include <EGL/eglext.h>
#include <algorithm>
#include <bit>
#include <chrono>
#include <cmath>
#include <iterator>
#include <cairo/cairo.h>
#include <cstdint>
#include <cstdio>
#include <mutex>
#include <poll.h>
#include <string_view>
#include <vector>
#include <wayland-client.h>
#include <wayland-egl-core.h>

namespace wallpaper {
namespace {

constexpr const char* kVertex = R"(#version 300 es
out vec2 uv;
void main() {
    vec2 p = vec2(float((gl_VertexID << 1) & 2), float(gl_VertexID & 2));
    uv = vec2(p.x, 1.0 - p.y);
    gl_Position = vec4(p * 2.0 - 1.0, 0.0, 1.0);
}
)";

constexpr const char* kFragment = R"(#version 300 es
precision highp float;
in vec2 uv;
uniform sampler2D oldPicture;
uniform sampler2D newPicture;
uniform float progress;
uniform int mode;
uniform vec2 logicalSize;
uniform vec4 panelTransform;
uniform vec3 accent;
out vec4 pixel;
// The pictures are premultiplied BGRA; level 0 so that the branches below may sample anywhere.
vec4 pic(sampler2D s, vec2 at) { return textureLod(s, clamp(at, 0.0, 1.0), 0.0).bgra; }
float hash2(vec2 p) { return fract(sin(dot(p, vec2(127.1, 311.7))) * 43758.5453); }
float valueNoise(vec2 p) {
    vec2 i = floor(p), f = fract(p), s = f * f * (3.0 - 2.0 * f);
    return mix(mix(hash2(i), hash2(i + vec2(1.0, 0.0)), s.x), mix(hash2(i + vec2(0.0, 1.0)), hash2(i + vec2(1.0, 1.0)), s.x), s.y);
}
void main() {
    // Cairo ARGB32 is premultiplied BGRA in memory on little-endian hosts.
    if (mode == 7) {
        vec2 at = uv * panelTransform.xy + panelTransform.zw;
        pixel = any(lessThan(at, vec2(0.0))) || any(greaterThan(at, vec2(1.0)))
            ? vec4(0.0) : texture(oldPicture, at).bgra * progress;
        return;
    }
    if (mode == 8) { // Ripple: waves that split the colours, travelling out from the middle
        float aspect = logicalSize.x / max(logicalSize.y, 1.0);
        vec2 pos = vec2(uv.x * aspect, uv.y), origin = vec2(0.5 * aspect, 0.5);
        float d = distance(pos, origin);
        float amp = 0.022 * (1.0 - progress) * smoothstep(0.0, 0.2, progress);
        vec2 dir = normalize(pos - origin + vec2(0.0001, 0.0));
        vec2 off = vec2(dir.x / aspect, dir.y) * sin(d * 44.0 - progress * 18.0) * amp;
        vec4 a = vec4(pic(oldPicture, uv + off * 1.6).r, pic(oldPicture, uv + off).g, pic(oldPicture, uv + off * 0.4).b, pic(oldPicture, uv + off).a);
        vec4 b = vec4(pic(newPicture, uv + off * 1.6).r, pic(newPicture, uv + off).g, pic(newPicture, uv + off * 0.4).b, pic(newPicture, uv + off).a);
        float ring = exp(-abs(d - progress * 1.3) * 26.0) * (1.0 - progress) * 1.5;
        vec4 c = mix(a, b, progress);
        pixel = vec4(mix(c.rgb, accent * c.a, clamp(ring, 0.0, 1.0)), c.a);
        return;
    }
    if (mode == 9) { // Dissolve: noise eats the old picture away and the edge burns in the accent colour
        float n = valueNoise(uv * 14.0) * 0.7 + valueNoise(uv * 47.0) * 0.3;
        const float edge = 0.06;
        float cut = progress * (1.0 + edge * 2.0) - edge;
        float keep = smoothstep(cut - edge, cut + edge, n);
        float burn = smoothstep(cut - edge, cut, n) * smoothstep(cut + edge, cut, n);
        vec4 c = mix(pic(newPicture, uv), pic(oldPicture, uv), keep);
        pixel = vec4(mix(c.rgb, accent * c.a, clamp(burn * 1.4, 0.0, 1.0)), c.a);
        return;
    }
    if (mode == 10) { // Glitch: bands of rows jump sideways and tear the colours apart
        float row = floor(uv.y * 36.0);
        float strength = sin(progress * 3.14159);
        float shift = (hash2(vec2(row, floor(progress * 14.0))) - 0.5) * 2.0 * 0.08 * strength;
        float split = 0.012 * strength;
        vec2 at = vec2(uv.x + shift, uv.y);
        float useNew = step(hash2(vec2(row, 7.0)), progress);
        vec4 a = vec4(pic(oldPicture, at + vec2(split, 0.0)).r, pic(oldPicture, at).g, pic(oldPicture, at - vec2(split, 0.0)).b, pic(oldPicture, at).a);
        vec4 b = vec4(pic(newPicture, at + vec2(split, 0.0)).r, pic(newPicture, at).g, pic(newPicture, at - vec2(split, 0.0)).b, pic(newPicture, at).a);
        pixel = mix(a, b, useNew);
        return;
    }
    vec2 oldUV = uv;
    vec2 newUV = uv;
    float coverage = progress;
    const float feather = 180.0;
    vec2 offset = abs((uv - 0.5) * logicalSize);
    switch (mode) {
    case 1: { // Wipe
        float edge = progress * (logicalSize.x + feather);
        coverage = clamp((edge - uv.x * logicalSize.x) / feather, 0.0, 1.0);
        break;
    }
    case 2: { // Circle
        float radius = progress * (length(logicalSize * 0.5) + feather);
        coverage = clamp((radius - length(offset)) / max(min(radius, feather), 0.000001), 0.0, 1.0);
        break;
    }
    case 3: // Slide
        oldUV.x += progress;
        newUV.x -= 1.0 - progress;
        coverage = clamp(0.5 + newUV.x / max(fwidth(newUV.x), 0.000001), 0.0, 1.0);
        break;
    case 4: { // Blinds
        float position = uv.x * 12.0;
        // Integrate each slat over the pixel footprint, including the leading edge.
        float halfPixel = 0.5 * fwidth(position);
        float begin = position - halfPixel, end = position + halfPixel;
        float a = floor(begin) * progress + min(fract(begin), progress);
        float b = floor(end) * progress + min(fract(end), progress);
        coverage = clamp((b - a) / (end - begin), 0.0, 1.0);
        break;
    }
    case 5: { // Diamond
        float distance = dot(offset / logicalSize, vec2(1.0));
        coverage = clamp(0.5 + (progress - distance) / max(fwidth(distance), 0.000001), 0.0, 1.0);
        break;
    }
    case 6: { // Split
        float distance = offset.x;
        coverage = clamp(0.5 + (progress * logicalSize.x * 0.5 - distance) / max(fwidth(uv.x * logicalSize.x), 0.000001), 0.0, 1.0);
        break;
    }
    }
    vec4 oldColor = texture(oldPicture, oldUV).bgra;
    vec4 newColor = texture(newPicture, newUV).bgra;
    if (mode == 3) {
        pixel = mix(oldColor, newColor, coverage);
    } else {
        newColor *= coverage;
        pixel = newColor + oldColor * (1.0 - newColor.a);
    }
}
)";

GLuint compileShader(GLenum kind, const char* source) {
    const GLuint shader = glCreateShader(kind);
    glShaderSource(shader, 1, &source, nullptr);
    glCompileShader(shader);
    GLint compiled = GL_FALSE;
    glGetShaderiv(shader, GL_COMPILE_STATUS, &compiled);
    if (compiled) return shader;
    glDeleteShader(shader);
    return 0;
}

GLuint linkCompute(const char* source) {
    GLint major = 0, minor = 0;
    glGetIntegerv(GL_MAJOR_VERSION, &major);
    glGetIntegerv(GL_MINOR_VERSION, &minor);
    const GLuint shader = major * 10 + minor >= 31 ? compileShader(GL_COMPUTE_SHADER, source) : 0;
    if (!shader) return 0;
    GLuint program = glCreateProgram();
    glAttachShader(program, shader);
    glLinkProgram(program);
    glDeleteShader(shader);
    GLint linked = GL_FALSE;
    glGetProgramiv(program, GL_LINK_STATUS, &linked);
    if (linked) return program;
    glDeleteProgram(program);
    return 0;
}

GLuint linkProgram(const char* vertexSource, const char* fragmentSource) {
    const GLuint vertex = compileShader(GL_VERTEX_SHADER, vertexSource);
    const GLuint fragment = compileShader(GL_FRAGMENT_SHADER, fragmentSource);
    GLuint program = 0;
    if (vertex && fragment) {
        program = glCreateProgram();
        glAttachShader(program, vertex);
        glAttachShader(program, fragment);
        glLinkProgram(program);
        GLint linked = GL_FALSE;
        glGetProgramiv(program, GL_LINK_STATUS, &linked);
        if (!linked) {
            glDeleteProgram(program);
            program = 0;
        }
    }
    glDeleteShader(vertex);
    glDeleteShader(fragment);
    return program;
}

bool compatibleImage(cairo_surface_t* surface, int w, int h) {
    return cairo_surface_status(surface) == CAIRO_STATUS_SUCCESS &&
           cairo_surface_get_type(surface) == CAIRO_SURFACE_TYPE_IMAGE &&
           cairo_image_surface_get_format(surface) == CAIRO_FORMAT_ARGB32 &&
           cairo_image_surface_get_width(surface) == w && cairo_image_surface_get_height(surface) == h &&
           cairo_image_surface_get_stride(surface) % 4 == 0;
}

// All renderers of a program share one EGL display: the last one closes it.
std::mutex g_displayLock;
int g_displayUsers = 0;

}  // namespace

EglRenderer::EglRenderer(wl_display* display) {
    const std::lock_guard lock(g_displayLock);
    display_ = eglGetPlatformDisplay(EGL_PLATFORM_WAYLAND_KHR, display, nullptr);
    if (display_ == EGL_NO_DISPLAY || !eglInitialize(display_, nullptr, nullptr)) return;
    initialized_ = true;
    g_displayUsers++;
    if (!eglBindAPI(EGL_OPENGL_ES_API)) return;
    constexpr EGLint attributes[]{EGL_SURFACE_TYPE, EGL_WINDOW_BIT, EGL_RENDERABLE_TYPE, EGL_OPENGL_ES3_BIT,
                                  EGL_RED_SIZE, 8, EGL_GREEN_SIZE, 8, EGL_BLUE_SIZE, 8, EGL_ALPHA_SIZE, 8, EGL_DEPTH_SIZE, 16, EGL_NONE};  // (depth: for the reliefs of wallpaper_subject.h)
    EGLint count = 0;
    if (!eglChooseConfig(display_, attributes, &config_, 1, &count) || count == 0) return;
    constexpr EGLint version[]{EGL_CONTEXT_CLIENT_VERSION, 3, EGL_NONE};
    context_ = eglCreateContext(display_, config_, EGL_NO_CONTEXT, version);
}

EglRenderer::~EglRenderer() {
    if (context_ != EGL_NO_CONTEXT) eglDestroyContext(display_, context_);
    const std::lock_guard lock(g_displayLock);
    if (initialized_ && --g_displayUsers == 0) eglTerminate(display_);
}

bool EglRenderer::initializeProgram() {
    if (programTried_) return program_ != 0;
    programTried_ = true;
    const char* renderer = reinterpret_cast<const char*>(glGetString(GL_RENDERER));
    if (!renderer) return false;
    const std::string_view name(renderer);
    if (name.find("llvmpipe") != name.npos || name.find("softpipe") != name.npos ||
        name.find("Software Rasterizer") != name.npos) return false;

    program_ = linkProgram(kVertex, kFragment);
    if (!program_) return false;
    glUseProgram(program_);
    glUniform1i(glGetUniformLocation(program_, "oldPicture"), 0);
    glUniform1i(glGetUniformLocation(program_, "newPicture"), 1);
    progress_ = glGetUniformLocation(program_, "progress");
    mode_ = glGetUniformLocation(program_, "mode");
    logicalSize_ = glGetUniformLocation(program_, "logicalSize");
    panelTransform_ = glGetUniformLocation(program_, "panelTransform");
    accent_ = glGetUniformLocation(program_, "accent");
    std::fprintf(stderr, "end4pC: EGL renderer: %s\n", renderer);
    return true;
}

bool EglRenderer::gpuOnly(std::string_view kind) { const TransitionKind* k = transitionKindOf(kind); return k && k->id != "simple"; }

std::unique_ptr<EglTransition> EglRenderer::begin(wl_surface* surface, cairo_surface_t* from, cairo_surface_t* to, std::string_view kind, int logicalWidth, int logicalHeight, const float accent[3], const SubjectArt& art) {
    if (context_ == EGL_NO_CONTEXT || (programTried_ && !program_) || std::endian::native != std::endian::little)
        return nullptr;
    constexpr std::string_view modes[]{"fade", "wipe", "circle", "slide", "blinds", "diamond", "split", "panel", "ripple", "dissolve", "glitch"};
    const auto mode = std::find(std::begin(modes), std::end(modes), kind);
    const bool effect = mode == std::end(modes);
    if (effect && transitionMinMs(kind) < 0) return nullptr;
    const bool panel = kind == "panel";
    const int w = cairo_image_surface_get_width(from), h = cairo_image_surface_get_height(from);
    if (w <= 0 || h <= 0 || !compatibleImage(from, w, h) || (!panel && (!to || !compatibleImage(to, w, h)))) return nullptr;
    auto fade = std::unique_ptr<EglTransition>(new EglTransition(*this));
    fade->mode_ = static_cast<int>(mode - std::begin(modes));
    std::copy(accent, accent + 3, fade->accent_);
    fade->logicalWidth_ = logicalWidth;
    fade->logicalHeight_ = logicalHeight;
    fade->width_ = w;
    fade->height_ = h;
    fade->window_ = wl_egl_window_create(surface, w, h);
    if (!fade->window_) return nullptr;
    fade->surface_ = eglCreatePlatformWindowSurface(display_, config_, fade->window_, nullptr);
    if (fade->surface_ == EGL_NO_SURFACE || !eglMakeCurrent(display_, fade->surface_, fade->surface_, context_) ||
        !initializeProgram()) return nullptr;
    if (effect) {
        if (const Subject* s = subjectEffect(kind)) {
            fade->subject_ = s;
            fade->style_ = s->style;
            std::copy(art.titleBox, art.titleBox + 4, fade->titleBox_);
            fade->effect_ = linkProgram(kEffectVertex, subjectFragment(*s).c_str());
            if (s->dust && !(fade->grains_ = linkProgram(subjectDustVertex(*s).c_str(), subjectGrainFragment().c_str()))) return nullptr;
            if (!s->source && (!(fade->grains_ = linkProgram(subjectGrainVertex().c_str(), subjectGrainFragment().c_str())) ||
                               !(fade->relief_ = linkProgram(reliefVertex().c_str(), reliefFragment().c_str())))) return nullptr;
            const auto pixels = [&](cairo_surface_t* p) { return p && compatibleImage(p, w, h) ? (cairo_surface_flush(p), cairo_image_surface_get_data(p)) : nullptr; };
            subjectPlace(pixels(art.mask), pixels(art.depth), w, h, cairo_image_surface_get_stride(from), fade->place_);
            subjectSpread(pixels(art.old), w, h, cairo_image_surface_get_stride(from), fade->placeOld_);
        }
        for (const Effect& e : kEffects)
            if (kind == e.name) fade->effect_ = linkProgram(kEffectVertex, effectFragment(e.prelude, e.source).c_str());
        for (const Sand& s : kSands)
            if (kind == s.name) {
                fade->style_ = s.style;
                fade->effect_ = linkProgram(kEffectVertex, effectFragment("", kSandBase).c_str());
                fade->scatter_ = linkCompute(sandCompute().c_str());
                if (!fade->scatter_ && !(fade->grains_ = linkProgram(sandVertex().c_str(), effectFragment("", kSandFragment, true).c_str()))) return nullptr;
            }
        if (!fade->effect_) return nullptr;
    }
    if (fade->scatter_) {
        glGenTextures(1, &fade->canvas_);
        glBindTexture(GL_TEXTURE_2D, fade->canvas_);
        glTexStorage2D(GL_TEXTURE_2D, 1, GL_RGBA8, w, h);
        glGenFramebuffers(1, &fade->canvasFrame_);
        glBindFramebuffer(GL_FRAMEBUFFER, fade->canvasFrame_);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, fade->canvas_, 0);
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
    }
    // Who paints sets the cadence (Player, or a timer).
    eglSwapInterval(display_, 0);
    cairo_surface_t* sources[]{from, to, art.mask, art.title, art.depth, art.old};
    const int count = panel ? 1 : fade->subject_ ? 6 : 2;
    glGenTextures(count, fade->textures_);
    for (int i = 0; i < count; ++i) {
        const bool have = sources[i] && compatibleImage(sources[i], w, h);
        if (have) cairo_surface_flush(sources[i]);
        glActiveTexture(GL_TEXTURE0 + i);
        glBindTexture(GL_TEXTURE_2D, fade->textures_[i]);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        if (effect) {  // (their shaders read RGB)
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_SWIZZLE_R, GL_BLUE);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_SWIZZLE_B, GL_RED);
        }
        if (!have) {  // no cut-out, title or depth: a black pixel
            constexpr unsigned char black[4]{};
            glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
            glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, 1, 1, 0, GL_RGBA, GL_UNSIGNED_BYTE, black);
            continue;
        }
        glPixelStorei(GL_UNPACK_ROW_LENGTH, cairo_image_surface_get_stride(sources[i]) / 4);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE,
                     cairo_image_surface_get_data(sources[i]));
        if (i >= 2) {
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
            glGenerateMipmap(GL_TEXTURE_2D);
        }
    }
    glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
    if (glGetError() != GL_NO_ERROR) return nullptr;
    return fade;
}

EglTransition::~EglTransition() {
    if (surface_ != EGL_NO_SURFACE) {
        if ((textures_[0] || textures_[1] || effect_ || grains_) && eglMakeCurrent(renderer_.display_, surface_, surface_, renderer_.context_)) {
            glDeleteTextures(6, textures_);
            glDeleteProgram(effect_);
            glDeleteProgram(grains_);
            glDeleteProgram(relief_);
            glDeleteProgram(scatter_);
            glDeleteTextures(1, &canvas_);
            glDeleteFramebuffers(1, &canvasFrame_);
        }
        if (eglGetCurrentSurface(EGL_DRAW) == surface_)
            eglMakeCurrent(renderer_.display_, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
        eglDestroySurface(renderer_.display_, surface_);
    }
    if (window_) wl_egl_window_destroy(window_);
}

bool EglTransition::uploadPanel(cairo_surface_t* content) {
    if (mode_ != 7 || !compatibleImage(content, width_, height_) ||
        !eglMakeCurrent(renderer_.display_, surface_, surface_, renderer_.context_)) return false;
    cairo_surface_flush(content);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, textures_[0]);
    glPixelStorei(GL_UNPACK_ROW_LENGTH, cairo_image_surface_get_stride(content) / 4);
    glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, width_, height_, GL_RGBA, GL_UNSIGNED_BYTE, cairo_image_surface_get_data(content));
    glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
    return glGetError() == GL_NO_ERROR;
}

bool EglTransition::paintPanel(float scaleX, float scaleY, float offsetX, float offsetY, float opacity) {
    if (mode_ != 7 || !eglMakeCurrent(renderer_.display_, surface_, surface_, renderer_.context_)) return false;
    glUseProgram(renderer_.program_);
    glUniform4f(renderer_.panelTransform_, scaleX, scaleY, offsetX, offsetY);
    return paint(opacity);
}

bool EglTransition::paintEffect(float progress) {
    const auto use = [&](GLuint program) {
        glUseProgram(program);
        glUniform1i(glGetUniformLocation(program, "u_tex_old"), 0);
        glUniform1i(glGetUniformLocation(program, "u_tex_new"), 1);
        glUniform1f(glGetUniformLocation(program, "u_progress"), progress);
        glUniform2f(glGetUniformLocation(program, "u_res"), width_, height_);
        glUniform1i(glGetUniformLocation(program, "u_style"), style_);
        glUniform3f(glGetUniformLocation(program, "u_accent"), accent_[0], accent_[1], accent_[2]);
        if (!subject_) return;
        glUniform1i(glGetUniformLocation(program, "u_mask"), 2);
        glUniform1i(glGetUniformLocation(program, "u_title"), 3);
        glUniform1i(glGetUniformLocation(program, "u_depth"), 4);
        glUniform4fv(glGetUniformLocation(program, "u_titleBox"), 1, titleBox_);
        glUniform4fv(glGetUniformLocation(program, "u_subject"), 1, place_);
        glUniform1i(glGetUniformLocation(program, "u_maskOld"), 5);
        glUniform4fv(glGetUniformLocation(program, "u_old"), 1, placeOld_);
    };
    glBindFramebuffer(GL_FRAMEBUFFER, canvasFrame_);
    glClearColor(0, 0, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    use(effect_);
    glDrawArrays(GL_TRIANGLES, 0, 3);
    // The grains of the old picture leave first; from style 8 on the same ones turn into the new picture.
    const bool oldOnly = style_ >= 8 || progress < 0.37f, newOnly = !oldOnly && progress >= 0.54f;
    if (scatter_) {
        use(scatter_);
        const GLint first = glGetUniformLocation(scatter_, "u_first");
        glBindImageTexture(0, canvas_, 0, GL_FALSE, 0, GL_WRITE_ONLY, GL_RGBA8);
        for (const int from : {0, kGrains}) {
            if (from ? oldOnly : newOnly) continue;
            glMemoryBarrier(GL_SHADER_IMAGE_ACCESS_BARRIER_BIT | GL_FRAMEBUFFER_BARRIER_BIT);
            glUniform1i(first, from);
            glDispatchCompute(kGrains / 64, 1, 1);
        }
        glMemoryBarrier(GL_FRAMEBUFFER_BARRIER_BIT);
        glBindFramebuffer(GL_DRAW_FRAMEBUFFER, 0);
        glBlitFramebuffer(0, 0, width_, height_, 0, 0, width_, height_, GL_COLOR_BUFFER_BIT, GL_NEAREST);
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
    }
    if (relief_) {
        const SubjectParts parts = subjectParts(*subject_, progress);
        glEnable(GL_BLEND);
        glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ZERO, GL_ONE);
        if (parts.old) { use(grains_); glDrawArrays(GL_POINTS, 0, kSubjectGrains); }
        if (parts.fresh) {
            use(relief_);
            glEnable(GL_DEPTH_TEST);
            glDrawArraysInstanced(GL_TRIANGLES, 0, kReliefVertices, 2);
            glDisable(GL_DEPTH_TEST);
            use(grains_);
            glDrawArrays(GL_POINTS, kSubjectGrains, kSubjectGrains);
        }
        glDisable(GL_BLEND);
    } else if (grains_) {
        use(grains_);
        glEnable(GL_BLEND);
        glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ZERO, GL_ONE);
        if (subject_) {
            const SubjectParts parts = subjectParts(*subject_, progress);
            if (parts.old) glDrawArrays(GL_POINTS, 0, kSubjectGrains);
            if (parts.fresh) glDrawArrays(GL_POINTS, kSubjectGrains, kSubjectGrains);
        }
        else glDrawArrays(GL_POINTS, newOnly ? kGrains : 0, oldOnly || newOnly ? kGrains : 2 * kGrains);
        glDisable(GL_BLEND);
    }
    return glGetError() == GL_NO_ERROR;
}

bool EglTransition::finish(cairo_surface_t* into) {
    if (glGetError() != GL_NO_ERROR) return false;
    if (!into) return eglSwapBuffers(renderer_.display_, surface_);
    if (!compatibleImage(into, width_, height_)) return false;
    std::vector<uint32_t> rows(static_cast<size_t>(width_) * height_);  // RGBA, from the bottom up
    glReadPixels(0, 0, width_, height_, GL_RGBA, GL_UNSIGNED_BYTE, rows.data());
    cairo_surface_flush(into);
    auto* out = reinterpret_cast<uint32_t*>(cairo_image_surface_get_data(into));
    const int stride = cairo_image_surface_get_stride(into) / 4;
    for (int y = 0; y < height_; ++y)
        for (int x = 0; x < width_; ++x) {
            const uint32_t p = rows[static_cast<size_t>(height_ - 1 - y) * width_ + x];
            out[y * stride + x] = (p & 0xff00ff00) | (p & 0xff) << 16 | (p >> 16 & 0xff);
        }
    cairo_surface_mark_dirty(into);
    return glGetError() == GL_NO_ERROR;
}

bool EglTransition::draw(float progress) {
    if (!eglMakeCurrent(renderer_.display_, surface_, surface_, renderer_.context_)) return false;
    glViewport(0, 0, width_, height_);
    for (int i = 0; i < (subject_ ? 6 : 2); ++i) {
        glActiveTexture(GL_TEXTURE0 + i);
        glBindTexture(GL_TEXTURE_2D, textures_[i]);
    }
    if (effect_) return paintEffect(progress);
    glUseProgram(renderer_.program_);
    glUniform1f(renderer_.progress_, progress);
    glUniform1i(renderer_.mode_, mode_);
    glUniform2f(renderer_.logicalSize_, logicalWidth_, logicalHeight_);
    glUniform3f(renderer_.accent_, accent_[0], accent_[1], accent_[2]);
    glDrawArrays(GL_TRIANGLES, 0, 3);
    return glGetError() == GL_NO_ERROR;
}

void Player::stop(cairo_surface_t* into) {
    if (!thread_.joinable()) return;
    into_ = into;
    stop_ = true;
    stop_.notify_all();
    ready_ = true;
    ready_.notify_all();
    thread_.join();
}

void Player::play(Film film) {
    film_ = std::move(film);
    ready_ = true;
    ready_.notify_all();
}

void Player::run(wl_display* display) {
    {
        EglRenderer renderer(display);
        ready_.wait(false);
        const auto transition = stop_ ? nullptr : renderer.begin(film_.surface, film_.from, film_.to, film_.kind, film_.width, film_.height, film_.accent, *film_.art);
        if (transition) show(*transition);
        else if (!stop_) set(Failed);
    }
    eglReleaseThread();
}

void Player::show(EglTransition& transition) {
    using Clock = std::chrono::steady_clock;
    const auto since = [](Clock::time_point from) { return std::chrono::duration<double, std::milli>(Clock::now() - from).count(); };
    const auto after = [](Clock::time_point from, double ms) { return from + std::chrono::duration_cast<Clock::duration>(std::chrono::duration<double, std::milli>(ms)); };
    // (the ones with a minimum length are little films with their own pace)
    const bool film = transitionMinMs(film_.kind) > 0;
    const auto eased = [film](double t) { return static_cast<float>(film ? t : t < 0.5 ? 4 * t * t * t : 1 - std::pow(2 - 2 * t, 3) / 2); };
    Pace pace{1e6 / std::max(film_.refreshMilliHz, 1000)};
    if (film_.save) pace.step = pace.least = std::max(1, static_cast<int>(std::ceil(1000 / pace.period / 75 - 0.05)));

    wl_event_queue* const queue = wl_display_create_queue(film_.display);
    auto* const surface = static_cast<wl_surface*>(wl_proxy_create_wrapper(film_.surface));
    wl_proxy_set_queue(reinterpret_cast<wl_proxy*>(surface), queue);
    Clock::time_point seen;  // when the callback came
    static constexpr wl_callback_listener kSeen = {[](void* data, wl_callback*, uint32_t) { *static_cast<Clock::time_point*>(data) = Clock::now(); }};
    // Waits for the callback; a screen that is off or covered may not send one, then the time runs on without new pictures.
    const auto wait = [&](Clock::time_point until) {
        while (seen == Clock::time_point{} && !stop_ && Clock::now() < until) {
            if (wl_display_prepare_read_queue(film_.display, queue) != 0) { wl_display_dispatch_queue_pending(film_.display, queue); continue; }
            wl_display_flush(film_.display);
            pollfd fd{wl_display_get_fd(film_.display), POLLIN, 0};
            if (poll(&fd, 1, 10) > 0) wl_display_read_events(film_.display);
            else wl_display_cancel_read(film_.display);
            if (wl_display_dispatch_queue_pending(film_.display, queue) < 0) return;
        }
    };

    Clock::time_point start, last = Clock::now();
    bool ok = true;
    for (double t = 0; !stop_;) {
        const auto began = Clock::now();
        ok = transition.draw(eased(t / film_.ms));
        if (!ok) break;
        glFinish();
        pace.painted(since(began));
        if (pace.step > 1) std::this_thread::sleep_until(after(last, (pace.step - 1) * pace.period + 1));
        seen = {};
        wl_callback* const callback = wl_surface_frame(surface);
        wl_callback_add_listener(callback, &kSeen, &seen);
        progress_ = eased(t / film_.ms);
        ok = transition.finish();
        if (!ok) { wl_callback_destroy(callback); break; }
        const bool first = start == Clock::time_point{};
        wait(after(first ? Clock::now() : start, film_.ms + 100));
        wl_callback_destroy(callback);
        last = Clock::now();
        if (first) { start = last; set(Shown); }
        if (t >= film_.ms) break;
        if (seen == Clock::time_point{}) { t = film_.ms; continue; }
        // Even steps, unless a picture came late.
        const double next = t + pace.step * pace.period, real = since(start) + pace.step * pace.period;
        t = std::min<double>(std::abs(next - real) < pace.period * 0.75 ? next : real, film_.ms);
    }
    if (!stop_) set(ok ? Over : Failed);
    stop_.wait(false);
    if (into_ && !(ok && transition.paint(progress_, into_))) cairo_surface_finish(into_);
    wl_proxy_wrapper_destroy(surface);
    wl_event_queue_destroy(queue);
}

}  // namespace wallpaper
