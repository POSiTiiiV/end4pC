#pragma once

#include <EGL/egl.h>
#include <GLES3/gl31.h>
#include <atomic>
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <thread>

#include "wallpaper_subject.h"

struct _cairo_surface;
struct wl_display;
struct wl_surface;
struct wl_egl_window;
struct wp_viewport;

namespace wallpaper {

class EglTransition;

class EglRenderer {
public:
    explicit EglRenderer(wl_display* display);
    ~EglRenderer();

    EglRenderer(const EglRenderer&) = delete;
    EglRenderer& operator=(const EglRenderer&) = delete;

    // accent: the colour (red, green, blue, 0..1) that the ripple ring and the burning edge of the dissolve are tinted with.
    std::unique_ptr<EglTransition> begin(wl_surface* surface, _cairo_surface* from, _cairo_surface* to, std::string_view kind, int logicalWidth, int logicalHeight, const float accent[3], const SubjectArt& art = {});
    // The transitions that only exist on the GPU: without it they fall back to a fade.
    static bool gpuOnly(std::string_view kind);

private:
    friend class EglTransition;
    bool initializeProgram();

    EGLDisplay display_ = EGL_NO_DISPLAY;
    EGLConfig config_ = nullptr;
    EGLContext context_ = EGL_NO_CONTEXT;
    GLuint program_ = 0;
    GLint progress_ = -1, mode_ = -1, logicalSize_ = -1, panelTransform_ = -1, accent_ = -1;
    bool initialized_ = false;
    bool programTried_ = false;
};

class EglTransition {
public:
    ~EglTransition();
    EglTransition(const EglTransition&) = delete;
    EglTransition& operator=(const EglTransition&) = delete;

    bool draw(float progress);              // paint is draw and finish
    bool finish(_cairo_surface* into = nullptr);
    bool paint(float progress, _cairo_surface* into = nullptr) { return draw(progress) && finish(into); }  // into: the frame goes there, not on the screen (an ARGB32 picture of the same size)
    bool uploadPanel(_cairo_surface* content);
    bool paintPanel(float scaleX, float scaleY, float offsetX, float offsetY, float opacity);

private:
    friend class EglRenderer;
    explicit EglTransition(EglRenderer& renderer) : renderer_(renderer) {}

    EglRenderer& renderer_;
    wl_egl_window* window_ = nullptr;
    EGLSurface surface_ = EGL_NO_SURFACE;
    GLuint textures_[6]{};  // old, new, cut-out, title, depth, cut-out of the old one
    float titleBox_[4]{}, place_[4]{}, placeOld_[4]{};  // subjectPlace(), subjectSpread()
    const Subject* subject_ = nullptr;
    int width_ = 0, height_ = 0;
    int mode_ = 0, logicalWidth_ = 0, logicalHeight_ = 0;
    float accent_[3]{1, 1, 1};
    bool paintEffect(float progress);
    GLuint effect_ = 0, grains_ = 0, relief_ = 0;  // the shaders of wallpaper_effects.h: made for this transition, gone with it
    GLuint scatter_ = 0, canvas_ = 0, canvasFrame_ = 0;  // the grains as a compute shader, and the picture it writes to
    int style_ = 0;
};

// Plays a transition on a thread of its own, in step with the screen (the frame callbacks of the surface): what the loop of the shell does meanwhile
// (new colours, redrawn widgets) does not make it stutter. While it lives, nobody else may commit the surface.
class Player {
public:
    struct Film {
        wl_display* display;
        wl_surface* surface;
        _cairo_surface *from, *to;      // these and the art stay valid until the player is gone
        const SubjectArt* art;
        std::string kind;
        int width, height, ms;          // logical size
        float accent[3];
        int refreshMilliHz;
        bool save;                      // battery: at most about 75 pictures a second
        std::function<void()> changed;  // called on the thread when `state` changes
    };
    enum State { Loading, Shown, Over, Failed };  // Shown: the first picture is on the screen. Over: the last one is, and stays until the player goes

    explicit Player(wl_display* display) : thread_([this, display] { run(display); }) {}  // (opens the graphics card while the pictures are loaded)
    ~Player() { stop(nullptr); }
    void play(Film film);
    void stop(_cairo_surface* into);  // into: gets the picture that was shown last
    State state() const { return state_; }

private:
    void run(wl_display* display);
    void show(EglTransition& transition);
    void set(State s) { state_ = s; film_.changed(); }

    Film film_{};
    std::atomic<State> state_{Loading};
    std::atomic<bool> ready_{false}, stop_{false};
    _cairo_surface* into_ = nullptr;
    float progress_ = 0;
    std::thread thread_;
};

}  // namespace wallpaper
