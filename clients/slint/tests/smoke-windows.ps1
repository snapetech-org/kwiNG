# SPDX-FileCopyrightText: 2026 SnapeTech contributors
# SPDX-License-Identifier: GPL-3.0-only
param(
    [Parameter(Mandatory = $true)]
    [string] $Executable,
    [ValidateRange(1, 300)]
    [int] $TimeoutSeconds = 120
)

$ErrorActionPreference = 'Stop'
$resolvedExecutable = (Resolve-Path -LiteralPath $Executable).Path
$stderr = [IO.Path]::GetTempFileName()
$process = $null

try {
    # Share the console so only the application's own window can satisfy the test.
    $process = Start-Process -FilePath $resolvedExecutable -NoNewWindow -RedirectStandardError $stderr -PassThru
    $timer = [Diagnostics.Stopwatch]::StartNew()
    while ($timer.Elapsed.TotalSeconds -lt $TimeoutSeconds) {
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

    throw "No titled kwiNG window after ${TimeoutSeconds}s (session $($process.SessionId), handle $($process.MainWindowHandle), backend $env:SLINT_BACKEND)."
}
catch {
    Get-Content -LiteralPath $stderr -Tail 15 -ErrorAction SilentlyContinue | ForEach-Object { Write-Host "Slint stderr | $_" }
    throw
}
finally {
    if ($null -ne $process) {
        $process.Refresh()
        if (-not $process.HasExited) {
            Stop-Process -InputObject $process -Force
            [void] $process.WaitForExit(5000)
        }
        $process.Dispose()
    }
    Remove-Item -LiteralPath $stderr -Force -ErrorAction SilentlyContinue
}
