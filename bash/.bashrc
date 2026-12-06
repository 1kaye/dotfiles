#
# ~/.bashrc
#

export EDITOR=nvim
export VISUAL=nvim
alias vim="nvim"

# If not running interactively, don't do anything
[[ $- != *i* ]] && return

for _bash_module in shell envs aliases fns init; do
  _bash_file="$HOME/.config/bash/${_bash_module}.bash"
  [[ -r $_bash_file ]] && source "$_bash_file"
done
unset _bash_module _bash_file
