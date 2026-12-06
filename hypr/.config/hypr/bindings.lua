-- Unified Hyprland keybindings.
--
-- Add or edit bindings cleanly with:
--   bind("SUPER + SHIFT + B", "Browser", app("brave-origin"))
--   bind("SUPER + SHIFT + F", "File manager", "nautilus")
--   bind("SUPER + W", "Close window", hl.dsp.window.close())
--   bind("SUPER + 1", "Switch to workspace 1", workspaces.focus(1))

local helpers = require("lib.bind")
local actions = require("lib.actions")
local workspaces = require("monitors")
require("lib.selection")

local app = helpers.app
local bind = helpers.bind

-- =============================================================================
-- Applications
-- =============================================================================

bind("SUPER + RETURN", "Terminal", actions.launch_terminal)
bind("SUPER + SHIFT + RETURN", "Browser", app("brave-origin"))
bind("SUPER + SHIFT + B", "Browser", app("brave-origin"))
bind("SUPER + SHIFT + ALT + B", "Browser (private)", app("brave-origin --incognito"))
bind("SUPER + SHIFT + F", "File manager", app("nautilus"))
bind("SUPER + SHIFT + T", "Activity monitor", "hypr-launch-tui btop")

-- =============================================================================
-- Menus, Themes & Top Bar
-- =============================================================================

bind("SUPER + SPACE", "Main menu", "qs ipc call menu toggle root")
bind("SUPER + ALT + SPACE", "App launcher", "qs ipc call menu toggle apps")
bind("SUPER + K", "Keybindings", "qs ipc call menu toggle keybindings")
bind("SUPER + ESCAPE", "System menu", "qs ipc call menu toggle system")
bind("XF86PowerOff", "Power menu", "qs ipc call menu toggle system", { locked = true })
bind("SUPER + CTRL + C", "Capture menu", "qs ipc call menu toggle capture")
bind("SUPER + CTRL + O", "Toggle menu", "qs ipc call toggle toggle")
bind("SUPER + CTRL + S", "Setup menu", "qs ipc call menu toggle setup")
bind("SUPER + CTRL + ALT + I", "Install menu", "qs ipc call menu toggle install")
bind("SUPER + CTRL + E", "Emojis", "qs ipc call emojis toggle")
bind("SUPER + SHIFT + SPACE", "Toggle top bar", "toggle-bar")

bind("SUPER + SHIFT + CTRL + SPACE", "Theme switcher", "qs ipc call menu toggle theme")
bind("SUPER + CTRL + T", "Theme switcher", "qs ipc call menu toggle theme")
bind("SUPER + CTRL + W", "Background switcher", "qs ipc call menu toggle background")

-- =============================================================================
-- Window Management
-- =============================================================================

bind("SUPER + W", "Close window", hl.dsp.window.close())
bind("SUPER + Q", "Close window", hl.dsp.window.close())
bind("CTRL + ALT + DELETE", "Close all windows", "hypr-window-close-all")

bind("SUPER + J", "Toggle window split", hl.dsp.layout("togglesplit"))
bind("SUPER + T", "Toggle window floating/tiling", hl.dsp.window.float({ action = "toggle" }))
bind("SUPER + L", "Toggle workspace layout", "hypr-workspace-layout-toggle")
bind("SUPER + F", "Full screen", hl.dsp.window.fullscreen({ mode = "fullscreen" }))
bind("SUPER + ALT + F", "Full width", "hypr-full-width-toggle")
bind("SUPER + O", "Pop window out (float & pin)", "hypr-window-pop")
bind("SUPER + BACKSPACE", "Toggle window transparency", "hypr-window-transparency")
bind("SUPER + SHIFT + BACKSPACE", "Toggle window gaps", "hypr-window-gaps")

-- =============================================================================
-- Focus, Swap, Cycle, Resize & Mouse
-- =============================================================================

