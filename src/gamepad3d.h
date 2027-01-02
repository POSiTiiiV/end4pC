// A gamepad in 3D that presses its buttons along (Dashboard > Controller, and the card of the game overlay). The shapes are formulas in one shader,
// measured from the pictures in the manual of the Cosmic Byte Blitz; the other pads are the same parts at other places. Drawn off the screen into a
// cairo picture, only when something moved, and read back one call later, so that the shell never waits for the graphics card.
#pragma once

#include <array>
#include <cstdint>
#include <memory>

struct _cairo_surface;
struct wl_display;

namespace pad3d {

enum Model { Blitz, BlitzWhite, XboxPad, DualShock, SwitchPro, kModelCount };
enum Part { A, B, X, Y, LB, RB, Back, Start, Home, L3, R3, Up, Down, Left, Right, Capture, Turbo, kPartCount };

struct Pose {
    std::array<float, kPartCount> press{};  // 0..1
    float lx = 0, ly = 0, rx = 0, ry = 0, lt = 0, rt = 0;  // sticks -1..1 (down is positive), triggers 0..1
    float yaw = 0, pitch = 0;                              // radians, on top of the way it lies
    int led = -1;                                          // the lit quarter of the ring around HOME: 0 top left, 1 top right, 2 bottom left, 3 bottom right
    std::array<float, 3> accent{1, 0.8f, 0.5f};            // a pressed button glows in it
    bool operator==(const Pose&) const = default;
};

class Renderer {
public:
    explicit Renderer(wl_display* display);  // nullptr: without a screen (tests)
    ~Renderer();
    Renderer(const Renderer&) = delete;
    Renderer& operator=(const Renderer&) = delete;
    bool ok() const;
    // Starts a picture of w x h pixels if anything changed. True: a new one is ready in picture().
    bool update(int w, int h, Model model, const Pose& pose, bool wait = false);
    bool busy() const;                  // one is on its way: call again soon
    _cairo_surface* picture() const;    // the newest one, nullptr before the first

private:
    struct Impl;
    std::unique_ptr<Impl> p_;
};

}  // namespace pad3d
