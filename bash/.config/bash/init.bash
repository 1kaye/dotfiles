# Fast cached shell tool initialization

_bash_cache_dir="${XDG_CACHE_HOME:-$HOME/.cache}/bash"

# --- Starship prompt (cached, with pure-Bash EPOCHREALTIME timing) ---
if command -v starship &>/dev/null; then
  _starship_bin=$(command -v starship)
  _starship_cfg="${STARSHIP_CONFIG:-$HOME/.config/starship.toml}"
  _starship_cache="${_bash_cache_dir}/starship.bash"
  _starship_key=$(stat -c '%Y:%s' "$_starship_bin" 2>/dev/null)
  if [[ -r $_starship_cfg ]]; then
    _starship_key+="|$(stat -c '%Y:%s' "$_starship_cfg" 2>/dev/null)"
  fi

  if [[ ! -r $_starship_cache ]] || [[ $(head -n 1 "$_starship_cache" 2>/dev/null) != "# key:${_starship_key}" ]]; then
    mkdir -p "$_bash_cache_dir"
    {
      printf '# key:%s\n' "$_starship_key"
      starship init bash --print-full-init | sed \
        -e 's|\$(/usr/bin/starship time)|$((${EPOCHREALTIME/[.,]/}/1000))|g' \
        -e 's|\$(starship time)|$((${EPOCHREALTIME/[.,]/}/1000))|g' \
        -e 's|"\$(starship_preexec_ps0)"|${EPOCHREALTIME/[.,]/}/1000|g' \
        -e 's|\$(starship_preexec_ps0)|${EPOCHREALTIME/[.,]/}/1000|g' \
        -e 's|\*"starship_preexec_ps0"\*|*"STARSHIP_START_TIME"*|g'
    } >"${_starship_cache}.tmp" && mv -f "${_starship_cache}.tmp" "$_starship_cache"
  fi

  # shellcheck source=/dev/null
  source "$_starship_cache"
  unset _starship_bin _starship_cfg _starship_cache _starship_key
fi

# --- Zoxide (cached, with backgrounded directory tracking) ---
if command -v zoxide &>/dev/null; then
  _zoxide_bin=$(command -v zoxide)
  _zoxide_cache="${_bash_cache_dir}/zoxide.bash"
  _zoxide_key=$(stat -c '%Y:%s' "$_zoxide_bin" 2>/dev/null)

  if [[ ! -r $_zoxide_cache ]] || [[ $(head -n 1 "$_zoxide_cache" 2>/dev/null) != "# key:${_zoxide_key}" ]]; then
    mkdir -p "$_bash_cache_dir"
    {
      printf '# key:%s\n' "$_zoxide_key"
      zoxide init bash | sed \
        -e 's|\\command zoxide add -- "\$(__zoxide_pwd)"|(\\command zoxide add -- "$(__zoxide_pwd)" >/dev/null 2>\&1 \&)|g'
    } >"${_zoxide_cache}.tmp" && mv -f "${_zoxide_cache}.tmp" "$_zoxide_cache"
  fi

  # shellcheck source=/dev/null
  source "$_zoxide_cache"
  unset _zoxide_bin _zoxide_cache _zoxide_key
fi

unset _bash_cache_dir

# --- FZF key bindings only (Ctrl-R, Ctrl-T, Alt-C; skips slow completion) ---
if [[ -r /usr/share/fzf/key-bindings.bash ]]; then
  # shellcheck source=/dev/null
  source /usr/share/fzf/key-bindings.bash
fi

# --- Terminal window title via PS0 (and idle restore via starship precmd) ---
case "${TERM-}" in
  xterm*|foot*|rxvt*|screen*|tmux*|alacritty*|kitty*|ghostty*)
    _set_title() {
      local cmd
      cmd=$(HISTTIMEFORMAT='' builtin history 1)
      cmd=${cmd#"${cmd%%[![:space:]]*}"}
      cmd=${cmd#*[[:space:]]}
      cmd=${cmd#"${cmd%%[![:space:]]*}"}
      cmd=${cmd//$'\n'/ }
      [[ -n $cmd ]] && printf '\033]2;%s\007' "${cmd:0:64}"
    }
    _set_term_title_idle() {
      printf '\033]2;%s\007' "${PWD/#$HOME/\~}"
    }
    starship_precmd_user_func="_set_term_title_idle"
    if [[ ${PS0-} != *"_set_title"* ]]; then
      PS0+='$(_set_title)'
    fi
    ;;
esac

# --- Mise runtime manager (preserves user customization) ---
if command -v mise &>/dev/null; then
  eval "$(mise activate bash)"
fi