bind("SUPER + LEFT", "Focus on left window", hl.dsp.focus({ direction = "l" }))
bind("SUPER + RIGHT", "Focus on right window", hl.dsp.focus({ direction = "r" }))
bind("SUPER + UP", "Focus on above window", hl.dsp.focus({ direction = "u" }))
bind("SUPER + DOWN", "Focus on below window", hl.dsp.focus({ direction = "d" }))

bind("SUPER + SHIFT + LEFT", "Swap window to the left", hl.dsp.window.swap({ direction = "l" }))
bind("SUPER + SHIFT + RIGHT", "Swap window to the right", hl.dsp.window.swap({ direction = "r" }))
bind("SUPER + SHIFT + UP", "Swap window up", hl.dsp.window.swap({ direction = "u" }))
bind("SUPER + SHIFT + DOWN", "Swap window down", hl.dsp.window.swap({ direction = "d" }))

bind("ALT + SHIFT + TAB", "Reveal active window on top", hl.dsp.window.alter_zorder({ mode = "bottom" }))
bind("ALT + TAB", "Focus on next window", hl.dsp.window.cycle_next())
bind("ALT + SHIFT + TAB", "Focus on previous window", hl.dsp.window.cycle_next({ next = false }))
bind("ALT + TAB", "Reveal active window on top", hl.dsp.window.bring_to_top())

bind("CTRL + ALT + TAB", "Focus on next monitor", hl.dsp.focus({ monitor = "+1" }))
bind("CTRL + ALT + SHIFT + TAB", "Focus on previous monitor", hl.dsp.focus({ monitor = "-1" }))

-- Window resize (code:20 = minus, code:21 = equal)
bind("SUPER + code:20", "Expand window left", hl.dsp.window.resize({ x = -100, y = 0, relative = true }))
bind("SUPER + code:21", "Shrink window left", hl.dsp.window.resize({ x = 100, y = 0, relative = true }))
bind("SUPER + SHIFT + code:20", "Shrink window up", hl.dsp.window.resize({ x = 0, y = -100, relative = true }))
bind("SUPER + SHIFT + code:21", "Expand window down", hl.dsp.window.resize({ x = 0, y = 100, relative = true }))

bind("SUPER + ALT + code:20", "Expand window left a little", hl.dsp.window.resize({ x = -25, y = 0, relative = true }))
bind("SUPER + ALT + code:21", "Shrink window left a little", hl.dsp.window.resize({ x = 25, y = 0, relative = true }))
bind("SUPER + SHIFT + ALT + code:20", "Shrink window up a little", hl.dsp.window.resize({ x = 0, y = -25, relative = true }))
bind("SUPER + SHIFT + ALT + code:21", "Expand window down a little", hl.dsp.window.resize({ x = 0, y = 25, relative = true }))

bind("SUPER + CTRL + code:20", "Expand window left a lot", hl.dsp.window.resize({ x = -300, y = 0, relative = true }))
bind("SUPER + CTRL + code:21", "Shrink window left a lot", hl.dsp.window.resize({ x = 300, y = 0, relative = true }))
bind("SUPER + CTRL + SHIFT + code:20", "Shrink window up a lot", hl.dsp.window.resize({ x = 0, y = -300, relative = true }))
bind("SUPER + CTRL + SHIFT + code:21", "Expand window down a lot", hl.dsp.window.resize({ x = 0, y = 300, relative = true }))

bind("SUPER + mouse:272", "Move window", hl.dsp.window.drag(), { mouse = true })
bind("SUPER + mouse:273", "Resize window", hl.dsp.window.resize(), { mouse = true })

-- =============================================================================
-- Per-Monitor Workspaces & Scratchpad
-- =============================================================================

for slot = 1, 10 do
  local key = "code:" .. tostring(slot + 9)
  bind("SUPER + " .. key, "Switch to workspace " .. slot, workspaces.focus(slot))
  bind("SUPER + SHIFT + " .. key, "Move window to workspace " .. slot, workspaces.move_window(slot))
  bind("SUPER + SHIFT + ALT + " .. key, "Move window silently to workspace " .. slot, workspaces.move_window(slot, false))
end

