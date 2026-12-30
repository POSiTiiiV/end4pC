# Third-party material

end4pC is released under the GNU General Public License v3.0 (see [LICENSE](LICENSE)). It includes or builds on the following; each part
keeps its own license.

| What | Where | License |
|---|---|---|
| [Solar Icon Set](https://github.com/480-Design/Solar-Icon-Set) by 480 Design (the SVG icons) | `assets/icons/` | CC BY 4.0 |
| [Material Symbols](https://github.com/google/material-design-icons) by Google (a subset of the glyphs, as two static fonts) | `assets/fonts/` (license text next to them) | Apache-2.0 |
| [Google Sans Flex](https://fonts.google.com/specimen/Google+Sans+Flex) by Google (the font the installer sets up) | `installer/fonts/` (its license is in the folder) | SIL Open Font License 1.1 |
| [end-4's dots-hyprland](https://github.com/end-4/dots-hyprland) (illogical-impulse): the Hyprland, kitty, fish, btop, geany, GTK and KDE configs the installer copies are based on it | `installer/dots/`, `hyprland/` | GPL-3.0 |
| Color values of the themes Kanagawa, Catppuccin Frappé and Macchiato, Rosé Pine Moon, Tokyo Night Storm and Moon, Matte Black (omarchy), Adwaita (GNOME) and Breeze (KDE) | `schemes/` (each file names its source) | MIT (Kanagawa, Catppuccin, Rosé Pine, omarchy), Apache-2.0 (Tokyo Night), LGPL-2.1-or-later (Adwaita, Breeze) |
| The Bibata cursor recipe, the same one dots-hyprland uses | `installer/packages/local/` | GPL-3.0 |
| [matugen](https://github.com/InioX/matugen): makes the palettes from the wallpaper. It is installed as a package, not included | (not bundled) | GPL-2.0 |
| [skwd-paper](https://github.com/liixini/skwd-paper) and [skwd-wall](https://github.com/liixini/skwd-wall) by liixini: 41 wallpaper transitions, the movement of the slices, hexagons and sand of the wallpaper selector, the idea of the Cards look of Settings (a sentence per section whose values change in place), and the ideas (no code) of the sand transitions that show the subject from another side or reach near things first | `src/wallpaper_effects.h` (license text inside), `src/wallpaper_subject.h` (ideas only), `src/picker_layout.h`, `src/parts/08d_picker_styles.inc`, `src/settings_index.inc` | MIT |
| The Subject finder (optional, downloaded only when the user asks for it): the [ISNet](https://github.com/xuebinqin/DIS) model by Xuebin Qin and others, as converted by [rembg](https://github.com/danielgatis/rembg), and [Depth Anything V2 Small](https://github.com/DepthAnything/Depth-Anything-V2) by Lihe Yang and others, as [converted](https://huggingface.co/onnx-community/depth-anything-v2-small) by the ONNX community, run by [ONNX Runtime](https://github.com/microsoft/onnxruntime) | (not bundled; `scripts/cutout.py` fetches them) | Apache-2.0 (both models), MIT (rembg, ONNX Runtime) |
| wlr-layer-shell protocol XML, vendored for distros without the `wlr-protocols` package (the system copy is used when present; copyright notice inside the file) | `protocols/` | MIT |

The shell itself talks to the compositor and the desktop only through open protocols (wlr-layer-shell, ext-session-lock, ext-background-effect,
cursor-shape, D-Bus: notifications, StatusNotifierItem, MPRIS, UPower, polkit) and links against cairo, pango, librsvg, gdk-pixbuf, sd-bus,
xkbcommon and PAM.
