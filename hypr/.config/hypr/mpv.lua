-- Window rules for mpv (media player): always open floating, centered, and preserve aspect ratio.

hl.window_rule({
  match = { class = "^mpv$" },
  float = true,
  center = true,
  keep_aspect_ratio = true,
})