bind("SUPER + TAB", "Next workspace", hl.dsp.focus({ workspace = "m+1" }))
bind("SUPER + SHIFT + TAB", "Previous workspace", hl.dsp.focus({ workspace = "m-1" }))
bind("SUPER + CTRL + TAB", "Former workspace", hl.dsp.focus({ workspace = "previous_per_monitor" }))

bind("SUPER + mouse_down", "Scroll active workspace forward", hl.dsp.focus({ workspace = "m+1" }))
bind("SUPER + mouse_up", "Scroll active workspace backward", hl.dsp.focus({ workspace = "m-1" }))

bind("SUPER + SHIFT + ALT + LEFT", "Move workspace to left monitor", workspaces.move_to_monitor("l"))
bind("SUPER + SHIFT + ALT + RIGHT", "Move workspace to right monitor", workspaces.move_to_monitor("r"))
bind("SUPER + SHIFT + ALT + UP", "Move workspace to up monitor", workspaces.move_to_monitor("u"))
bind("SUPER + SHIFT + ALT + DOWN", "Move workspace to down monitor", workspaces.move_to_monitor("d"))

bind("SUPER + SHIFT + CTRL + LEFT", "Move window to left monitor", workspaces.move_window_to_monitor("l"))
bind("SUPER + SHIFT + CTRL + RIGHT", "Move window to right monitor", workspaces.move_window_to_monitor("r"))
bind("SUPER + SHIFT + CTRL + UP", "Move window to up monitor", workspaces.move_window_to_monitor("u"))
bind("SUPER + SHIFT + CTRL + DOWN", "Move window to down monitor", workspaces.move_window_to_monitor("d"))

bind("SUPER + S", "Toggle scratchpad", hl.dsp.workspace.toggle_special("scratchpad"))
bind("SUPER + ALT + S", "Move window to scratchpad", hl.dsp.window.move({ workspace = "special:scratchpad", follow = false }))

-- =============================================================================
-- Window Groups
-- =============================================================================

bind("SUPER + G", "Toggle window grouping", hl.dsp.group.toggle())
bind("SUPER + ALT + G", "Move active window out of group", hl.dsp.window.move({ out_of_group = true }))

bind("SUPER + ALT + LEFT", "Move window to group on left", hl.dsp.window.move({ into_group = "l" }))
bind("SUPER + ALT + RIGHT", "Move window to group on right", hl.dsp.window.move({ into_group = "r" }))
bind("SUPER + ALT + UP", "Move window to group on top", hl.dsp.window.move({ into_group = "u" }))
bind("SUPER + ALT + DOWN", "Move window to group on bottom", hl.dsp.window.move({ into_group = "d" }))

bind("SUPER + ALT + TAB", "Next window in group", hl.dsp.group.next())
bind("SUPER + ALT + SHIFT + TAB", "Previous window in group", hl.dsp.group.prev())
bind("SUPER + CTRL + LEFT", "Move grouped window focus left", hl.dsp.group.prev())
bind("SUPER + CTRL + RIGHT", "Move grouped window focus right", hl.dsp.group.next())
bind("SUPER + ALT + mouse_down", "Next window in group", hl.dsp.group.next())
bind("SUPER + ALT + mouse_up", "Previous window in group", hl.dsp.group.prev())

for index = 1, 5 do
  bind("SUPER + ALT + code:" .. tostring(index + 9), "Switch to group window " .. index, hl.dsp.group.active({ index = index }))
end

-- =============================================================================
-- Universal Clipboard
-- =============================================================================

bind("SUPER + A", "Select all", actions.select_all)
bind("SUPER + C", "Universal copy", actions.universal_copy)
bind("SUPER + V", "Universal paste", actions.universal_paste)
bind("SUPER + X", "Universal cut", actions.universal_cut)
bind("SUPER + CTRL + V", "Clipboard manager", "qs ipc call clipboard toggle")

-- =============================================================================
-- Capture, Notifications & Utilities
-- =============================================================================

bind("PRINT", "Screenshot", "screenshot")
bind("SUPER + CTRL + ALT + C", "Screenshot", "screenshot")
bind("SUPER + PRINT", "Color picker", "color-picker")

