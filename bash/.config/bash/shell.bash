# History control
shopt -s histappend
HISTCONTROL=ignoreboth
HISTSIZE=32768
HISTFILESIZE="${HISTSIZE}"

# Disable command path hashing so newly installed tools are found immediately
set +h

# Lazy-load bash-completion on first Tab completion to keep shell startup fast
if [[ -z ${BASH_COMPLETION_VERSINFO-} && -r /usr/share/bash-completion/bash_completion ]]; then
  _lazy_bash_completion() {
    complete -r -D 2>/dev/null
    unset -f _lazy_bash_completion
    # shellcheck source=/dev/null
    source /usr/share/bash-completion/bash_completion
    return 124
  }
  complete -D -F _lazy_bash_completion
fi
