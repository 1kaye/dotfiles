-- Window rules for Chromium-based browsers (including brave-origin).

-- Force Chromium-based browsers to tile cleanly.
hl.window_rule({
  match = { class = "((google-)?[cC]hrom(e|ium)|[bB]rave-(browser|origin)|[mM]icrosoft-edge|Vivaldi-stable|helium)" },
  tag = "+chromium-based-browser",
})
hl.window_rule({ match = { tag = "chromium-based-browser" }, tile = true })

-- Hide browser screen-sharing indicator bars on a silent special workspace.
hl.window_rule({ match = { title = ".*is sharing.*" }, workspace = "special silent" })

-- Google Meet Picture-in-Picture overlay.
hl.window_rule({
  match = { tag = "chromium-based-browser", title = "^Meet - .+" },
  float = true,
  pin = true,
  size = { 600, 338 },
  keep_aspect_ratio = true,
  border_size = 0,
  move = { "(monitor_w-window_w-40)", "(monitor_h-window_h-40)" },
})
