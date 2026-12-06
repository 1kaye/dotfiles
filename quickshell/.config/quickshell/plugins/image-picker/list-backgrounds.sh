#!/bin/bash
state_dir="${XDG_STATE_HOME:-$HOME/.local/state}/desktop"
current_name=""
[[ -f "$state_dir/current/theme.name" ]] && current_name=$(cat "$state_dir/current/theme.name")
dirs=()
[[ -d "$state_dir/current/theme/backgrounds" ]] && dirs+=("$state_dir/current/theme/backgrounds")
[[ -n $current_name && -d "$HOME/.config/desktop/backgrounds/$current_name" ]] && dirs+=("$HOME/.config/desktop/backgrounds/$current_name")
[[ ${#dirs[@]} -eq 0 && -d "$HOME/.config/desktop/themes/tokyo-night/backgrounds" ]] && dirs+=("$HOME/.config/desktop/themes/tokyo-night/backgrounds")
for d in "${dirs[@]}"; do
  find -L "$d" -maxdepth 1 -type f \
    \( -iname '*.jpg' -o -iname '*.jpeg' -o -iname '*.png' -o -iname '*.webp' -o -iname '*.gif' -o -iname '*.bmp' \) \
    2>/dev/null
done | sort -u | while IFS= read -r img; do
  [[ -n $img ]] && printf '%s\t%s\n' "$img" "$img"
done
