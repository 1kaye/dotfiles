-- Action closures for keybindings (annotated so hypr-keybindings can display
-- & replay them, and exposed on `desktop` for C helpers).

desktop = desktop or {}
desktop.bind_commands = desktop.bind_commands or {}
desktop.bind_expressions = desktop.bind_expressions or {}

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

return {
  launch_terminal = launch_terminal,
  send_shortcut_once = send_shortcut_once,
  active_window_is_terminal = active_window_is_terminal,
  clipboard_shortcut = clipboard_shortcut,
  select_all = desktop.select_all,
  universal_copy = desktop.universal_copy,
  universal_paste = desktop.universal_paste,
  universal_cut = desktop.universal_cut,
  zoom_in = desktop.zoom_in,
  zoom_reset = desktop.zoom_reset,
}
