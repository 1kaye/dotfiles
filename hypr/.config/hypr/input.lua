-- Keyboard, mouse, touchpad, and gesture configuration.

hl.config({
  input = {
    kb_layout = "us",
    kb_variant = "",
    kb_model = "",
    kb_options = "compose:caps",
    kb_rules = "",

    follow_mouse = 1,
    sensitivity = 0,
    repeat_rate = 40,
    repeat_delay = 250,
    numlock_by_default = true,

    touchpad = {
      natural_scroll = false,
      clickfinger_behavior = true,
      scroll_factor = 0.4,
    },
  },

  misc = {
    key_press_enables_dpms = true,
    mouse_move_enables_dpms = true,
  },
})

-- Foot applies its scrollback multiplier only to wheel clicks, not touchpad
-- scrolling, so boost touchpad scroll speed for foot and floating TUIs.
hl.window_rule({ match = { class = "foot" }, scroll_touchpad = 1.5 })
hl.window_rule({ match = { class = "TUI\\..*", initial_title = "foot" }, scroll_touchpad = 1.5 })

-- Three-finger gestures: switch workspaces or toggle main menu.
hl.gesture({
  fingers = 3,
  direction = "left",
  action = function()
    hl.dispatch(hl.dsp.focus({ workspace = "r-1" }))
  end,
})
hl.gesture({
  fingers = 3,
  direction = "right",
  action = function()
    hl.dispatch(hl.dsp.focus({ workspace = "r+1" }))
  end,
})
hl.gesture({
  fingers = 3,
  direction = "down",
  action = function()
    hl.exec_cmd("qs ipc call menu toggle root || wofi --show drun")
  end,
})

-- Four-finger gestures: move window across workspaces or toggle fullscreen.
hl.gesture({
  fingers = 4,
  direction = "left",
  action = function()
    hl.dispatch(hl.dsp.window.move({ workspace = "r-1" }))
  end,
})
hl.gesture({
  fingers = 4,
  direction = "right",
  action = function()
    hl.dispatch(hl.dsp.window.move({ workspace = "r+1" }))
  end,
})
hl.gesture({
  fingers = 4,
  direction = "down",
  action = "fullscreen",
})
