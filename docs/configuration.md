[← end4pC docs](README.md)

# Configuration

Your settings live in `~/.local/share/end4pC/` (or `$XDG_DATA_HOME/end4pC/`), **not** in the project folder:

| Path | Holds |
|---|---|
| `config.json` | Every setting. Without it the shell uses its defaults |
| `themes/` | Your own themes |
| `presets/` | Your own presets |
| `actions/` | Your own launcher actions |
| `i18n/<lang>.json` | Your own translation fixes |
| `hidden-app-names/` | Individual app name preferences |

The folder is created the first time the shell runs. Older versions kept it inside the project or in `~/.config/end4pC-user`: it is copied over once and nothing is deleted.

You normally change it from Settings, but `set` does the same from a terminal:

```bash
end4pC "set barPosition top"
end4pC "set barStyle split"
end4pC "set fakeRounding 1"
end4pC config
```

Wallpapers are read from `~/Pictures/Wallpapers` by default (Settings > Desktop). The Hyprland page of Settings writes to `~/.config/hypr/hyprland/shellOverrides/`, and the monitor and idle options to `~/.config/hypr/monitors.lua` and `hypridle.conf`.

### Default apps

**Settings > System > Default Apps** chooses what opens links, mail, folders, images, videos, music, PDFs, text and code, archives, and the terminal. It writes the system's own list (`~/.config/mimeapps.list`), so other programs follow it too. A choice covers every file type of its kind that the app can open. `scripts/open-default.sh browser|mail|files|text|terminal` opens the chosen app, for a key bind; apps that need a terminal find it through `scripts/xdg-terminal-exec` (the installer links it into `~/.local/bin`).

### Presets

**Settings > Appearance > Presets** has 26 ready-made looks (four Material ones first) beside the ones you save. A built-in one changes the bar, the colors, the dock and the shapes, never the wallpaper, the places of the desktop widgets or your personal settings. Features (the tabs of the dashboard and Tools, the app grid...) stay as you set them. A look of your own is saved as a preset, **My look** with the date and time, before another one replaces it, however many you try, and **Undo last preset** goes back one step.

With **Colors from my wallpaper** on, a preset leaves the colors alone: they keep coming from the wallpaper, and only light or dark is the preset's.

With **Presets change the windows** on (it is off at first) a preset also sets the rounding, gaps, borders and blur of Hyprland. That goes to a file of the shell's own, `~/.local/state/end4pC/hypr-look.lua`, which the shell's `hyprland/end4pC.lua` loads; nothing in `~/.config/hypr` is written, and turning it off deletes the file.

**Settings > Bar > Bar styles** has ready-made bars for the edge the bar sits on (top, bottom, left or right). One changes only the bar's shape, its widgets and their order; `presets.py --undo` or **Undo** in Appearance > Presets brings the old bar back. The style whose settings are all in use has an outline and says "In use". On the command line: `--apply "bars/Tidy split"`.

**Community presets** lists the looks people made for the older end4-pC shell. Click one to download it and turn it into a preset of yours, as far as this shell can do the same; pictures are not downloaded.

```bash
python3 ~/.config/end4pC/scripts/presets.py --list
python3 ~/.config/end4pC/scripts/presets.py --apply "Material Expressive"
python3 ~/.config/end4pC/scripts/presets.py --undo
python3 ~/.config/end4pC/scripts/presets.py --import my-old-preset.json
```

A preset is a small JSON file with settings of `config.json`; the ones it leaves out stay as they are.

### Dynamic island and dashboard

**Settings > Bar > Dynamic island** has **Dynamic island**, **While music plays** (`islandView`: `media` the song, `clock` still the avatar and the time; a middle click on the island switches it), **Expand island on click** (`islandClick`: open the card with a click instead of by resting on it) and **Text in the island** (`islandLyrics`: 1 the lyrics, looked up at the **Lyrics source** (`lyricsProvider`); 2 title and artist; 3 the same, scrolling when it is too long; 0 nothing). `dashTabs` is the order of the dashboard's tabs, `-name` hides one: `end4pC set dashTabs home,calendar,-weather`; `-` alone is the default order. With the island the dashboard grows out of it, and the volume, brightness and microphone show under it in the pill of the closed island (volume and brightness not on the Home and Controls tabs, which have the sliders); every other bar gets it as a card beside the bar (`Super+D` or `end4pC dashboard`).

A tab of the dashboard takes the place of the popup that does the same: the notification button, avatar and media widget of the bar (and the hot corners for them) open the Notifications, Controls and Media tabs, and the clock popup has no Pomodoro while there is a Focus tab. Hide a tab and its popup is back.

### Wind speed

In **Settings > Services > Weather > Wind speed unit**, choose **km/h** (default) or **mph** for the Wind tile. This leaves the temperature unit unchanged. From a terminal, run `end4pC "set weatherWindUnit mph"` or `end4pC "set weatherWindUnit kmh"`.

### App names

In an app’s own **Settings**, turn on **Hide app name and icon**. Each switch applies only to that app. Document names, toolbar controls, and launcher entries stay visible. Text already uses document tabs in its toolbar, so its switch hides the app name in the window title.

### Wallpaper collages

The arrows on a tile (Settings → Desktop, the current layout) make it **random**: it gets another picture at every shuffle (Super+Shift+W, Pick random, Change automatically), from the folders of Shuffle. Drag a tile's picture to choose the part that is seen, Ctrl+scroll zooms it (`x`, `y` and `z` of the tile in `collageTree`). A new layout keeps the pictures; tiles it adds are random. While multiple wallpapers are on, the desktop widgets are hidden (the visualizer stays); switching back brings the same ones back.

The wallpaper picker has **Single** and **Multiple** at the top. With Multiple, the small screen shows the tiles: click one, then the picture for it. **Sets** has the wallpapers you used together before (the desktop's right-click menu shows the latest too), **Layouts** has every arrangement. The square button shows the whole picture in the tile instead of filling it (`"fit":1` in `collageTree`). The picture of the starred tile is also the wallpaper itself: the backdrop, the colours and the lock screen follow it. When no tile is random, Shuffle changes all of them.

The folders of Shuffle: right-click **Shuffle** in the wallpaper picker and tick them, at any depth, in the column on the left.

In Settings → Desktop, enable **Per-monitor wallpapers**, then go to **Multiple wallpapers** and choose which monitor to edit when two or more are connected. With one connected monitor, the controls edit its existing override or the shared layout if it has none. A monitor follows **Shared layout** until you edit its settings. **Use shared layout** clears that monitor’s override. Turning off per-monitor wallpapers applies the shared layout and keeps the individual layouts for later.

### Score (Tools)

A page of football matches (21 leagues from ESPN's public scoreboard) with the chances of a statistical model of my own, a detail view for each match, the algorithm's picks with a track record of how they did, and a slip with a suggested parlay. The numbers are estimates, **not advice, and the page is for entertainment only**. It is off until you turn it on in the gear of the Tools window.

To price the picks with the real odds of a betting site and to reserve a booking code (nothing is bet), set **Settings > Services > Score > Odds provider** to the Altenar integration name of that site (many betting sites run on the Altenar engine). Without it the picks use the model's own prices, marked with `*`. The slip lives only while the Tools window is open.
