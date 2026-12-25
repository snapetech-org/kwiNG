<!-- SPDX-FileCopyrightText: 2026 SnapeTech contributors
     SPDX-License-Identifier: CC0-1.0 -->

# Neovim integration

The plugin adds `:KwiNG [directory]` and `:KwiNGBufDir`. The first opens the
given directory, or Neovim's current working directory when omitted. The second
opens the current file's parent directory, falling back to the working
directory for an unnamed buffer. It uses Neovim's `nvim_create_user_command`
API (Neovim 0.7 or later). Paths are passed as separate process arguments; no
shell evaluates them.

Copy `plugin/kwing.lua` into `~/.config/nvim/plugin/`, or install this directory
with your Neovim package manager. Set `vim.g.kwing_executable` before the plugin
loads if `kwing` is not on `PATH`:

```lua
vim.g.kwing_executable = "/opt/kwiNG/bin/kwing"
```

The commands open a new kwiNG tab with `--workdir`. They do not send buffer
contents or editor credentials. A Neovim buffer opened through a remote plugin
or URI is not translated into an SSH session; choose a local directory or use
kwiNG's reviewed SSH project flow separately.
