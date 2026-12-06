# Prepend user local binaries to PATH if not already present
case ":$PATH:" in
  *":$HOME/.local/bin:"*) ;;
  *) export PATH="$HOME/.local/bin:$PATH" ;;
esac

# Use terminal ANSI colors in bat
export BAT_THEME="ansi"

# Colored man pages via bat when available
if command -v bat &>/dev/null; then
  export MANROFFOPT="-c"
  export MANPAGER="sh -c 'col -bx | bat -l man -p'"
fi

# Sensible default editor detection
if [[ -z ${EDITOR-} ]]; then
  if command -v nvim &>/dev/null; then
    export EDITOR="nvim"
  elif command -v vim &>/dev/null; then
    export EDITOR="vim"
  elif command -v nano &>/dev/null; then
    export EDITOR="nano"
  fi
fi

if [[ -n ${EDITOR-} && -z ${SUDO_EDITOR-} ]]; then
  export SUDO_EDITOR="$EDITOR"
fi
