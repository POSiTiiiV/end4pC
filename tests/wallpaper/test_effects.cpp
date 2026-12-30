// The transitions of src/wallpaper_effects.h and wallpaper_subject.h: each compiles, begins with the old picture and ends with the new one. `meson test -C build wallpaper`
// With a folder and two raw 960x540 RGBA pictures it also saves frames: wallpaper-test DIR OLD NEW [CUTOUT TITLE DEPTH [NAME [OLD-CUTOUT]]]
// (with those three, of the same kind and size: only the subject transitions)
#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GLES3/gl31.h>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <vector>

#include "../../src/wallpaper_subject.h"

namespace {
int W = 160, H = 90;
GLuint shader(GLenum kind, const std::string& text, const char* name) {
    const GLuint s = glCreateShader(kind);
    const char* p = text.c_str();
    glShaderSource(s, 1, &p, nullptr);
    glCompileShader(s);
    GLint ok = 0;
    glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        char log[2000];
        glGetShaderInfoLog(s, sizeof log, nullptr, log);
        std::fprintf(stderr, "%s does not compile: %s\n", name, log);
        std::exit(1);
    }
    return s;
}
GLuint program(const std::string& v, const std::string& f, const char* name) {
    const GLuint p = glCreateProgram();
    glAttachShader(p, shader(GL_VERTEX_SHADER, v, name));
    glAttachShader(p, shader(GL_FRAGMENT_SHADER, f, name));
    glLinkProgram(p);
    GLint ok = 0;
    glGetProgramiv(p, GL_LINK_STATUS, &ok);
    if (!ok) { std::fprintf(stderr, "%s does not link\n", name); std::exit(1); }
    return p;
}
float titleBox[4] = {0.5f, 0.5f, 0.8f, 0.3f}, place[4], spread[4];
GLuint relief;
std::vector<unsigned char> render(GLuint base, GLuint grains, int style, float t, const wallpaper::Subject* subject = nullptr, GLuint canvas = 0) {  // canvas: grains is a compute shader that writes there
    const auto use = [&](GLuint p) {
        glUseProgram(p);
        glUniform1i(glGetUniformLocation(p, "u_tex_old"), 0);
        glUniform1i(glGetUniformLocation(p, "u_tex_new"), 1);
        glUniform1f(glGetUniformLocation(p, "u_progress"), t);
        glUniform2f(glGetUniformLocation(p, "u_res"), W, H);
        glUniform1i(glGetUniformLocation(p, "u_style"), style);
        glUniform3f(glGetUniformLocation(p, "u_accent"), 0.55f, 0.65f, 0.95f);
        glUniform1i(glGetUniformLocation(p, "u_mask"), 2);
        glUniform1i(glGetUniformLocation(p, "u_title"), 3);
        glUniform1i(glGetUniformLocation(p, "u_depth"), 4);
        glUniform4fv(glGetUniformLocation(p, "u_titleBox"), 1, titleBox);
        glUniform4fv(glGetUniformLocation(p, "u_subject"), 1, place);
        glUniform1i(glGetUniformLocation(p, "u_maskOld"), 5);
        glUniform4fv(glGetUniformLocation(p, "u_old"), 1, spread);
    };
    glClearColor(0, 0, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    use(base);
    glDrawArrays(GL_TRIANGLES, 0, 3);
    if (canvas) {
        use(grains);
        glBindImageTexture(0, canvas, 0, GL_FALSE, 0, GL_WRITE_ONLY, GL_RGBA8);
        for (int role : {0, 1}) {
            if (role ? style >= 8 || t < 0.37f : style < 8 && t >= 0.54f) continue;
            glMemoryBarrier(GL_ALL_BARRIER_BITS);
            glUniform1i(glGetUniformLocation(grains, "u_first"), role * wallpaper::kGrains);
            glDispatchCompute(wallpaper::kGrains / 64, 1, 1);
        }
        glMemoryBarrier(GL_ALL_BARRIER_BITS);
    } else if (grains) {
        use(grains);
        glEnable(GL_BLEND);
        glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ZERO, GL_ONE);
        if (subject) {
            const wallpaper::SubjectParts parts = wallpaper::subjectParts(*subject, t);
            if (parts.old) glDrawArrays(GL_POINTS, 0, wallpaper::kSubjectGrains);
            if (parts.fresh) {
                if (!subject->dust) {
                    use(relief);
                    glEnable(GL_DEPTH_TEST);
                    glDrawArraysInstanced(GL_TRIANGLES, 0, wallpaper::kReliefVertices, 2);
                    glDisable(GL_DEPTH_TEST);
                    use(grains);
                }
                glDrawArrays(GL_POINTS, wallpaper::kSubjectGrains, wallpaper::kSubjectGrains);
            }
        } else {
            const bool a = style >= 8 || t < 0.37f, b = !a && t >= 0.54f;
            glDrawArrays(GL_POINTS, b ? wallpaper::kGrains : 0, a || b ? wallpaper::kGrains : 2 * wallpaper::kGrains);
        }
        glDisable(GL_BLEND);
    }
    std::vector<unsigned char> px(W * H * 4);
    glReadPixels(0, 0, W, H, GL_RGBA, GL_UNSIGNED_BYTE, px.data());
    return px;
}
double difference(const std::vector<unsigned char>& a, const std::vector<unsigned char>& b) {  // 0..255; b is upside down compared with a
    double sum = 0;
    for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) for (int c = 0; c < 3; c++) sum += std::abs(a[(y * W + x) * 4 + c] - b[((H - 1 - y) * W + x) * 4 + c]);
    return sum / (W * H * 3);
}
}  // namespace

