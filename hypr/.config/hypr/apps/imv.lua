-- Window rules for imv (image viewer): always open floating and centered.

hl.window_rule({
  match = { class = "^(imv|imv-wayland|imv-x11)$" },
  float = true,
  center = true,
  size = { 900, 600 },
})
