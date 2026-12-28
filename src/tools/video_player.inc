// The video playing in the page of the video editor, drawn by libmpv into a cairo picture. libmpv is loaded the first time something is played:
// linked, it would make every start of Tools four times slower. Without it (or its headers) the page opens mpv in a window.
#if __has_include(<mpv/render.h>)
#include <dlfcn.h>
#include <mpv/client.h>
#include <mpv/render.h>
#endif

namespace vid {
#if __has_include(<mpv/render.h>)
#define END4PC_MPV_CALLS(X) X(mpv_create) X(mpv_initialize) X(mpv_terminate_destroy) X(mpv_set_option_string) X(mpv_set_property_string) X(mpv_command_async) \
    X(mpv_observe_property) X(mpv_wait_event) X(mpv_set_wakeup_callback) X(mpv_render_context_create) X(mpv_render_context_free) \
    X(mpv_render_context_set_update_callback) X(mpv_render_context_update) X(mpv_render_context_render)

class Player {
public:
    Player() = default;
    Player(const Player&) = delete;
    Player& operator=(const Player&) = delete;
    ~Player() {
        if (render) api.mpv_render_context_free(render);
        if (mpv) api.mpv_terminate_destroy(mpv);
        if (picture) cairo_surface_destroy(picture);
    }

    bool playing() const { return on; }
    double position() const { return pos; }
    bool failed() const { return error; }  // the file could not be played

    // Plays `path` from one time to another. False when libmpv is not there.
    bool play(const std::string& path, double from, double to) {
        if (!mpv && !init()) return false;
        end = to;
        error = false;
        on = true;
        if (path == file) seek(from);
        else {
            file = path;
            pos = from;
            seeking = true;
            api.mpv_set_property_string(mpv, "start", fmtSec(from).c_str());
            command({"loadfile", path.c_str()});
        }
        api.mpv_set_property_string(mpv, "pause", "no");
        return true;
    }
    void seek(double t) {
        pos = t;
        seeking = true;  // (times from before the jump still arrive)
        command({"seek", fmtSec(t).c_str(), "absolute+exact"});
    }
    void pause() {
        if (on) api.mpv_set_property_string(mpv, "pause", "yes");
        on = false;
    }
    void hidePicture() { shown = false; }
    void close() {
        pause();
        shown = false;
        file.clear();
        if (mpv) command({"stop"});
    }

    // True when there is a new picture or something else to draw.
    bool tick() {
        if (!mpv) return false;
        bool changed = false;
        while (true) {
            const mpv_event* e = api.mpv_wait_event(mpv, 0);
            if (e->event_id == MPV_EVENT_NONE) break;
            if (e->event_id == MPV_EVENT_PLAYBACK_RESTART) seeking = false;
            else if (e->event_id == MPV_EVENT_END_FILE && static_cast<mpv_event_end_file*>(e->data)->reason == MPV_END_FILE_REASON_ERROR) {
                on = shown = false;
                file.clear();
                error = changed = true;
            } else if (e->event_id == MPV_EVENT_PROPERTY_CHANGE) {
                const auto* p = static_cast<mpv_event_property*>(e->data);
                if (p->format == MPV_FORMAT_DOUBLE && on && !seeking) pos = *static_cast<double*>(p->data);  // (drawn with the next picture)
                if (p->format == MPV_FORMAT_FLAG && on && !seeking && *static_cast<int*>(p->data)) { pos = end; changed = true; }  // (the end of the file)
            }
        }
        if (on && !seeking && pos >= end) { pos = end; pause(); changed = true; }
        if (api.mpv_render_context_update(render) & MPV_RENDER_UPDATE_FRAME) {
            fresh = true;
            if (on && !seeking) shown = changed = true;  // (one that comes after a pause is not wanted: the head may be elsewhere)
        }
        return changed;
    }

