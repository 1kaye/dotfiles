-- Environment variables and compositor ecosystem defaults.

-- Cursor sizing.
hl.env("XCURSOR_SIZE", "24")
hl.env("HYPRCURSOR_SIZE", "24")

-- Prefer native Wayland backends across toolkits and browsers.
hl.env("GDK_BACKEND", "wayland,x11,*")
hl.env("QT_QPA_PLATFORM", "wayland;xcb")
hl.env("MOZ_ENABLE_WAYLAND", "1")
hl.env("ELECTRON_OZONE_PLATFORM_HINT", "wayland")
hl.env("OZONE_PLATFORM", "wayland")
hl.env("XDG_SESSION_TYPE", "wayland")

-- Desktop identification for portals and screen sharing.
hl.env("XDG_CURRENT_DESKTOP", "Hyprland")
hl.env("XDG_SESSION_DESKTOP", "Hyprland")

-- Prepend ~/.local/bin so keybind dispatchers resolve user scripts reliably.
local home = os.getenv("HOME") or ""
if home ~= "" then
  local local_bin = home .. "/.local/bin"
  local kept = {}
  for entry in (os.getenv("PATH") or "/usr/local/bin:/usr/bin"):gmatch("[^:]+") do
    if entry ~= local_bin then
      kept[#kept + 1] = entry
    end
  end
  table.insert(kept, 1, local_bin)
  hl.env("PATH", table.concat(kept, ":"))
end

hl.config({
  xwayland = {
    force_zero_scaling = true,
  },

  ecosystem = {
    no_update_news = true,
    no_donation_nag = true,
  },
})
