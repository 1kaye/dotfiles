-- Window rules for mpv (media player): always open floating, centered, and preserve aspect ratio.

hl.window_rule({
  match = { class = "^mpv$" },
  float = true,
  center = true,
  keep_aspect_ratio = true,
})

-- Larger default size when launched empty via app launcher (pseudo-GUI).
hl.window_rule({
  match = { class = "^mpv$", title = "^No file - mpv$" },
  size = { 960, 540 },
  center = true,
})
