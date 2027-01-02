#!/usr/bin/env python3
"""end4pC-padd with a made-up pad: the virtual one stays when the real one goes away, and works again when it is back. Argument: the program.
Needs /dev/uinput (else it is skipped, 77)."""
import os, select, socket, subprocess, sys, tempfile, time
try:
    import evdev
    from evdev import AbsInfo, UInput, ecodes as e, ff
except ImportError:
    sys.exit(77)
if not os.access("/dev/uinput", os.W_OK): sys.exit(77)
T = tempfile.mkdtemp(prefix="padd")
env = dict(os.environ, END4PC_PAD_TEST="1", RUNTIME_DIRECTORY=T, STATE_DIRECTORY=T)
d = subprocess.Popen([sys.argv[1]], env=env, stderr=subprocess.DEVNULL)
CAPS = {e.EV_KEY: [e.BTN_A, e.BTN_B, e.BTN_X, e.BTN_Y, e.BTN_START], e.EV_ABS: [(a, AbsInfo(0, -32768, 32767, 0, 0, 0)) for a in (e.ABS_X, e.ABS_Y, e.ABS_RX, e.ABS_RY)], e.EV_FF: [e.FF_RUMBLE]}
def fake(): return UInput(CAPS, name="fake pad", vendor=0x0281, product=0x0112, bustype=3, max_effects=16)
def ask(line):
    s = socket.socket(socket.AF_UNIX); s.settimeout(2); s.connect(T + "/socket"); s.sendall(line.encode()); return s.recv(4096).decode()
def until(f, what, limit=5):
    end = time.time() + limit
    while time.time() < end:
        r = f()
        if r: return r
        time.sleep(.05)
    raise AssertionError(what)
def virtual():
    for p in evdev.list_devices():
        try: x = evdev.InputDevice(p)
        except OSError: continue
        if x.phys == "end4pC-padd-test": return x
def got(dev, code, value, limit=2):
    end = time.time() + limit
    while time.time() < end:
        if select.select([dev], [], [], .1)[0]:
            if any(v.code == code and v.value == value for v in dev.read()): return True
    return False
def press(pad, code, value): pad.write(e.EV_KEY, code, value); pad.syn()
pad = None
try:
    until(lambda: os.path.exists(T + "/socket"), "no socket")
    assert "mode none" in ask("status") and os.path.exists(T + "/hide")
    pad = fake(); until(lambda: "mode xbox" in ask("status"), "pad not taken")
    game = until(virtual, "no virtual pad")  # (the game: it opens the pad once and never again)
    assert (game.info.vendor, game.info.product) == (0x045e, 0x028e)
    press(pad, e.BTN_A, 1); assert got(game, e.BTN_A, 1)
    pad.close(); assert got(game, e.BTN_A, 0), "A stays pressed when the pad is gone"
    until(lambda: "mode none" in ask("status"), "not noticed")
    assert game.path == virtual().path, "the virtual pad went away"
    pad = fake(); until(lambda: "mode xbox" in ask("status"), "not taken again")
    press(pad, e.BTN_B, 1); assert got(game, e.BTN_B, 1), "no input after the reconnect"; press(pad, e.BTN_B, 0)
    ask("set swapFace 1"); press(pad, e.BTN_X, 1); assert got(game, e.BTN_Y, 1); press(pad, e.BTN_X, 0); ask("set swapFace 0")
    assert ask("set vibration 500").startswith("error") and "swapFace 0" in open(T + "/settings").read()
    # vibration, at half strength
    ask("set vibration 50")
    r, w = os.pipe()
    motor = os.fork()  # (a process of its own: the upload below holds Python's lock until the motor has answered)
    if motor == 0:
        end = time.time() + 3
        while time.time() < end:
            if not select.select([pad.fd], [], [], .1)[0]: continue
            for v in pad.read():
                if v.type == e.EV_UINPUT and v.code == e.UI_FF_UPLOAD:
                    up = pad.begin_upload(v.value); strong = up.effect.u.ff_rumble_effect.strong_magnitude; up.retval = 0; pad.end_upload(up)
                    os.write(w, str(strong).encode()); os._exit(0)
        os.write(w, b"nothing"); os._exit(0)
    effect = ff.Effect(e.FF_RUMBLE, -1, 0, ff.Trigger(0, 0), ff.Replay(200, 0), ff.EffectType(ff_rumble_effect=ff.Rumble(strong_magnitude=40000, weak_magnitude=0)))
    game.upload_effect(effect)
    felt = os.read(r, 20).decode(); os.waitpid(motor, 0)
    assert felt == "20000", felt
    ask("set bridge 0"); until(lambda: virtual() is None, "the virtual pad is still there"); assert not os.path.exists(T + "/hide")
    print("ok")
finally:
    if pad: pad.close()
    d.terminate(); d.wait(5)
