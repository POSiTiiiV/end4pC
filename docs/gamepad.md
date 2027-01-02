# The gamepad

**Dashboard > Controller**, and the gamepad button of the game overlay (SUPER + G), have a gamepad in 3D that presses its buttons along, the settings of the pad and the key combinations of the Cosmic Byte Blitz Tri-Mode. Drag the model to turn it, click it to put it back. **Model follows the mode** shows an Xbox, PS4 or Nintendo controller, whichever the pad says it is; off, it is always the Blitz, black or white.

## The service

The model works by itself. The settings need `end4pC-padd`, a small program that runs as root:

```
sudo sh installer/gamepad/install.sh          # from the built shell; again after an update that changes src/padd
sudo sh installer/gamepad/install.sh --undo
```

Games hold on to the controller they found when they started. A wireless one that falls asleep comes back as a new device, and many games never look again. The service gives them a virtual Xbox 360 controller that stays, feeds the real one into it, and hides the real one (`72-end4pC-pad.rules`) so that nothing is pressed twice. Vibration goes the other way.

| Setting | |
|-|-|
| Xbox / Console | What the Blitz takes this computer for. Xbox: an Xbox controller on the dongle and the cable. Console: a Nintendo one on the dongle, a PS4 one on the cable. It looks only when it gets power, so unplug the cable or dongle and plug it in again (the card says so; the service switches the port off and on, but most computers keep its power on). Games see the virtual Xbox controller either way |
| Vibration | Percent of what the game asks for |
| Dead zone | How far a stick moves before it counts |
| Never lose the controller | The virtual controller. Off: games see the real one, with its own name and buttons, and the three settings above do nothing |
| Swap A and B, X and Y; Swap D-pad and left stick | For every game at once |

It knows the Blitz (`0281:*`), and the DualShock 4 and Switch Pro numbers the Blitz uses, so the real ones go through it too. Other controllers are left alone. The Blitz reports no battery level as an Xbox controller; TURBO + START shows it on the pad. Turbo, macros, stick calibration and sleep (after 5 minutes) live in the pad and can only be changed with its keys.

How it picks a mode: the Blitz watches how it is asked for its USB configuration. The kernel's `usbcore.old_scheme_first=1` asks like a console; the normal way with a 255 byte request (quirk `r`) like Windows. The dongle (`2563:0575`) is in the kernel's list for that, the cable (`0281:0080`) is added by the service. Do not add `2563:0575:r` yourself: a quirk given twice is switched off.

## By hand

One line to `/run/end4pC-pad/socket`: `status`, `set KEY VALUE` (`host xbox|console`, `vibration 0-100`, `deadzone 0-50`, `swapFace`, `swapDpad`, `bridge` `0|1`), `rumble` or `replug`. The log is `journalctl -u end4pC-padd`.
