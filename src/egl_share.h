// All renderers of a program share one EGL display (EGL hands out one per connection): the last one closes it.
#pragma once

#include <EGL/egl.h>
#include <EGL/eglext.h>

#include <mutex>

namespace eglshare {
inline std::mutex g_lock;
inline int g_users = 0;

// EGL_NO_DISPLAY: there is none. No Wayland display: one without a screen (tests).
inline EGLDisplay open(wl_display* native) {
    const std::lock_guard lock(g_lock);
    const EGLDisplay d = native ? eglGetPlatformDisplay(EGL_PLATFORM_WAYLAND_KHR, native, nullptr) : eglGetPlatformDisplay(EGL_PLATFORM_SURFACELESS_MESA, EGL_DEFAULT_DISPLAY, nullptr);
    if (d == EGL_NO_DISPLAY || !eglInitialize(d, nullptr, nullptr)) return EGL_NO_DISPLAY;
    g_users++;
    return d;
}
inline void close(EGLDisplay d) {
    const std::lock_guard lock(g_lock);
    if (d != EGL_NO_DISPLAY && --g_users == 0) eglTerminate(d);
}
}  // namespace eglshare
