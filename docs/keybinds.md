[← end4pC docs](README.md)

# Keybinds

| Keys | Action |
|---|---|
| `SUPER` (tap) | Launcher |
| `SUPER + W` | Wallpaper selector |
| `SUPER + P` | Power menu |
| `SUPER + L` | Lock screen |
| `SUPER + R` | Restart the shell |
| `SUPER + M` | Media player |
| `SUPER + Escape` | Settings |
| `SUPER + /` | Tools |
| `SUPER + SHIFT + S` | Screenshot (region, with annotations) |
| `SUPER + =` / `SUPER + -` | Magnifier in / out (Hyprland) |
| `ALT + Tab` / `ALT + SHIFT + Tab` | Window switcher (let go of Alt to pick) |
| Brightness keys | Brightness, with the on-screen bar |

That is only a taste: there are about a hundred binds (windows, workspaces, volume, media, apps...) and **all of them are yours to change**.

Open **Tools > Keybinds** (`SUPER + /`): search them, turn any on or off, edit or delete them, add new ones. To add one you press the shortcut itself, mouse buttons and wheel included, and pick what it does: run a command, a shell action, or a window / workspace action. Two binds on the same keys are flagged. Every change is saved and Hyprland reloads at once; delete has an undo and restore brings the originals back.

**Run a command** also offers **Choose an app**. Search your installed apps, select one, and save the keybind. The command field stays editable so you can still enter your own command.

The binds are one plain table: `hyprland/binds.default.tsv` ships with the shell and your copy is `~/.config/hypr/keybinds.tsv` (created the first time you change something; delete it to go back to the originals). Binds written by hand in Lua still work: put them in `~/.config/hypr/custom/keybinds.lua`.

## A setup with its binds in Lua

When your binds are written in Lua files (as in illogical-impulse) instead of that table, **Tools > Keybinds** can show and change those. Load `live-binds.lua` before your first bind, and call `finish` after the last one:

```lua
-- before the first bind (for illogical-impulse: ~/.config/hypr/custom/env.lua)
local live = loadfile(os.getenv("HOME") .. "/.config/end4pC/hyprland/live-binds.lua")
end4pC_binds = live and live()

-- after the last one (~/.config/hypr/custom/keybinds.lua)
if end4pC_binds then end4pC_binds.finish() end
```

The page then lists every bind of your files. Your files are never written: what you change goes to `~/.config/hypr/keybind-changes.tsv` and is applied on top of them. A changed bind has a button that puts it back; the round arrow next to "Add keybind" undoes every change. A bind of your files can be turned off, but not deleted. Binds that run a Lua function keep their function: only their keys, name and options can be changed, unless you give them another action.