bind("SUPER + CTRL + L", "Lock system", "lock-screen")
bind("SUPER + ALT + L", "Screensaver", "screensaver")
bind("SUPER + CTRL + DELETE", "Toggle laptop monitor", actions.toggle_laptop_monitor, { locked = true })
bind("switch:on:Lid Switch", nil, "lid-close", { locked = true })
bind("SUPER + CTRL + I", "Toggle locking on idle", "toggle-idle")
bind("SUPER + CTRL + ALT + N", "Toggle nightlight", "toggle-nightlight")

-- xkbcommon requires lowercase "comma" for the comma keysym.
bind("SUPER + comma", "Dismiss, invoke, or focus last notification", "qs ipc call notifications act")
bind("SUPER + SHIFT + comma", "Dismiss all notifications", "qs ipc call notifications dismissAll")
bind("SUPER + CTRL + comma", "Control notifications with the keyboard", "qs ipc call notifications keyboard")
bind("SUPER + ALT + comma", "Dismiss last notification", "qs ipc call notifications dismissOne")
bind("SUPER + SHIFT + ALT + comma", "Open notification history", "qs ipc call notifications showHistory")
bind("SUPER + CTRL + ALT + comma", "Toggle silencing notifications", "qs ipc call notifications toggleDnd")

bind("SUPER + CTRL + Z", "Zoom in", actions.zoom_in)
bind("SUPER + CTRL + ALT + Z", "Reset zoom", actions.zoom_reset)

-- =============================================================================
-- Panel Hotkeys
-- =============================================================================

bind("SUPER + CTRL + A", "Audio panel", "qs ipc call panel toggle audio")
bind("SUPER + CTRL + B", "Bluetooth panel", "qs ipc call panel toggle bluetooth")
bind("SUPER + CTRL + N", "Network panel", "qs ipc call panel toggle network")
bind("SUPER + CTRL + P", "Power panel", "qs ipc call panel toggle power")
bind("SUPER + CTRL + D", "Display panel", "qs ipc call panel toggle display")
bind("SUPER + CTRL + ALT + D", "Calendar panel", "qs ipc call panel toggle calendar")

-- =============================================================================
-- Media & Hardware Keys
-- =============================================================================

bind("XF86AudioRaiseVolume", "Volume up", "audio-volume up", { locked = true, repeating = true })
bind("XF86AudioLowerVolume", "Volume down", "audio-volume down", { locked = true, repeating = true })
bind("ALT + XF86AudioRaiseVolume", "Volume up precise", "audio-volume up-small", { locked = true, repeating = true })
bind("ALT + XF86AudioLowerVolume", "Volume down precise", "audio-volume down-small", { locked = true, repeating = true })
bind("XF86AudioMute", "Mute", "audio-volume mute", { locked = true })
bind("XF86AudioMicMute", "Mute microphone", "wpctl set-mute @DEFAULT_AUDIO_SOURCE@ toggle", { locked = true })

bind("XF86MonBrightnessUp", "Brightness up", "display-brightness up", { locked = true, repeating = true })
bind("XF86MonBrightnessDown", "Brightness down", "display-brightness down", { locked = true, repeating = true })
bind("ALT + XF86MonBrightnessUp", "Brightness up precise", "display-brightness up-small", { locked = true, repeating = true })
bind("ALT + XF86MonBrightnessDown", "Brightness down precise", "display-brightness down-small", { locked = true, repeating = true })
bind("SHIFT + XF86MonBrightnessUp", "Brightness maximum", "display-brightness max", { locked = true, repeating = true })
bind("SHIFT + XF86MonBrightnessDown", "Brightness minimum", "display-brightness min", { locked = true, repeating = true })

bind("XF86AudioNext", "Next track", "playerctl next", { locked = true })
bind("XF86AudioPause", "Pause", "playerctl play-pause", { locked = true })
bind("XF86AudioPlay", "Play", "playerctl play-pause", { locked = true })
bind("XF86AudioPrev", "Previous track", "playerctl previous", { locked = true })
