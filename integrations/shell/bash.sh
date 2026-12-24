# SPDX-License-Identifier: MIT
# Review and source/paste in an interactive Bash 4.4+ shell without OSC 133 hooks.
if [[ $- == *i* && -z ${__KWI_TIMELINE_BASH-} ]]; then
  __KWI_TIMELINE_BASH=1
  __kwi_timeline_prompt() {
    local code=$?
    builtin printf '\033]133;D;%d\007\033]133;A\007' "$code"
    return "$code"
  }
  PROMPT_COMMAND=(__kwi_timeline_prompt "${PROMPT_COMMAND[@]}")
  PS0=$'\e]133;C\a'"${PS0-}"
fi