int main(int argc, char** argv) {
    // Every grain needs a size before the shader may return: without one an AMD card draws the off-screen ones huge, and its driver resets.
    for (const std::string grain : {wallpaper::kSandVertex, wallpaper::kSubjectGrainVertex, wallpaper::kSnapDust}) {
        const size_t body = grain.find("void main()");
        if (grain.find("gl_PointSize = 1.0", body) > grain.find("return;", body)) { std::fprintf(stderr, "sand grains without a size\n"); return 1; }
    }
    EGLDisplay d = eglGetPlatformDisplay(EGL_PLATFORM_SURFACELESS_MESA, EGL_DEFAULT_DISPLAY, nullptr);
    if (d == EGL_NO_DISPLAY || !eglInitialize(d, nullptr, nullptr) || !eglBindAPI(EGL_OPENGL_ES_API)) return 77;  // (no graphics here: skipped)
    const EGLint want[] = {EGL_RENDERABLE_TYPE, EGL_OPENGL_ES3_BIT, EGL_SURFACE_TYPE, EGL_PBUFFER_BIT, EGL_NONE}, version[] = {EGL_CONTEXT_CLIENT_VERSION, 3, EGL_NONE};
    EGLConfig config = nullptr;
    EGLint n = 0;
    if (!eglChooseConfig(d, want, &config, 1, &n) || !n) return 77;
    EGLContext context = eglCreateContext(d, config, EGL_NO_CONTEXT, version);
    if (context == EGL_NO_CONTEXT || !eglMakeCurrent(d, EGL_NO_SURFACE, EGL_NO_SURFACE, context)) return 77;
    std::vector<unsigned char> pictures[6];  // old, new, cut-out, title, depth, cut-out of the old one
    const bool save = argc >= 4, subjects = argc >= 7;
    if (const char* box = std::getenv("TITLEBOX")) std::sscanf(box, "%f %f %f %f", titleBox, titleBox + 1, titleBox + 2, titleBox + 3);  // where the letters of TITLE are
    if (save) { W = 960; H = 540; }
    for (int i = 0; i < 6; i++) {
        if (i < argc - 2 && (i < 5 || argc >= 9)) { std::ifstream in(argv[i == 5 ? 8 : 2 + i], std::ios::binary); pictures[i].assign(std::istreambuf_iterator<char>(in), {}); }
        else if (i >= 2) for (int y = 0; y < H; y++) for (int x = 0; x < W; x++)  // (a disc; stripes for letters; near at the bottom)
            pictures[i].insert(pictures[i].end(), 4, i == 5 ? (std::hypot(x - W / 3., y - H / 2.) < H / 4. ? 255 : 0) : i == 4 ? y * 255 / H : (i == 2 ? std::hypot(x - W / 2., y - H / 2.) < H / 3. : std::abs(y - H / 2) < H / 8 && x / 6 % 2) ? 255 : 0);
        else for (int y = 0; y < H; y++) for (int x = 0; x < W; x++)
            for (int c : {i ? 40 + x : 200 - x / 2, i ? 220 - y : 30 + y, i ? 200 : 60, 255}) pictures[i].push_back(static_cast<unsigned char>(c));
        if (pictures[i].size() != static_cast<size_t>(W) * H * 4) { std::fprintf(stderr, "a picture has the wrong size\n"); return 2; }
        GLuint t;
        glGenTextures(1, &t);
        glActiveTexture(GL_TEXTURE0 + i);
        glBindTexture(GL_TEXTURE_2D, t);
        for (GLenum k : {GL_TEXTURE_MIN_FILTER, GL_TEXTURE_MAG_FILTER}) glTexParameteri(GL_TEXTURE_2D, k, GL_LINEAR);
        for (GLenum k : {GL_TEXTURE_WRAP_S, GL_TEXTURE_WRAP_T}) glTexParameteri(GL_TEXTURE_2D, k, GL_CLAMP_TO_EDGE);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, W, H, 0, GL_RGBA, GL_UNSIGNED_BYTE, pictures[i].data());
        if (i >= 2) { glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR); glGenerateMipmap(GL_TEXTURE_2D); }
    }
    GLuint fbo, target, depth;
    glActiveTexture(GL_TEXTURE6);
    glGenTextures(1, &target);
    glBindTexture(GL_TEXTURE_2D, target);
    glTexStorage2D(GL_TEXTURE_2D, 1, GL_RGBA8, W, H);
    glGenRenderbuffers(1, &depth);
    glBindRenderbuffer(GL_RENDERBUFFER, depth);
    glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH_COMPONENT16, W, H);
    glGenFramebuffers(1, &fbo);
    glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, target, 0);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, depth);
    glViewport(0, 0, W, H);
    std::printf("on %s\n", reinterpret_cast<const char*>(glGetString(GL_RENDERER)));
    int bad = 0;
    const auto check = [&](const char* name, GLuint base, GLuint grains, int style, const wallpaper::Subject* subject = nullptr) {
        const auto first = render(base, grains, style, 0, subject), last = render(base, grains, style, 1, subject);
        const double a = difference(pictures[0], first), b = difference(pictures[1], last);
        if (a > 4 || b > 4 || glGetError() != GL_NO_ERROR) { std::fprintf(stderr, "%s: off by %.1f at the start, %.1f at the end\n", name, a, b); bad++; }
        if (!save) return;
        const auto from = std::chrono::steady_clock::now();
        for (int i = 0; i < 20; i++) render(base, grains, style, 0.2f + i * 0.03f, subject);
        std::printf("%s %.1f ms a frame\n", name, std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - from).count() / 20);
        for (int step = 6; step < 100; step += subjects ? 8 : 25) {
            const auto px = render(base, grains, style, step / 100.f, subject);
            std::ofstream out(std::string(argv[1]) + "/" + name + (step < 10 ? "-0" : "-") + std::to_string(step) + ".rgba", std::ios::binary);
            for (int y = H - 1; y >= 0; y--) out.write(reinterpret_cast<const char*>(px.data()) + y * W * 4, W * 4);
        }
    };
    const GLuint subjectGrains = program(wallpaper::subjectGrainVertex(), wallpaper::subjectGrainFragment(), "subject grains");
    relief = program(wallpaper::reliefVertex(), wallpaper::reliefFragment(), "relief");
    // Then once more without the depth, and without the cut-out too: the shaders have to guess.
    for (int without = 0; without < (save ? 1 : 4); without++) {
        if (without) {
            constexpr unsigned char black[4]{};
            glActiveTexture(without == 1 ? GL_TEXTURE4 : without == 2 ? GL_TEXTURE2 : GL_TEXTURE5);
            glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, 1, 1, 0, GL_RGBA, GL_UNSIGNED_BYTE, black);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        }
        wallpaper::subjectSpread(without == 3 ? nullptr : pictures[5].data(), W, H, W * 4, spread);
        wallpaper::subjectPlace(without >= 2 ? nullptr : pictures[2].data(), without ? nullptr : pictures[4].data(), W, H, W * 4, place);
        for (const auto& s : wallpaper::kSubjects) {
            if (argc >= 8 && s.name != std::string(argv[7])) continue;
            const GLuint base = program(wallpaper::kEffectVertex, wallpaper::subjectFragment(s), s.name), grains = s.dust ? program(wallpaper::subjectDustVertex(s), wallpaper::subjectGrainFragment(), s.name) : s.source ? 0 : subjectGrains;
            check(s.name, base, grains, s.style, &s);
            // The camera has to be back in its place when the flat picture takes over, else that is a jump.
            const auto before = render(base, grains, s.style, 0.985f, &s);
            if (const double jump = difference(pictures[1], before); jump > 6) { std::fprintf(stderr, "%s: %.1f off just before the end\n", s.name, jump); bad++; }
        }
    }
    if (subjects) return bad;
    for (const auto& e : wallpaper::kEffects) check(e.name, program(wallpaper::kEffectVertex, wallpaper::effectFragment(e.prelude, e.source), e.name), 0, 0);
    const GLuint base = program(wallpaper::kEffectVertex, wallpaper::effectFragment("", wallpaper::kSandBase), "sand base");
    const GLuint grains = program(wallpaper::sandVertex(), wallpaper::effectFragment("", wallpaper::kSandFragment, true), "sand grains");
    for (const auto& s : wallpaper::kSands) check(s.name, base, grains, s.style);
    GLint major = 0, minor = 0;
    glGetIntegerv(GL_MAJOR_VERSION, &major);
    glGetIntegerv(GL_MINOR_VERSION, &minor);
    if (major * 10 + minor >= 31) {
        const GLuint scatter = glCreateProgram();
        glAttachShader(scatter, shader(GL_COMPUTE_SHADER, wallpaper::sandCompute(), "sand compute"));
        glLinkProgram(scatter);
        for (const auto& s : wallpaper::kSands) {
            const double a = difference(pictures[0], render(base, scatter, s.style, 0, nullptr, target)), b = difference(pictures[1], render(base, scatter, s.style, 1, nullptr, target));
            const auto middle = render(base, scatter, s.style, 0.5f, nullptr, target), empty = render(base, 0, s.style, 0.5f);
            if (a > 4 || b > 4 || middle == empty || glGetError() != GL_NO_ERROR) { std::fprintf(stderr, "%s as pixels: off by %.1f at the start, %.1f at the end\n", s.name, a, b); bad++; }
        }
    }
    if (!bad) std::puts("all transitions begin and end right");
    return bad ? 1 : 0;
}
