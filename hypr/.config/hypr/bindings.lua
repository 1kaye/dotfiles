-- Unified Hyprland keybindings.
--
-- Add or edit bindings cleanly with:
--   bind("SUPER + SHIFT + B", "Browser", app("brave-origin"))
--   bind("SUPER + SHIFT + F", "File manager", "nautilus")
--   bind("SUPER + W", "Close window", hl.dsp.window.close())
--   bind("SUPER + 1", "Switch to workspace 1", workspaces.focus(1))

local workspaces = require("monitors")

desktop = desktop or {}
desktop.bind_commands = desktop.bind_commands or {}
desktop.bind_expressions = desktop.bind_expressions or {}

-- Prefix GUI application launches with uwsm-app for clean systemd scoping.
local function app(command)
  return "uwsm-app -- " .. command
end

-- Unified keybinding helper:
--   keys        - chord string, e.g. "SUPER + SHIFT + B"
--   description - shown in the interactive keybindings menu (SUPER + K)
--   action      - shell command string, HL.Dispatcher, or Lua function
--   opts        - optional HL.BindOptions (locked, repeating, mouse, ...)
--                 plus optional `cmd` / `expr` tags for custom Lua closures
local function bind(keys, description, action, opts)
  local merged = {}
  for key, value in pairs(opts or {}) do
    if key ~= "cmd" and key ~= "expr" then
      merged[key] = value
    end
  end

  if description and description ~= "" then
    merged.description = description
  end

  if type(action) == "string" then
    action = hl.dsp.exec_cmd(action)
  elseif type(action) == "function" and opts then
    if opts.cmd then
      desktop.bind_commands[action] = opts.cmd
    elseif opts.expr then
      desktop.bind_expressions[action] = opts.expr
    end
  end

  return hl.bind(keys, action, merged)
end

local function unbind(keys)
  return hl.unbind(keys)
end

-- =============================================================================
-- Closure helpers (annotated so hypr-keybindings can display & replay them)
-- =============================================================================

local function launch_terminal()
  local window = hl.get_active_window()
  if window and window.pid then
    hl.exec_cmd("hypr-launch-terminal --pid=" .. window.pid)
  else
    hl.exec_cmd("hypr-launch-terminal")
  end
end
desktop.bind_commands[launch_terminal] = "hypr-launch-terminal"

-- Down/up split avoids Hyprland send_shortcut leaving synthetic keys stuck.
local function send_shortcut_once(mods, key)
  return function()
    hl.dispatch(hl.dsp.send_key_state({ mods = mods, key = key, state = "down" }))
    hl.timer(function()
      hl.dispatch(hl.dsp.send_key_state({ mods = mods, key = key, state = "up" }))
    end, { timeout = 50, type = "oneshot" })
  end
end

local function active_window_is_terminal()
  local window = hl.get_active_window()
  if not window then
    return false
  end

  for _, tag in ipairs(window.tags or {}) do
    if tag:gsub("%*$", "") == "terminal" then
      return true
    end
  end

  return false
end

local function clipboard_shortcut(default_mods, default_key, terminal_mods, terminal_key)
  return function()
    if active_window_is_terminal() then
      send_shortcut_once(terminal_mods, terminal_key)()
    else
      send_shortcut_once(default_mods, default_key)()
    end
  end
end

desktop.select_all = send_shortcut_once("CTRL", "A")
desktop.universal_copy = clipboard_shortcut("CTRL", "C", "CTRL SHIFT", "C")
desktop.universal_paste = clipboard_shortcut("CTRL", "V", "CTRL SHIFT", "V")
desktop.universal_cut = send_shortcut_once("CTRL", "X")

desktop.bind_expressions[desktop.select_all] = "desktop.select_all"
desktop.bind_expressions[desktop.universal_copy] = "desktop.universal_copy"
desktop.bind_expressions[desktop.universal_paste] = "desktop.universal_paste"
desktop.bind_expressions[desktop.universal_cut] = "desktop.universal_cut"

desktop.zoom_in = function()
  local zoom = hl.get_config("cursor.zoom_factor") or 1
  hl.config({ cursor = { zoom_factor = zoom + 1 } })
end
desktop.zoom_reset = function()
  hl.config({ cursor = { zoom_factor = 1 } })
end

desktop.bind_expressions[desktop.zoom_in] = "desktop.zoom_in"
desktop.bind_expressions[desktop.zoom_reset] = "desktop.zoom_reset"

-- =============================================================================
-- Applications
-- =============================================================================

bind("SUPER + RETURN", "Terminal", launch_terminal)
bind("SUPER + SHIFT + RETURN", "Browser", app("brave-origin"))
bind("SUPER + SHIFT + B", "Browser", app("brave-origin"))
bind("SUPER + SHIFT + ALT + B", "Browser (private)", app("brave-origin --incognito"))
bind("SUPER + SHIFT + F", "File manager", app("nautilus"))
bind("SUPER + SHIFT + T", "Activity monitor", "hypr-launch-tui btop")

