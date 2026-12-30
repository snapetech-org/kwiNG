#!/bin/sh
# SPDX-FileCopyrightText: 2026 SnapeTech contributors
# SPDX-License-Identifier: GPL-3.0-only
set -eu

mode=
variable=
module=
for argument do
    case "$argument" in
        --version) mode=version ;;
        --modversion) mode=modversion ;;
        --exists) mode=exists ;;
        --variable=*) mode=variable; variable=${argument#--variable=} ;;
        x11|x11-xcb|fontconfig|xkbcommon|wayland-client|wayland-cursor|wayland-egl|wayland-server)
            module=$argument
            ;;
    esac
done

if [ "$mode" = version ]; then
    printf '%s\n' '0.29.2'
    exit 0
fi

case "$module" in
    x11) libdir=/usr/X11R6/lib; libraries='-lX11' ;;
    x11-xcb) libdir=/usr/X11R6/lib; libraries='-lX11-xcb' ;;
    fontconfig) libdir=/usr/X11R6/lib; libraries='-lfontconfig' ;;
    xkbcommon) libdir=/usr/local/lib; libraries='-lxkbcommon' ;;
    wayland-client) libdir=/usr/local/lib; libraries='-lwayland-client' ;;
    wayland-cursor) libdir=/usr/local/lib; libraries='-lwayland-cursor' ;;
    wayland-egl) libdir=/usr/local/lib; libraries='-lwayland-egl' ;;
    wayland-server) libdir=/usr/local/lib; libraries='-lwayland-server' ;;
    *) exit 1 ;;
esac

case "$mode" in
    modversion) printf '%s\n' '1.0.0' ;;
    exists) ;;
    variable)
        if [ "$variable" != libdir ]; then
            exit 1
        fi
        printf '%s\n' "$libdir"
        ;;
    *) printf '%s\n' "-I${libdir%/lib}/include -L$libdir $libraries" ;;
esac
