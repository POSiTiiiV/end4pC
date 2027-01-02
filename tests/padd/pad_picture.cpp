// pad_picture OUT.png [model] [yaw] [pitch] [pressed 0|1] [w] [h] : one picture of the 3D gamepad, and how long a picture takes. For looking at it.
#include <cairo.h>

#include <chrono>
#include <cstdio>
#include <cstdlib>

#include "../../src/gamepad3d.h"
int main(int n, char** a) {
    if (n < 2) return 2;
    pad3d::Renderer r(nullptr);
    if (!r.ok()) return 77;
    pad3d::Pose p;
    const auto model = static_cast<pad3d::Model>(n > 2 ? std::atoi(a[2]) : 0);
    p.yaw = n > 3 ? static_cast<float>(std::atof(a[3])) : 0;
    p.pitch = n > 4 ? static_cast<float>(std::atof(a[4])) : 0;
    if (n > 5 && std::atoi(a[5])) {
        p.press[pad3d::A] = p.press[pad3d::LB] = p.press[pad3d::Left] = p.press[pad3d::Start] = 1;
        p.lx = -0.8f; p.ly = -0.5f; p.rx = 0.9f; p.rt = p.lt = 1;
    }
    p.led = 3;
    const int w = n > 6 ? std::atoi(a[6]) : 900, h = n > 7 ? std::atoi(a[7]) : 640;
    if (!r.update(w, h, model, p, true)) return 1;
    if (cairo_surface_write_to_png(r.picture(), a[1]) != CAIRO_STATUS_SUCCESS) return 1;
    const auto t = std::chrono::steady_clock::now();
    for (int i = 0; i < 20; i++) { p.yaw += 0.001f; r.update(w, h, model, p, true); }
    std::printf("%.1f ms a picture\n", std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t).count() / 20);
}
