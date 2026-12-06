-- Session startup commands (polkit, notifications, lock, and idle are managed by Quickshell).

hl.on("hyprland.start", function()
  -- Export Hyprland environment to systemd user services and D-Bus.
  hl.exec_cmd("dbus-update-activation-environment --systemd --all")

  -- Launch Quickshell top bar, panels, menus, polkit, notifications, lock, and idle.
  hl.exec_cmd("command -v qs >/dev/null 2>&1 && uwsm-app -a qs -- env QT_QUICK_BACKEND=software MALLOC_CONF=narenas:2,tcache_max:4096,background_thread:true,dirty_decay_ms:1000,muzzy_decay_ms:0,thp:never qs")

  -- Restore current theme wallpaper via swaybg.
  hl.exec_cmd("command -v theme-bg-set >/dev/null 2>&1 && theme-bg-set --restore")

  -- Apply remembered AC/battery power profile.
  hl.exec_cmd("command -v power-profile >/dev/null 2>&1 && power-profile init")

  -- Start suspend-lock delay inhibitor service so lid-close/suspend always locks cleanly.
  hl.exec_cmd("systemctl --user start desktop-sleep-lock.service")

  -- Start monitor hotplug, clamshell, and ghost-HDMI watchdog service.
  hl.exec_cmd("systemctl --user start desktop-monitor-watch.service")
end)
