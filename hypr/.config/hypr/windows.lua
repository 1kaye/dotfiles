-- Window and layer rules.

-- Suppress spurious maximize requests globally.
hl.window_rule({
  match = { class = ".*" },
  suppress_event = "maximize",
})

-- Prevent empty XWayland drag helper windows from stealing focus.
hl.window_rule({
  match = {
    class = "^$",
    title = "^$",
    xwayland = true,
    float = true,
    fullscreen = false,
    pin = false,
  },
  no_focus = true,
})

-- Tag terminals (including floating TUI windows) for transparency and clipboard shortcuts.
hl.window_rule({
  match = { class = "(Alacritty|kitty|com\\.mitchellh\\.ghostty|foot|org\\.codeberg\\.dnkl\\.foot|wezterm|TUI\\..*)" },
  tag = "+terminal",
})

-- Subtle transparency (active 0.985, inactive 0.96) for terminals, Nautilus, and toggled windows.
hl.window_rule({ match = { tag = "terminal" }, opacity = "0.985 0.96", tag = "+transparent-window" })
hl.window_rule({ match = { class = "(org\\.gnome\\.Nautilus)" }, opacity = "0.985 0.96", tag = "+transparent-window" })
hl.window_rule({ match = { tag = "transparent" }, opacity = "0.985 0.96", tag = "+transparent-window" })

-- Floating utility windows and file dialogs (centered 875x600).
hl.window_rule({
  match = { tag = "floating-window" },
  float = true,
  center = true,
  size = { 875, 600 },
})
hl.window_rule({
  match = { class = "(org\\.codeberg\\.dnkl\\.foot|org\\.gnome\\.NautilusPreviewer|org\\.gnome\\.Papers|TUI\\..*|xdg-desktop-portal-gtk)" },
  tag = "+floating-window",
})
hl.window_rule({
  match = {
    class = "(org\\.gnome\\.Nautilus)",
    title = "^(Open.*Files?|Open [F|f]older.*|Save.*Files?|Save.*As|Save|All Files|.*wants to [open|save].*|[C|c]hoose.*)",
  },
  tag = "+floating-window",
})

-- Force Chromium-based browsers (including brave-origin) to tile cleanly.
hl.window_rule({
  match = { class = "((google-)?[cC]hrom(e|ium)|[bB]rave-(browser|origin)|[mM]icrosoft-edge|Vivaldi-stable|helium)" },
  tag = "+chromium-based-browser",
})
hl.window_rule({ match = { tag = "chromium-based-browser" }, tile = true })
hl.window_rule({ match = { title = ".*is sharing.*" }, workspace = "special silent" })

-- Picture-in-Picture overlays.
hl.window_rule({ match = { title = "(Picture.?in.?[Pp]icture)" }, tag = "+pip" })
hl.window_rule({
  match = { tag = "pip" },
  float = true,
  pin = true,
  size = { 600, 338 },
  keep_aspect_ratio = true,
  border_size = 0,
  move = { "(monitor_w-window_w-40)", "(monitor_h*0.04)" },
})
hl.window_rule({
  match = { tag = "chromium-based-browser", title = "^Meet - .+" },
  float = true,
  pin = true,
  size = { 600, 338 },
  keep_aspect_ratio = true,
  border_size = 0,
  move = { "(monitor_w-window_w-40)", "(monitor_h-window_h-40)" },
})

-- Popped-out windows and idle inhibition tags.
hl.window_rule({ match = { tag = "pop" }, rounding = 8 })
hl.window_rule({ match = { tag = "noidle" }, idle_inhibit = "always" })

-- Interactive screenshot annotation window (satty).
hl.window_rule({
  match = { class = "^com\\.gabm\\.satty$" },
  float = true,
  center = true,
  size = { 1280, 780 },
})

-- Layer rules: keep bar, overlays, launchers, and slurp selection instant.
hl.layer_rule({ match = { namespace = "selection" }, no_anim = true, animation = "none" })
hl.layer_rule({
  match = { namespace = "^(bar|waybar|menu|panel|osd|notifications|launcher|hyprlauncher|wofi|quickshell|shell-.*|desktop-.*)$" },
  no_anim = true,
  animation = "none",
})
