-- Monitor layout rules, persisted display settings, and per-monitor workspaces.
--
-- Saved per-monitor settings (resolution, refresh rate, position, scale,
-- transform) are keyed by physical monitor identity (EDID description) in:
--   ~/.local/state/desktop/monitors/settings
-- Format (tab-separated):
--   <mode>\t<position>\t<scale>\t<transform>\t<identity>
--
-- Hyprland numbers workspaces globally, so each physical monitor owns a block
-- of ten slots: the internal panel gets 1-10, the next display gets 11-20, and
-- so on. Super + 1..0 always targets slots 1..10 of the focused monitor, and
-- the top bar displays 5 default slots per monitor (plus any occupied 6..10
-- and visiting guest workspaces).
--
-- Blocks are keyed by physical monitor identity and saved to:
--   ~/.local/state/desktop/monitors/workspaces
-- Format (tab-separated):
--   <block>\t<connector>\t<identity>

-- Default fallback for any connected display without saved settings.
hl.monitor({
  output = "",
  mode = "preferred",
  position = "auto",
  scale = "auto",
})

desktop = desktop or {}
desktop.bind_expressions = desktop.bind_expressions or {}

local function shell_quote(value)
  return "'" .. tostring(value):gsub("'", "'\\''") .. "'"
end

local state_home = os.getenv("XDG_STATE_HOME")
if not state_home or state_home == "" then
  state_home = (os.getenv("HOME") or "") .. "/.local/state"
end

local SLOTS = 10
local STATE_DIR = state_home .. "/desktop/monitors"
local STATE_FILE = STATE_DIR .. "/workspaces"
local MERGED_FILE = STATE_DIR .. "/workspaces-merged"
local SETTINGS_FILE = STATE_DIR .. "/settings"
local TOGGLES_DIR = state_home .. "/desktop/toggles"
local MIRROR_FLAG = TOGGLES_DIR .. "/internal-monitor-mirror"
local runtime_dir = os.getenv("XDG_RUNTIME_DIR")
if not runtime_dir or runtime_dir == "" then
  runtime_dir = "/tmp"
end
local CLAMSHELL_FLAG = runtime_dir .. "/desktop-internal-monitor-clamshell"

local M = { slots = SLOTS }

-- Identity -> block, persisted across sessions.
local blocks = {}
local written = nil

-- Connector -> identity for currently connected monitors.
local current = {}

local function load_blocks()
  local file = io.open(STATE_FILE, "r")
  if not file then
    return
  end

  for line in file:lines() do
    local block, connector, identity = line:match("^(%d+)\t([^\t]*)\t(.+)$")
    if block then
      blocks[identity] = tonumber(block)
      if connector ~= "" then
        current[connector] = identity
      end
    end
  end

  file:close()
end

load_blocks()

-- Workspace id -> origin { id, identity } for workspaces that joined another
-- monitor's block while their own monitor was unplugged. Kept on disk across
-- config reloads and cleared on fresh Hyprland startup.
local merged = {}

local function load_merged()
  local file = io.open(MERGED_FILE, "r")
  if not file then
    return
  end

  for line in file:lines() do
    local id, original, identity = line:match("^(%d+)\t(%d+)\t(.+)$")
    if id then
      merged[tonumber(id)] = { id = tonumber(original), identity = identity }
    end
  end

  file:close()
end

load_merged()

