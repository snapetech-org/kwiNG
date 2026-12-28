# SPDX-License-Identifier: MIT
# Review and paste once in an interactive Elvish session.
use str

set edit:before-readline = [ $@edit:before-readline {
    print "\e]133;A\a"
} ]

set edit:after-readline = [ $@edit:after-readline {|line|
    if (not-eq (str:trim-space $line) '') {
        var encoded = (str:replace "\\" "\\\\" $line)
        set encoded = (str:replace ";" "\\x3b" $encoded)
        set encoded = (str:replace " " "\\x20" $encoded)
        set encoded = (str:replace "\t" "\\x09" $encoded)
        set encoded = (str:replace "\n" "\\x0a" $encoded)
        set encoded = (str:replace "\r" "\\x0d" $encoded)
        print &sep='' "\e]633;E;" $encoded "\a\e]133;C\a"
    }
} ]

set edit:after-command = [ $@edit:after-command {|result|
    if (eq $result[error] $nil) {
        print "\e]133;D;0\a"
    } else {
        # Elvish reports an exception rather than a portable numeric status here.
        print "\e]133;D\a"
    }
} ]
