# Compress a file or directory into a .tar.gz archive
compress() {
  if (( $# == 0 )); then
    echo "Usage: compress <file_or_dir>" >&2
    return 1
  fi
  local target="${1%/}"
  tar -czf "${target}.tar.gz" "$target"
}

# Create or switch to a git worktree in a sibling directory
ga() {
  if [[ -z ${1-} ]]; then
    echo "Usage: ga <branch-name>" >&2
    return 1
  fi

  local branch="$1"
  local root repo_name safe_branch worktree_dir
  root=$(git rev-parse --show-toplevel 2>/dev/null) || {
    echo "Error: Not inside a git repository" >&2
    return 1
  }

  repo_name=$(basename "$root")
  safe_branch="${branch//\//-}"
  worktree_dir="$(dirname "$root")/${repo_name}--${safe_branch}"

  if [[ -d $worktree_dir ]]; then
    cd "$worktree_dir" || return
    return 0
  fi

  if git show-ref --verify --quiet "refs/heads/$branch"; then
    git worktree add "$worktree_dir" "$branch" || return
  else
    git worktree add -b "$branch" "$worktree_dir" || return
  fi

  cd "$worktree_dir" || return
}

# Remove a git worktree (defaults to the current linked worktree)
gd() {
  local target="${1-}"
  local current_top main_dir
  current_top=$(git rev-parse --show-toplevel 2>/dev/null) || {
    echo "Error: Not inside a git repository" >&2
    return 1
  }
  main_dir=$(git worktree list --porcelain | awk 'NR==1 { sub(/^worktree /, ""); print }')

  if [[ -z $target ]]; then
    if [[ $current_top == "$main_dir" ]]; then
      echo "Usage: gd <worktree-path-or-branch> (or run inside a linked worktree)" >&2
      return 1
    fi
    target="$current_top"
    cd "$main_dir" || return
  elif [[ ! -d $target ]]; then
    local repo_name safe_branch candidate
    repo_name=$(basename "$main_dir")
    safe_branch="${target//\//-}"
    candidate="$(dirname "$main_dir")/${repo_name}--${safe_branch}"
    [[ -d $candidate ]] && target="$candidate"
  fi

  git worktree remove "$target"
}

# Forward a remote port to localhost via SSH in the background
fip() {
  if (( $# < 2 )); then
    echo "Usage: fip <ssh-host> <remote-port> [local-port]" >&2
    return 1
  fi
  local host="$1"
  local remote_port="$2"
  local local_port="${3:-$remote_port}"
  ssh -fNT -L "${local_port}:127.0.0.1:${remote_port}" "$host" &&
    echo "Forwarding localhost:${local_port} -> ${host}:${remote_port}"
}

# List active background SSH local port forwards
lip() {
  pgrep -af 'ssh -fNT -L' || echo "No active SSH port forwards"
}

# Stop an active SSH local port forward by local port
dip() {
  if [[ -z ${1-} ]]; then
    echo "Usage: dip <local-port>" >&2
    return 1
  fi
  pkill -f "ssh -fNT -L ${1}:" && echo "Stopped forward on localhost:${1}" ||
    echo "No SSH port forward found on localhost:${1}" >&2
}
