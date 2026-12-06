-- Modular Hyprland Lua configuration entrypoint.

-- Ensure local modules can be required both inside Hyprland and when scanned
-- by standalone Lua tools (e.g. hypr-keybindings).
local source = debug.getinfo(1, "S").source
local config_dir = source:match("^@(.+)/[^/]+$")
  or ((os.getenv("XDG_CONFIG_HOME") or ((os.getenv("HOME") or "") .. "/.config")) .. "/hypr")

if not package.path:find(config_dir .. "/?.lua", 1, true) then
  package.path = config_dir .. "/?.lua;" .. config_dir .. "/?/init.lua;" .. package.path
end

-- Shared desktop state exposed for dispatchers and the keybindings scanner.
desktop = desktop or {}
desktop.bind_commands = desktop.bind_commands or {}
desktop.bind_expressions = desktop.bind_expressions or {}

require("envs")
require("monitors")
require("looknfeel")
require("input")
require("windows")
require("imv")
require("mpv")
require("bindings")
require("autostart")
