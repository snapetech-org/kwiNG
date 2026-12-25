<!-- SPDX-FileCopyrightText: 2026 SnapeTech contributors
     SPDX-License-Identifier: CC0-1.0 -->

# kwiNG integrations

Editor integrations use kwiNG's native command-line interface and keep paths
in separate process arguments.

| Integration | Guide | What it opens |
| --- | --- | --- |
| VS Code and VSCodium | [README](vscode/README.md) | Reviewed local, SSH, WSL, and container project roots |
| Neovim | [README](neovim/README.md) | A chosen directory, current working directory, or current buffer directory |
| Emacs | [README](emacs/README.md) | A project root, current buffer directory, or chosen local directory |
| Other IDEs | [Desktop automation](../docs/automation.md#editor-integrations) | A configured external tool using `kwing --new-tab --workdir DIRECTORY` |

All editor integrations start a new kwiNG workspace. They do not send editor
buffers, terminal content, or credentials. For remote development, use the
reviewed provider flow described by the editor-specific guide.