local function save_merged()
  local ids = {}
  for id in pairs(merged) do
    ids[#ids + 1] = id
  end
  table.sort(ids)

  local lines = {}
  for _, id in ipairs(ids) do
    lines[#lines + 1] = id .. "\t" .. merged[id].id .. "\t" .. merged[id].identity .. "\n"
  end

  local file = io.open(MERGED_FILE, "w")
  if not file then
    os.execute("mkdir -p " .. shell_quote(STATE_DIR))
    file = io.open(MERGED_FILE, "w")
  end

  if file then
    file:write(table.concat(lines))
    file:close()
  end
end

-- Persist one line per known monitor: block, active connector (or empty), and
-- physical identity. The top bar watches this file to map connectors to blocks.
local function save(monitors, identities)
  local connector = {}
  for _, monitor in ipairs(monitors) do
    connector[identities[monitor.name]] = monitor.name
  end

  local rows = {}
  for identity, block in pairs(blocks) do
    rows[#rows + 1] = {
      block = block,
      line = block .. "\t" .. (connector[identity] or "") .. "\t" .. identity,
    }
  end
  table.sort(rows, function(left, right)
    return left.block < right.block
  end)

  local lines = {}
  for _, row in ipairs(rows) do
    lines[#lines + 1] = row.line
  end
  local content = table.concat(lines, "\n") .. "\n"

  if content == written then
    return
  end

  local file = io.open(STATE_FILE, "w")
  if not file then
    os.execute("mkdir -p " .. shell_quote(STATE_DIR))
    file = io.open(STATE_FILE, "w")
  end

  if file then
    file:write(content)
    file:close()
    written = content
  end
end

local function is_internal(monitor)
  return monitor.name:match("^eDP") or monitor.name:match("^LVDS") or monitor.name:match("^DSI")
end

-- Connected non-mirror monitors, sorted with the internal laptop panel first so
-- it reliably owns block 0 (workspaces 1-10).
local function connected(gone)
  local monitors = {}

  for _, monitor in ipairs(hl.get_monitors()) do
    if not monitor.is_mirror and monitor.name ~= gone then
      monitors[#monitors + 1] = monitor
    end
  end

  table.sort(monitors, function(left, right)
    if (is_internal(left) ~= nil) ~= (is_internal(right) ~= nil) then
      return is_internal(left) ~= nil
    end
    return left.id < right.id
  end)

  return monitors
end

-- Derive stable physical monitor identities from EDID descriptions. Duplicate
-- monitors without serial numbers are disambiguated by connector order.
local function identities_of(monitors)
  local identities = {}
  local taken = {}

  local function described(monitor)
    local description = monitor.description or ""
    return description ~= "" and description or monitor.name
  end

  for _, monitor in ipairs(monitors) do
    local identity = current[monitor.name]
    if identity and not taken[identity] and identity:gsub(" #%d+$", "") == described(monitor) then
      identities[monitor.name] = identity
      taken[identity] = true
    end
  end

  local ordered = {}
  for _, monitor in ipairs(monitors) do
    ordered[#ordered + 1] = monitor
  end
  table.sort(ordered, function(left, right)
    return left.name < right.name
  end)

  for _, monitor in ipairs(ordered) do
    if not identities[monitor.name] then
      local identity = described(monitor)
      local count = 1
      while taken[identity] do
        count = count + 1
        identity = described(monitor) .. " #" .. count
      end
      identities[monitor.name] = identity
      taken[identity] = true
    end
  end

  current = identities

  return identities
end

function M.identities()
  return identities_of(connected())
end

local function free_block()
  local taken = {}
  for _, block in pairs(blocks) do
    taken[block] = true
  end

  local block = 0
  while taken[block] do
    block = block + 1
  end

  return block
end

local function assign(monitors)
  local identities = identities_of(monitors)
  local by_connector = {}

  for _, monitor in ipairs(monitors) do
    local identity = identities[monitor.name]
    if not blocks[identity] then
      blocks[identity] = free_block()
    end
    by_connector[monitor.name] = blocks[identity]
  end

  save(monitors, identities)

  return by_connector, identities
end

local function block_of_id(id)
  return (id - 1) // SLOTS
end

local function identity_of_block(block)
  for identity, owned in pairs(blocks) do
    if owned == block then
      return identity
    end
  end

  return nil
end

local function renumber(workspace, id)
  local old = workspace.id
  hl.dispatch(hl.dsp.workspace.change_id({ workspace = tostring(old), id = id }))

  if merged[old] or merged[id] then
    merged[id] = merged[old]
    merged[old] = nil
    save_merged()
  end
end

local function owner(id, monitors, by_connector)
  if id < 1 then
    return nil
  end

  for _, monitor in ipairs(monitors) do
    if by_connector[monitor.name] == block_of_id(id) then
      return monitor
    end
  end

  return nil
end

local function regular(workspace)
  return workspace and not workspace.special and workspace.id > 0
end

function M.workspace_id(monitor, slot)
  local by_connector = assign(connected())
  return (by_connector[monitor.name] or 0) * SLOTS + slot
end

local function home(monitor, block)
  local best = nil

  for _, workspace in ipairs(hl.get_workspaces()) do
    if regular(workspace)
      and block_of_id(workspace.id) == block
      and workspace.monitor
      and workspace.monitor.name == monitor.name
      and (not best or workspace.id < best)
    then
      best = workspace.id
    end
  end

  return best or block * SLOTS + 1
end

local function show(monitor, id)
  local workspace = hl.get_workspace(id)

  if workspace and workspace.monitor and workspace.monitor.name ~= monitor.name then
    hl.dispatch(hl.dsp.workspace.move({ workspace = tostring(id), monitor = monitor.name }))
    workspace = hl.get_workspace(id)
  end

  if workspace then
    monitor:set_workspace({ workspace = workspace.name })
  else
    hl.dispatch(hl.dsp.focus({ monitor = monitor.name }))
    hl.dispatch(hl.dsp.focus({ workspace = tostring(id) }))
  end
end

local function settle(monitor, monitors, by_connector)
  local block = by_connector[monitor.name]
  local active = monitor.active_workspace

  if block and regular(active) and block_of_id(active.id) ~= block and owner(active.id, monitors, by_connector) then
    show(monitor, home(monitor, block))
  end
end

local function reclaim(monitor, id)
  local workspace = hl.get_workspace(id)
  if not workspace or (workspace.monitor and workspace.monitor.name == monitor.name) then
    return
  end

  local away = workspace.monitor
  hl.dispatch(hl.dsp.workspace.move({ workspace = tostring(id), monitor = monitor.name }))

  if away then
    local monitors = connected()
    settle(away, monitors, assign(monitors))
  end
end

local function adopt(workspace, block)
  local wanted = block * SLOTS + (workspace.id - 1) % SLOTS + 1
  local candidates = { wanted }
  for slot = 1, SLOTS do
    candidates[#candidates + 1] = block * SLOTS + slot
  end

  for _, id in ipairs(candidates) do
    if not hl.get_workspace(id) then
      renumber(workspace, id)
      return true
    end
  end

  return false
end

local function append_slot(block)
  local highest = block * SLOTS
  for _, workspace in ipairs(hl.get_workspaces()) do
    if regular(workspace) and block_of_id(workspace.id) == block and workspace.id > highest then
      highest = workspace.id
    end
  end

  if highest < block * SLOTS + SLOTS then
    return highest + 1
  end

  for id = block * SLOTS + 1, block * SLOTS + SLOTS do
    if not hl.get_workspace(id) then
      return id
    end
  end

  return nil
end

local function target_monitor(name)
  if name then
    return hl.get_monitor(name)
  end

  return hl.get_active_monitor()
end

-- Annotate returned closures so hypr-keybindings can replay them via
-- `hyprctl dispatch "<expression>"`.
local function action(fn, expression)
  desktop.bind_expressions[fn] = expression
  return fn
end

local function literal(value)
  if value == nil then
    return "nil"
  end
  return string.format("%q", value)
end

-- Focus a slot (1..10) on the active monitor (or a named monitor).
function M.focus(slot, monitor_name)
  return action(function()
    local monitor = target_monitor(monitor_name)
    if not monitor then
      return
    end

    if not monitor.focused then
      hl.dispatch(hl.dsp.focus({ monitor = monitor.name }))
    end

    local id = M.workspace_id(monitor, slot)
    reclaim(monitor, id)
    hl.dispatch(hl.dsp.focus({ workspace = tostring(id) }))
  end, "desktop.workspaces.focus(" .. slot .. (monitor_name and ", " .. literal(monitor_name) or "") .. ")")
end

-- Move the active window to a slot (1..10) on the focused monitor.
function M.move_window(slot, follow)
  return action(function()
    local window = hl.get_active_window()
    local monitor = hl.get_active_monitor()
    if not window or not monitor then
      return
    end

    local id = M.workspace_id(monitor, slot)
    reclaim(monitor, id)
    hl.dispatch(hl.dsp.window.move({
      workspace = tostring(id),
      follow = follow ~= false,
      window = "address:" .. window.address,
    }))
  end, "desktop.workspaces.move_window(" .. slot .. (follow == false and ", false" or "") .. ")")
end

-- Move the active workspace to an adjacent monitor and adopt it into that
-- monitor's block when a slot is available.
function M.move_to_monitor(direction)
  return action(function()
    local workspace = hl.get_active_workspace()
    if not regular(workspace) then
      return
    end

    local target = hl.get_monitor(direction)
    if not target then
      return
    end

    local id = workspace.id
    local from = hl.get_active_monitor()
    hl.dispatch(hl.dsp.workspace.move({ monitor = target.name }))

    local moved = hl.get_workspace(id)
    if not moved or not moved.monitor or (from and moved.monitor.name == from.name) then
      return
    end

    if merged[id] then
      merged[id] = nil
      save_merged()
    end

    local monitors = connected()
    local by_connector = assign(monitors)
    local block = by_connector[moved.monitor.name]
    if block and block_of_id(id) ~= block then
      adopt(moved, block)
    end
    if from then
      settle(from, monitors, by_connector)
    end

    hl.dispatch(hl.dsp.focus({ workspace = tostring(moved.id) }))
  end, "desktop.workspaces.move_to_monitor(" .. literal(direction) .. ")")
end

-- Move the focused window onto the visible workspace of an adjacent monitor.
function M.move_window_to_monitor(direction)
  return action(function()
    local target = hl.get_monitor(direction)
    if target then
      hl.dispatch(hl.dsp.window.move({ monitor = target.name }))
    end
  end, "desktop.workspaces.move_window_to_monitor(" .. literal(direction) .. ")")
end

-- Reconcile workspace ownership across connected monitors on startup, reload,
-- and display hotplug events.
function M.reconcile(added, gone)
  local monitors = connected(gone)
  if #monitors == 0 then
    return
  end

  local by_connector, identities = assign(monitors)
  local focused_window = hl.get_active_window()
  local focused_monitor = hl.get_active_monitor()
  local focused_name = focused_monitor and focused_monitor.name
  local changed = false

  local function own_views()
    for _, monitor in ipairs(monitors) do
      local block = by_connector[monitor.name]
      local active = monitor.active_workspace
      local own = regular(active) and block_of_id(active.id) == block

      local guest = regular(active)
        and not owner(active.id, monitors, by_connector)
        and monitor.name ~= added
        and (active.windows or 0) > 0

      if not own and not guest then
        show(monitor, home(monitor, block))
        changed = true
      end
    end
  end

  local function place()
    for _, workspace in ipairs(hl.get_workspaces()) do
      if regular(workspace) and workspace.monitor and (workspace.windows or 0) > 0 then
        local home_monitor = owner(workspace.id, monitors, by_connector)
        if home_monitor and home_monitor.name ~= workspace.monitor.name then
          local here = by_connector[workspace.monitor.name]
          if added or not here or not adopt(workspace, here) then
            hl.dispatch(hl.dsp.workspace.move({
              workspace = tostring(workspace.id),
              monitor = home_monitor.name,
            }))
          end
          changed = true
        end
      end
    end
  end

  local function restore()
    local ids = {}
    for id in pairs(merged) do
      ids[#ids + 1] = id
    end
    table.sort(ids)

    for _, id in ipairs(ids) do
      local origin = merged[id]
      local monitor = nil
      for _, candidate in ipairs(monitors) do
        if identities[candidate.name] == origin.identity then
          monitor = candidate
        end
      end

      if monitor then
        merged[id] = nil
        save_merged()

        local workspace = hl.get_workspace(id)
        if regular(workspace) then
          if not workspace.monitor or workspace.monitor.name ~= monitor.name then
            hl.dispatch(hl.dsp.workspace.move({ workspace = tostring(id), monitor = monitor.name }))
          end

          if block_of_id(origin.id) == by_connector[monitor.name] and not hl.get_workspace(origin.id) then
            renumber(workspace, origin.id)
          elseif block_of_id(id) ~= by_connector[monitor.name] then
            adopt(workspace, by_connector[monitor.name])
          end
          changed = true
        end
      end
    end
  end

  local function merge()
    local guests = {}
    for _, workspace in ipairs(hl.get_workspaces()) do
      if regular(workspace)
        and workspace.monitor
        and (workspace.windows or 0) > 0
        and not owner(workspace.id, monitors, by_connector)
        and by_connector[workspace.monitor.name]
      then
        guests[#guests + 1] = workspace
      end
    end
    table.sort(guests, function(left, right)
      return left.id < right.id
    end)

    for _, workspace in ipairs(guests) do
      local old = workspace.id
      local id = append_slot(by_connector[workspace.monitor.name])
      if id then
        local origin = merged[old]
        local identity = identity_of_block(block_of_id(old))
        if not origin and identity then
          merged[old] = { id = old, identity = identity }
        end
        renumber(workspace, id)
        save_merged()
        changed = true
      end
    end
  end

  restore()

  if added then
    own_views()
  end
  place()
  merge()
  own_views()

  if changed then
    if focused_window and hl.get_window("address:" .. focused_window.address) then
      hl.dispatch(hl.dsp.focus({ window = "address:" .. focused_window.address }))
    elseif focused_name and focused_name ~= gone and hl.get_monitor(focused_name) then
      hl.dispatch(hl.dsp.focus({ monitor = focused_name }))
    end
  end
end

-- =============================================================================
-- Persisted Per-Monitor Settings (~/.local/state/desktop/monitors/settings)
-- =============================================================================

local monitor_settings = {}

local function split_tabs(line)
  local fields = {}
  local start = 1
  while true do
    local tab = line:find("\t", start, true)
    if not tab then
      fields[#fields + 1] = line:sub(start)
      break
    end
    fields[#fields + 1] = line:sub(start, tab - 1)
    start = tab + 1
  end
  return fields
end

local function normalize_identity(value)
  return (value or ""):gsub("\r$", ""):gsub("[\t\n]", " ")
end

local function load_settings()
  local saved = {}
  local order = {}
  local file = io.open(SETTINGS_FILE, "r")
  if not file then
    return saved, order
  end

  for line in file:lines() do
    local clean_line = line:gsub("\r$", "")
    if clean_line ~= "" then
      local fields = split_tabs(clean_line)
      if #fields >= 4 then
        local mode = fields[1] or ""
        local position = fields[2] or ""
        local scale_str = fields[3] or ""
        local transform_str = #fields >= 5 and (fields[4] or "") or ""
        local identity = normalize_identity(fields[#fields])

        if identity ~= "" then
          local valid_mode = (mode:match("^%d+x%d+$") or mode:match("^%d+x%d+@[%d%.]+$")) and mode or ""
          local valid_pos = position:match("^%-?%d+x%-?%d+$") and position or ""
          local scale = tonumber(scale_str)
          if not scale or scale <= 0 then
            scale = nil
          end
          local transform = tonumber(transform_str)
          if not transform or transform < 0 or transform > 7 or math.floor(transform) ~= transform then
            transform = nil
          end

          if not saved[identity] then
            order[#order + 1] = identity
          end
          saved[identity] = {
            mode = valid_mode,
            position = valid_pos,
            scale = scale,
            transform = transform,
          }
        end
      end
    end
  end

  file:close()
  return saved, order
end

local function parse_mode(mode)
  if not mode or mode == "" or mode == "preferred" then
    return nil
  end
  local w, h, r = mode:match("^(%d+)x(%d+)@([%d%.]+)$")
  if w then
    return tonumber(w), tonumber(h), tonumber(r)
  end
  w, h = mode:match("^(%d+)x(%d+)$")
  if w then
    return tonumber(w), tonumber(h), nil
  end
  return nil
end

local function parse_position(pos)
  if not pos or pos == "" or pos == "auto" then
    return nil
  end
  local x, y = pos:match("^(%-?%d+)x(%-?%d+)$")
  if x then
    return tonumber(x), tonumber(y)
  end
  return nil
end

local function monitor_matches(monitor, spec)
  local w, h, r = parse_mode(spec.mode)
  if w and (monitor.width ~= w or monitor.height ~= h) then
    return false
  end
  if r and type(monitor.refresh_rate) == "number" and math.abs(monitor.refresh_rate - r) >= 0.5 then
    return false
  end

  local x, y = parse_position(spec.position)
  if x and (monitor.x ~= x or monitor.y ~= y) then
    return false
  end

  if type(spec.scale) == "number" and type(monitor.scale) == "number" and math.abs(monitor.scale - spec.scale) >= 0.01 then
    return false
  end

  if type(spec.transform) == "number" and monitor.transform ~= spec.transform then
    return false
  end

  return true
end

function monitor_settings.load()
  return load_settings()
end

function monitor_settings.update_gdk_scale()
  local min_scale = nil
  for _, monitor in ipairs(connected()) do
    if type(monitor.scale) == "number" and monitor.scale > 0 then
      if not min_scale or monitor.scale < min_scale then
        min_scale = monitor.scale
      end
    end
  end

  if not min_scale then
    local saved = load_settings()
    for _, entry in pairs(saved) do
      if type(entry.scale) == "number" and entry.scale > 0 then
        if not min_scale or entry.scale < min_scale then
          min_scale = entry.scale
        end
      end
    end
  end

  if min_scale then
    local gdk_scale = math.max(1, math.floor(min_scale))
    hl.env("GDK_SCALE", tostring(gdk_scale))
  end
end

local function valid_connector(name)
  return type(name) == "string" and name:match("^[A-Za-z0-9._-]+$") ~= nil
end

local function load_mirror_state()
  local by_ext = {}
  local list = {}
  local file = io.open(MIRROR_FLAG, "r")
  if not file then
    return by_ext, list
  end

  for line in file:lines() do
    local clean = line:gsub("\r$", "")
    if clean ~= "" then
      local ext, src = clean:match("^([^\t]+)\t([^\t]+)$")
      if not ext then
        ext = clean
        src = nil
      end
      if valid_connector(ext) and (not src or valid_connector(src)) then
        if not by_ext[ext] then
          by_ext[ext] = src or true
          list[#list + 1] = { external = ext, internal = src }
        end
      end
    end
  end

  file:close()
  return by_ext, list
end

local function load_clamshell_state()
  local file = io.open(CLAMSHELL_FLAG, "r")
  if not file then
    return nil
  end
  local line = file:read("*l")
  file:close()
  if not line then
    return nil
  end
  local name = line:gsub("\r$", "")
  if valid_connector(name) then
    return name
  end
  return nil
end

local function resolve_internal_name(all_monitors)
  for _, monitor in ipairs(all_monitors) do
    if is_internal(monitor) then
      return monitor.name
    end
  end
  for connector in pairs(current) do
    if connector:match("^eDP") or connector:match("^LVDS") or connector:match("^DSI") then
      return connector
    end
  end
  return nil
end

function monitor_settings.apply(opts)
  opts = opts or {}
  local saved, order = load_settings()
  local all_monitors = hl.get_monitors()
  local monitors = connected(opts.gone)
  local mirrored_by_ext, mirrored_list = load_mirror_state()
  local clamshell_output = load_clamshell_state()

  -- Safety check: never honor clamshell disable unless another output exists.
  if clamshell_output and #all_monitors > 0 then
    local has_other = false
    for _, monitor in ipairs(all_monitors) do
      if monitor.name ~= clamshell_output and monitor.name ~= opts.gone and monitor.name ~= "FALLBACK" then
        has_other = true
        break
      end
    end
    if not has_other then
      clamshell_output = nil
    end
  end

  -- Clamshell and mirroring are mutually exclusive (cannot mirror a disabled panel).
  if clamshell_output then
    mirrored_by_ext = {}
    mirrored_list = {}
  end

  local active_monitors = {}
  for _, monitor in ipairs(monitors) do
    if not mirrored_by_ext[monitor.name] and monitor.name ~= clamshell_output then
      active_monitors[#active_monitors + 1] = monitor
    end
  end

  local covered_identities = {}
  local connector_by_identity = {}
  for connector, identity in pairs(current) do
    connector_by_identity[normalize_identity(identity)] = connector
  end

  if #active_monitors > 0 then
    local identities = identities_of(active_monitors)
    for _, monitor in ipairs(active_monitors) do
      local identity = normalize_identity(identities[monitor.name])
      covered_identities[identity] = true
      if not opts.target or monitor.name == opts.target then
        local entry = saved[identity]
        if entry then
          local spec = {
            output = monitor.name,
            mode = entry.mode ~= "" and entry.mode or "preferred",
            position = (#active_monitors > 1 and entry.position ~= "") and entry.position or "auto",
            scale = entry.scale or "auto",
          }
          if entry.transform ~= nil then
            spec.transform = entry.transform
          end

          if not opts.only_if_changed or not monitor_matches(monitor, spec) then
            hl.monitor(spec)
          end
        end
      end
    end
  end

  -- At config load / full reload time (no opts.only_if_changed and no opts.target),
  -- also register saved rules by physical EDID description for any display not
  -- currently enabled (early startup, hotplug, or returning from un-mirror / clamshell)
  -- so it comes up directly into its saved mode, position, scale, and transform.
  if not opts.only_if_changed and not opts.target then
    for _, identity in ipairs(order) do
      if not covered_identities[identity] then
        local known_conn = connector_by_identity[identity]
        if (not known_conn or (not mirrored_by_ext[known_conn] and known_conn ~= clamshell_output)) then
          local entry = saved[identity]
          local output = nil
          if not identity:match(" #%d+$") then
            output = "desc:" .. identity
          elseif known_conn then
            output = known_conn
          end

          if output then
            local spec = {
              output = output,
              mode = entry.mode ~= "" and entry.mode or "preferred",
              position = entry.position ~= "" and entry.position or "auto",
              scale = entry.scale or "auto",
            }
            if entry.transform ~= nil then
              spec.transform = entry.transform
            end
            hl.monitor(spec)
          end
        end
      end
    end
  end

  -- Apply active mirror rules after saved settings so reloads preserve mirror mode.
  if #mirrored_list > 0 then
    local fallback_internal = resolve_internal_name(all_monitors)
    local by_name = {}
    for _, monitor in ipairs(all_monitors) do
      by_name[monitor.name] = monitor
    end
    for _, item in ipairs(mirrored_list) do
      local ext = item.external
      local src = item.internal or fallback_internal
      if src and src ~= ext and (not opts.target or opts.target == ext) then
        local existing = by_name[ext]
        if not opts.only_if_changed or not (existing and existing.is_mirror) then
          hl.monitor({
            output = ext,
            mode = "preferred",
            position = "auto",
            scale = 1,
            mirror = src,
          })
        end
      end
    end
  end

  -- Apply clamshell disable rule when lid is closed and docked to an external display.
  if clamshell_output and (not opts.target or opts.target == clamshell_output) then
    hl.monitor({
      output = clamshell_output,
      disabled = true,
    })
  end

  monitor_settings.update_gdk_scale()
end

-- Register saved monitor rules at config load time (startup & hyprctl reload).
monitor_settings.apply()

hl.on("hyprland.start", function()
  merged = {}
  save_merged()
  monitor_settings.apply({ only_if_changed = true })
  M.reconcile()
end)

hl.on("workspace.created", function(workspace)
  if workspace and merged[workspace.id] then
    merged[workspace.id] = nil
    save_merged()
  end
end)

hl.on("config.reloaded", function()
  monitor_settings.update_gdk_scale()
  M.reconcile()
end)

hl.on("monitor.added", function(monitor)
  local name = monitor and monitor.name
  monitor_settings.apply({ only_if_changed = true })
  M.reconcile(name)
end)

-- Defer removal reconciliation until monitor teardown finishes.
hl.on("monitor.removed", function(monitor)
  local name = monitor and monitor.name
  hl.timer(function()
    monitor_settings.apply({ gone = name, only_if_changed = true })
    M.reconcile(nil, name)
  end, { type = "oneshot", timeout = 1 })
end)

desktop.workspaces = M
desktop.monitor_settings = monitor_settings

return M
