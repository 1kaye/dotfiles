#!/bin/bash
themes_dir="$HOME/.config/desktop/themes"
[[ -d $themes_dir ]] || exit 0
for dir in "$themes_dir"/*/; do
  [[ -d $dir ]] || continue
  dir="${dir%/}"
  [[ -f "$dir/colors.toml" ]] || continue
  thumb=""
  for candidate in "$dir/preview.png" "$dir/preview.jpg" "$dir/preview.webp"; do
    [[ -f $candidate ]] && { thumb="$candidate"; break; }
  done
  if [[ -z $thumb && -d "$dir/backgrounds" ]]; then
    thumb=$(find -L "$dir/backgrounds" -maxdepth 1 -type f \
      \( -iname '*.jpg' -o -iname '*.jpeg' -o -iname '*.png' -o -iname '*.webp' -o -iname '*.bmp' \) \
      2>/dev/null | sort | head -n 1)
  fi
  printf '%s\t%s\n' "$dir" "$thumb"
done | sort
