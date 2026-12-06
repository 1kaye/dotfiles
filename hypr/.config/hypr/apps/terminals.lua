-- Window and input rules for terminals and floating TUI windows.

-- Tag terminals (including floating TUI windows) for transparency and clipboard shortcuts.
hl.window_rule({
  match = { class = "(Alacritty|kitty|com\\.mitchellh\\.ghostty|foot|org\\.codeberg\\.dnkl\\.foot|wezterm|TUI\\..*)" },
  tag = "+terminal",
})

-- Subtle transparency (active 0.985, inactive 0.96) for terminals.
hl.window_rule({
  match = { tag = "terminal" },
  opacity = "0.985 0.96",
  tag = "+transparent-window",
})

-- Floating TUI and foot utility windows.
hl.window_rule({
  match = { class = "(org\\.codeberg\\.dnkl\\.foot|TUI\\..*)" },
  tag = "+floating-window",
})

-- Foot applies its scrollback multiplier only to wheel clicks, not touchpad
-- scrolling, so boost touchpad scroll speed for foot and floating TUIs.
hl.window_rule({ match = { class = "foot" }, scroll_touchpad = 1.5 })
hl.window_rule({ match = { class = "TUI\\..*", initial_title = "foot" }, scroll_touchpad = 1.5 })
