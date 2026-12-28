hl.env("qsConfig", "end4-pC")
-- Task manager for Ctrl+Shift+Escape: btop in kitty (Mission Center was too slow)
taskManager = "kitty -1 btop"
-- File manager for Super+E: Fil3s (endpc++), Dolphin if it is missing
fileManager = "~/.config/hypr/hyprland/scripts/launch_first_available.sh '" .. os.getenv("HOME") .. "/.config/end4pC/build/end4pC-fil3s' 'dolphin'"
-- Terminal for Super+Q / Super+Return / Super+T / Ctrl+Alt+T: kitty, T3rminal (endpc++) if it is missing
terminal = "~/.config/hypr/hyprland/scripts/launch_first_available.sh 'kitty -1' '" .. os.getenv("HOME") .. "/.config/end4pC/build/end4pC-t3rminal'"
