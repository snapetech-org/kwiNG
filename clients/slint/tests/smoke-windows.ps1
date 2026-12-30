# SPDX-FileCopyrightText: 2026 SnapeTech contributors
# SPDX-License-Identifier: GPL-3.0-only
param(
    [Parameter(Mandatory = $true)]
    [string] $Executable
)

$ErrorActionPreference = 'Stop'
$resolvedExecutable = (Resolve-Path -LiteralPath $Executable).Path
$process = Start-Process -FilePath $resolvedExecutable -PassThru

try {
    for ($attempt = 0; $attempt -lt 40; $attempt++) {
        $process.Refresh()
        if ($process.HasExited) {
            throw "Slint client exited before opening a window (exit code $($process.ExitCode))."
        }
        if ($process.MainWindowHandle -ne [IntPtr]::Zero) {
            $windowTitle = $process.MainWindowTitle
            if ([string]::IsNullOrWhiteSpace($windowTitle)) {
                Start-Sleep -Milliseconds 250
                continue
            }
            if ($windowTitle -ne 'kwiNG') {
                throw "Slint opened a window with unexpected title '$windowTitle'."
            }
            Write-Host "Slint Windows window appeared with title '$windowTitle'."
            return
        }
        Start-Sleep -Milliseconds 250
    }

    throw 'Slint client did not open a Windows window within 10 seconds.'
}
finally {
    $process.Refresh()
    if (-not $process.HasExited) {
        Stop-Process -Id $process.Id -Force
        [void] $process.WaitForExit(5000)
    }
}
