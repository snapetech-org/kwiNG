# SPDX-License-Identifier: MIT
# Nushell emits OSC 133 and OSC 633 by default, plus OSC 7 on non-Windows.
# Paste these only if the corresponding terminal integration was disabled.
$env.config.shell_integration.osc133 = true
$env.config.shell_integration.osc633 = true
