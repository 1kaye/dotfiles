-- Window rules for Nautilus, GNOME utilities, and GTK file dialogs.

-- Subtle transparency (active 0.985, inactive 0.96) for Nautilus.
hl.window_rule({
  match = { class = "(org\\.gnome\\.Nautilus)" },
  opacity = "0.985 0.96",
  tag = "+transparent-window",
})

-- Previewer, document viewer, and GTK file portals open floating.
hl.window_rule({
  match = { class = "(org\\.gnome\\.NautilusPreviewer|org\\.gnome\\.Papers|xdg-desktop-portal-gtk)" },
  tag = "+floating-window",
})

-- Nautilus open/save file picker dialogs open floating.
hl.window_rule({
  match = {
    class = "(org\\.gnome\\.Nautilus)",
    title = "^(Open.*Files?|Open [F|f]older.*|Save.*Files?|Save.*As|Save|All Files|.*wants to [open|save].*|[C|c]hoose.*)",
  },
  tag = "+floating-window",
})