    // The picture in `w` x `h` real pixels, or null when there is none to show.
    cairo_surface_t* frame(int w, int h) {
        if (!shown || w <= 0 || h <= 0) return nullptr;
        if (!picture || cairo_image_surface_get_width(picture) != w || cairo_image_surface_get_height(picture) != h) {
            if (picture) cairo_surface_destroy(picture);
            picture = cairo_image_surface_create(CAIRO_FORMAT_RGB24, w, h);
            fresh = true;
        }
        if (!fresh) return picture;
        cairo_surface_flush(picture);
        int size[2] = {w, h}, wait = 0;
        size_t stride = static_cast<size_t>(cairo_image_surface_get_stride(picture));
        mpv_render_param params[] = {{MPV_RENDER_PARAM_SW_SIZE, size}, {MPV_RENDER_PARAM_SW_FORMAT, const_cast<char*>("bgr0")}, {MPV_RENDER_PARAM_SW_STRIDE, &stride},
                                     {MPV_RENDER_PARAM_SW_POINTER, cairo_image_surface_get_data(picture)}, {MPV_RENDER_PARAM_BLOCK_FOR_TARGET_TIME, &wait}, {MPV_RENDER_PARAM_INVALID, nullptr}};
        const bool ok = api.mpv_render_context_render(render, params) >= 0;
        cairo_surface_mark_dirty(picture);
        fresh = false;
        return ok ? picture : nullptr;
    }

private:
    bool init() {
        if (tried) return false;
        tried = true;
        void* lib = dlopen("libmpv.so.2", RTLD_NOW | RTLD_LOCAL);
        if (!lib) return false;
#define X(name) if (!(api.name = reinterpret_cast<decltype(api.name)>(dlsym(lib, #name)))) return false;
        END4PC_MPV_CALLS(X)
#undef X
        mpv = api.mpv_create();
        if (!mpv) return false;
        // (as in Videos: local files only, nothing of the user's mpv setup)
        for (const auto& o : {std::pair{"vo", "libmpv"}, {"idle", "yes"}, {"keep-open", "yes"}, {"config", "no"}, {"load-scripts", "no"}, {"ytdl", "no"}, {"osc", "no"},
                              {"osd-level", "0"}, {"terminal", "no"}, {"hwdec", "auto-safe"}, {"audio-display", "no"}, {"load-unsafe-playlists", "no"}, {"sid", "no"}})
            api.mpv_set_option_string(mpv, o.first, o.second);
        mpv_render_param params[] = {{MPV_RENDER_PARAM_API_TYPE, const_cast<char*>(MPV_RENDER_API_TYPE_SW)}, {MPV_RENDER_PARAM_INVALID, nullptr}};
        if (api.mpv_initialize(mpv) < 0 || api.mpv_render_context_create(&render, mpv, params) < 0) {
            render = nullptr;
            api.mpv_terminate_destroy(mpv);
            mpv = nullptr;
            return false;
        }
        const auto wake = [](void*) { if (g.sampleEvent >= 0) eventfd_write(g.sampleEvent, 1); };
        api.mpv_set_wakeup_callback(mpv, wake, nullptr);
        api.mpv_render_context_set_update_callback(render, wake, nullptr);
        api.mpv_observe_property(mpv, 0, "time-pos", MPV_FORMAT_DOUBLE);
        api.mpv_observe_property(mpv, 0, "eof-reached", MPV_FORMAT_FLAG);
        return true;
    }
    void command(std::vector<const char*> args) {
        args.push_back(nullptr);
        api.mpv_command_async(mpv, 0, args.data());
    }

    struct Api {
#define X(name) decltype(&::name) name = nullptr;
        END4PC_MPV_CALLS(X)
#undef X
    } api;
    mpv_handle* mpv = nullptr;
    mpv_render_context* render = nullptr;
    cairo_surface_t* picture = nullptr;
    std::string file;
    double pos = 0, end = 0;
    bool tried = false, on = false, seeking = false, shown = false, fresh = false, error = false;
};
#undef END4PC_MPV_CALLS
#else
struct Player {
    bool playing() const { return false; }
    double position() const { return 0; }
    bool failed() const { return false; }
    bool play(const std::string&, double, double) { return false; }
    void seek(double) {}
    void pause() {}
    void hidePicture() {}
    void close() {}
    bool tick() { return false; }
    cairo_surface_t* frame(int, int) { return nullptr; }
};
#endif
}
