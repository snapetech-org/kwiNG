# SPDX-License-Identifier: MIT
# Review and paste only in an interactive tcsh shell without OSC 133 hooks or
# custom precmd/postcmd aliases. This replaces both special aliases for this
# shell session; merge the printf commands into custom aliases by hand.
if ($?prompt) then
    if ($?__KWI_TIMELINE_TCSH) then
        echo "kwiNG Command Timeline is already enabled in this tcsh session."
    else
        set __KWI_TIMELINE_TCSH = 1
        alias postcmd 'printf "\033]133;C\007"'
        alias precmd 'set __kwi_timeline_status = $status; printf "\033]133;D;%d\007\033]133;A\007" $__kwi_timeline_status'
    endif
endif
