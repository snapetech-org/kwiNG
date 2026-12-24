# SPDX-License-Identifier: MIT
# Review and source/paste in an interactive Zsh shell without OSC 133 hooks.
if [[ -o interactive && -z ${__KWI_TIMELINE_ZSH-} ]]; then
  typeset -g __KWI_TIMELINE_ZSH=1
  __kwi_timeline_precmd() {
    local code=$?
    builtin printf '\033]133;D;%d\007\033]133;A\007' "$code"
    return 0
  }
  __kwi_timeline_preexec() {
    builtin printf '\033]133;C\007'
    return 0
  }
  typeset -ga precmd_functions preexec_functions
  precmd_functions=(__kwi_timeline_precmd "${precmd_functions[@]}")
  preexec_functions=(__kwi_timeline_preexec "${preexec_functions[@]}")
fi
