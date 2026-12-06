-- Window rules for LocalSend: always open floating and centered.

hl.window_rule({
  match = { class = "^(org\\.localsend\\.localsend_app|localsend_app|localsend)$" },
  float = true,
  center = true,
})
