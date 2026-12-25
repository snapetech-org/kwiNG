<!-- SPDX-FileCopyrightText: 2026 SnapeTech contributors
     SPDX-License-Identifier: CC0-1.0 -->

# Emacs integration

Load `kwing.el` from your Emacs configuration or add this directory to
`load-path` and require the feature:

```elisp
(add-to-list 'load-path "/path/to/kwiNG/integrations/emacs")
(require 'kwing)
```

The integration provides:

- `M-x kwing-open-project` to open the current project root, or the current
  directory when the buffer is outside a project.
- `M-x kwing-open-buffer-directory` to open the current file's parent
  directory.
- `M-x kwing-open-directory` to choose a local directory.

Set `kwing-executable` if kwiNG is not on `PATH`:

```elisp
(setq kwing-executable "/opt/kwiNG/bin/kwing")
```

The integration launches `kwing --new-tab --workdir DIRECTORY` using a process
argument list, without a shell. Remote TRAMP directories are refused so they
cannot be mistaken for local paths. For remote workspaces, use kwiNG's reviewed
SSH project flow.
