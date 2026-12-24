# SPDX-License-Identifier: MIT
# Review and source/paste in interactive Fish without OSC 133 hooks.
if status is-interactive; and not set -q __KWI_TIMELINE_FISH
    set -g __KWI_TIMELINE_FISH 1
    function __kwi_timeline_prompt --on-event fish_prompt
        builtin printf '\033]133;A\007'
    end
    function __kwi_timeline_preexec --on-event fish_preexec
        builtin printf '\033]133;C\007'
    end
    function __kwi_timeline_postexec --on-event fish_postexec
        set -l code $status
        builtin printf '\033]133;D;%d\007' $code
    end
end