-- =============================================================================
-- Menus, Themes & Top Bar
-- =============================================================================

bind("SUPER + SPACE", "Main menu", "qs ipc call menu toggle root || wofi --show drun")
bind("SUPER + ALT + SPACE", "App launcher", "qs ipc call menu toggle apps || wofi --show drun")
bind("SUPER + K", "Keybindings", "qs ipc call menu toggle keybindings || hypr-keybindings")
bind("SUPER + ESCAPE", "System menu", "qs ipc call menu toggle system || power-menu")
bind("XF86PowerOff", "Power menu", "qs ipc call menu toggle system || power-menu", { locked = true })
bind("SUPER + CTRL + C", "Capture menu", "qs ipc call menu toggle capture")
bind("SUPER + CTRL + O", "Toggle menu", "qs ipc call menu toggle toggle")
bind("SUPER + CTRL + E", "Emojis", "qs ipc call emojis toggle")
bind("SUPER + SHIFT + SPACE", "Toggle top bar", "toggle-bar")

bind("SUPER + SHIFT + CTRL + SPACE", "Theme switcher", "qs ipc call menu toggle theme")
bind("SUPER + CTRL + T", "Theme switcher", "qs ipc call menu toggle theme")
bind("SUPER + CTRL + SPACE", "Next background", "theme-bg-next")
bind("SUPER + CTRL + W", "Background switcher", "qs ipc call menu toggle background")

-- =============================================================================
-- Window Management
-- =============================================================================

bind("SUPER + W", "Close window", hl.dsp.window.close())
bind("SUPER + Q", "Close window", hl.dsp.window.close())
bind("CTRL + ALT + DELETE", "Close all windows", "hypr-window-close-all")

bind("SUPER + J", "Toggle window split", hl.dsp.layout("togglesplit"))
bind("SUPER + T", "Toggle window floating/tiling", hl.dsp.window.float({ action = "toggle" }))
bind("SUPER + F", "Full screen", hl.dsp.window.fullscreen({ mode = "fullscreen" }))
bind("SUPER + ALT + F", "Full width", hl.dsp.window.fullscreen({ mode = "maximized" }))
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

bind("SUPER + A", "Select all", desktop.select_all)
bind("SUPER + C", "Universal copy", desktop.universal_copy)
bind("SUPER + V", "Universal paste", desktop.universal_paste)
bind("SUPER + X", "Universal cut", desktop.universal_cut)
bind("SUPER + CTRL + V", "Clipboard manager", "qs ipc call clipboard toggle")

-- =============================================================================
-- Capture, Notifications & Utilities
-- =============================================================================

bind("PRINT", "Screenshot", "screenshot")
bind("SUPER + CTRL + ALT + C", "Screenshot", "screenshot")
bind("SUPER + PRINT", "Color picker", "color-picker")

-- Keyboard navigation while slurp's selection layer is active (enabled only
-- while a selection overlay is open; hidden from the keybindings menu).
local selection_layers = 0
local selection_keys = {
  ["RETURN"] = "--take-window",
  ["CTRL + RETURN"] = "--take-fullscreen",
  ["TAB"] = "--select-window next",
  ["CTRL + TAB"] = "--select-window prev",
  ["LEFT"] = "--select-window left",
  ["RIGHT"] = "--select-window right",
  ["UP"] = "--select-window up",
  ["DOWN"] = "--select-window down",
}
local selection_binds = {}

local function selection_bind_alive(keybind)
  return keybind ~= nil and tostring(keybind) ~= "HL.Keybind(expired)"
end

hl.on("layer.opened", function(layer)
  if layer and layer.namespace == "selection" then
    selection_layers = selection_layers + 1
    if selection_layers == 1 then
      for keys, mode in pairs(selection_keys) do
        if not selection_bind_alive(selection_binds[keys]) then
          selection_binds[keys] = hl.bind(keys, hl.dsp.exec_cmd("capture-region " .. mode))
        end
        selection_binds[keys]:set_enabled(true)
      end
    end
  end
end)

hl.on("layer.closed", function(layer)
  if layer and layer.namespace == "selection" and selection_layers > 0 then
    selection_layers = selection_layers - 1
    if selection_layers == 0 then
      for _, keybind in pairs(selection_binds) do
        if selection_bind_alive(keybind) then
          keybind:set_enabled(false)
        end
      end
    end
  end
end)

bind("SUPER + CTRL + L", "Lock system", "lock-screen")
bind("SUPER + ALT + L", "Screensaver", "screensaver")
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

bind("SUPER + CTRL + Z", "Zoom in", desktop.zoom_in)
bind("SUPER + CTRL + ALT + Z", "Reset zoom", desktop.zoom_reset)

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

-- Export helpers for optional user overrides.
desktop.bind = bind
desktop.unbind = unbind
desktop.app = app
