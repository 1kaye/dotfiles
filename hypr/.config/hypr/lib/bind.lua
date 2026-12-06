-- Keybinding DSL helpers and metadata registration for hypr-keybindings.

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

-- Export helpers for optional user overrides.
desktop.bind = bind
desktop.unbind = unbind
desktop.app = app

return {
  app = app,
  bind = bind,
  unbind = unbind,
}
