-- Generic compositor window and layer rules.
-- Per-application rules live under apps/.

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

-- Subtle transparency (active 0.985, inactive 0.96) for toggled windows.
hl.window_rule({ match = { tag = "transparent" }, opacity = "0.985 0.96", tag = "+transparent-window" })

-- Floating utility windows and file dialogs (centered 875x600).
hl.window_rule({
  match = { tag = "floating-window" },
  float = true,
  center = true,
  size = { 875, 600 },
})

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

-- Popped-out windows and idle inhibition tags.
hl.window_rule({ match = { tag = "pop" }, rounding = 8 })
hl.window_rule({ match = { tag = "noidle" }, idle_inhibit = "always" })

-- Layer rules: keep bar, overlays, launchers, and slurp selection instant.
hl.layer_rule({ match = { namespace = "selection" }, no_anim = true, animation = "none" })
hl.layer_rule({
  match = { namespace = "^(bar|waybar|menu|panel|osd|notifications|launcher|hyprlauncher|quickshell|shell-.*|desktop-.*)$" },
  no_anim = true,
  animation = "none",
})
