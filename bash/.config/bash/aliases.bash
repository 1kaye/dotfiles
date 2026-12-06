# File listing (eza when available, colored ls fallback)
if command -v eza &>/dev/null; then
  alias ls='eza -lh --group-directories-first --icons=auto'
  alias lsa='ls -a'
  alias lt='eza --tree --level=2 --long --icons --git'
  alias lta='lt -a'
else
  alias ls='ls --color=auto'
  alias lsa='ls -lah --color=auto'
fi

alias grep='grep --color=auto'

# Fuzzy file search & edit
if command -v fzf &>/dev/null; then
  if command -v bat &>/dev/null; then
    alias ff="fzf --preview 'bat --style=numbers --color=always {}'"
    eff() {
      local file
      file=$(fzf --preview 'bat --style=numbers --color=always {}') && "${EDITOR:-vi}" "$file"
    }
  else
    alias ff="fzf"
    eff() {
      local file
      file=$(fzf) && "${EDITOR:-vi}" "$file"
    }
  fi
fi

# Smart directory jumping via zoxide
if command -v zoxide &>/dev/null; then
  alias cd="zd"
  zd() {
    if (( $# == 0 )); then
      builtin cd ~ || return
    elif [[ -d $1 ]]; then
      builtin cd "$1" || return
    else
      z "$@" && printf '󱞩 ' && pwd || echo "Error: Directory not found"
    fi
  }
fi

# Open files/URLs detached from the shell
open() ( xdg-open "$@" >/dev/null 2>&1 & )

# Directory navigation
alias ..='cd ..'
alias ...='cd ../..'
alias ....='cd ../../..'

# Git shortcuts
alias g='git'
alias gcm='git commit -m'
alias gcam='git commit -a -m'
alias gcad='git commit -a --amend'

# Archive extraction
alias decompress='tar -xzf'
