-- Minimal Hyprland Lua config for the greetd Wayland greeter session.
-- Launches the standalone Quickshell greeter and exits Hyprland once the
-- greeter hands the session to greetd (or exits), so greetd can start the
-- user's desktop session cleanly.

hl.monitor({ output = "", mode = "preferred", position = "auto", scale = "auto" })

hl.config({
  input = {
    kb_layout = "us",
    follow_mouse = 1,
    repeat_rate = 40,
    repeat_delay = 250,
    numlock_by_default = true,
  },

  misc = {
    disable_hyprland_logo = true,
    disable_splash_rendering = true,
    background_color = "rgb(000000)",
    force_default_wallpaper = 0,
    disable_watchdog_warning = true,
  },

  animations = {
    enabled = false,
  },

  cursor = {
    inactive_timeout = 3,
    hide_on_key_press = true,
  },

  ecosystem = {
    no_update_news = true,
    no_donation_nag = true,
  },
})

hl.on("hyprland.start", function()
  hl.exec_cmd("qs -p /usr/local/share/desktop-greeter/shell.qml; hyprctl dispatch 'hl.dsp.exit()'; sleep 1; hyprctl dispatch exit; sleep 1; pkill -x Hyprland")
end)
