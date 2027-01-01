# SPDX-FileCopyrightText: 2026 SnapeTech contributors
# SPDX-License-Identifier: GPL-3.0-only
param(
    [Parameter(Mandatory = $true)]
    [string] $Executable,
    [ValidateRange(1, 300)]
    [int] $TimeoutSeconds = 120,
    [switch] $DesktopWorker,
    [string] $ResultFile,
    [string] $SlintBackend
)

$ErrorActionPreference = 'Stop'
$resolvedExecutable = (Resolve-Path -LiteralPath $Executable).Path

function Write-WorkerResult {
    param(
        [Parameter(Mandatory = $true)]
        [hashtable] $Result
    )

    if ([string]::IsNullOrWhiteSpace($ResultFile)) {
        throw 'The desktop worker requires a result file.'
    }
    $json = ConvertTo-Json -InputObject $Result -Compress
    $pendingFile = "$ResultFile.pending"
    [IO.File]::WriteAllText($pendingFile, $json, [Text.UTF8Encoding]::new($false))
    Move-Item -LiteralPath $pendingFile -Destination $ResultFile -Force
}

function Invoke-WindowSmoke {
    $stderr = [IO.Path]::GetTempFileName()
    $process = $null
    try {
        $process = Start-Process -FilePath $resolvedExecutable -PassThru -RedirectStandardError $stderr
        $sessionId = $process.SessionId
        if ($sessionId -eq 0) {
            throw 'The Slint client was launched in non-interactive Windows session 0.'
        }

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
                return @{
                    success = $true
                    sessionId = $sessionId
                    windowTitle = $windowTitle
                    elapsedMilliseconds = [Math]::Round($timer.Elapsed.TotalMilliseconds, 1)
                }
            }
            Start-Sleep -Milliseconds 250
        }

        throw "No titled kwiNG window after ${TimeoutSeconds}s (session $sessionId, handle $($process.MainWindowHandle), backend $env:SLINT_BACKEND)."
    }
    catch {
        $stderrTail = @(Get-Content -LiteralPath $stderr -Tail 15 -ErrorAction SilentlyContinue)
        $message = $_.Exception.Message
        if ($stderrTail.Count -gt 0) {
            $message += "`nSlint stderr:`n$($stderrTail -join "`n")"
        }
        throw $message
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
}

if ($DesktopWorker) {
    try {
        if (-not [string]::IsNullOrWhiteSpace($SlintBackend)) {
            $env:SLINT_BACKEND = $SlintBackend
        }
        $result = Invoke-WindowSmoke
        Write-Host "Slint Windows window appeared with title '$($result.windowTitle)' in interactive session $($result.sessionId) after $($result.elapsedMilliseconds) ms."
        Write-WorkerResult -Result $result
        exit 0
    }
    catch {
        $result = @{
            success = $false
            error = $_.Exception.Message
            sessionId = [Diagnostics.Process]::GetCurrentProcess().SessionId
        }
        Write-WorkerResult -Result $result
        Write-Error $result.error
        exit 1
    }
}

# The Actions runner is a Windows service in session 0. The Packer guest has a
# logged-on runner desktop, so use Task Scheduler's interactive token for the
# app smoke and keep the window test entirely inside the disposable guest.
$currentIdentity = [Security.Principal.WindowsIdentity]::GetCurrent()
$currentAccount = $currentIdentity.Name
$currentSid = $currentIdentity.User.Value
$explorers = @(Get-CimInstance -ClassName Win32_Process -Filter "Name = 'explorer.exe'" | Where-Object { $_.SessionId -gt 0 })
$matchingSessions = @(
    foreach ($explorer in $explorers) {
        $owner = Invoke-CimMethod -InputObject $explorer -MethodName GetOwner
        if ($owner.ReturnValue -eq 0 -and -not [string]::IsNullOrWhiteSpace($owner.User)) {
            $ownerAccount = [Security.Principal.NTAccount]::new("$($owner.Domain)\$($owner.User)")
            try {
                if ($ownerAccount.Translate([Security.Principal.SecurityIdentifier]).Value -eq $currentSid) {
                    $explorer.SessionId
                }
            }
            catch [Security.Principal.IdentityNotMappedException] {
                continue
            }
        }
    }
) | Sort-Object -Unique
if ($matchingSessions.Count -ne 1) {
    $sessionSummary = if ($matchingSessions.Count -eq 0) { 'none' } else { $matchingSessions -join ', ' }
    throw "Expected one logged-on interactive Explorer session for $currentAccount; found session IDs: $sessionSummary."
}

$taskName = "kwing-window-smoke-$PID-$([guid]::NewGuid().ToString('N').Substring(0, 8))"
$resultFile = Join-Path $env:RUNNER_TEMP "$taskName.json"
$scriptPath = (Resolve-Path -LiteralPath $PSCommandPath).Path
$workingDirectory = (Get-Location).Path
$powerShellPath = (Get-Command pwsh.exe -ErrorAction Stop).Source
$backendArguments = if ([string]::IsNullOrWhiteSpace($env:SLINT_BACKEND)) { '' } else { "-SlintBackend `"$env:SLINT_BACKEND`"" }
$arguments = "-NoLogo -NoProfile -NonInteractive -ExecutionPolicy Bypass -File `"$scriptPath`" -Executable `"$resolvedExecutable`" -TimeoutSeconds $TimeoutSeconds -DesktopWorker -ResultFile `"$resultFile`" $backendArguments"
$action = New-ScheduledTaskAction -Execute $powerShellPath -Argument $arguments -WorkingDirectory $workingDirectory
$principal = New-ScheduledTaskPrincipal -UserId $currentAccount -LogonType Interactive -RunLevel Limited
$settings = New-ScheduledTaskSettingsSet -ExecutionTimeLimit (New-TimeSpan -Minutes 4) -StartWhenAvailable

try {
    Register-ScheduledTask -TaskName $taskName -Action $action -Principal $principal -Settings $settings -Force | Out-Null
    Start-ScheduledTask -TaskName $taskName

    $deadline = [Diagnostics.Stopwatch]::StartNew()
    while ($deadline.Elapsed.TotalSeconds -lt ($TimeoutSeconds + 30)) {
        if (Test-Path -LiteralPath $resultFile) {
            $result = Get-Content -LiteralPath $resultFile -Raw | ConvertFrom-Json
            if (-not $result.success) {
                throw "Interactive Windows smoke failed in session $($result.sessionId): $($result.error)"
            }
            Write-Host "Slint Windows window appeared with title '$($result.windowTitle)' in interactive session $($result.sessionId) after $($result.elapsedMilliseconds) ms."
            return
        }
        Start-Sleep -Milliseconds 250
    }

    $task = Get-ScheduledTask -TaskName $taskName -ErrorAction SilentlyContinue
    $taskInfo = Get-ScheduledTaskInfo -TaskName $taskName -ErrorAction SilentlyContinue
    $taskState = if ($null -eq $task) { 'missing' } else { $task.State }
    $lastResult = if ($null -eq $taskInfo) { 'unknown' } else { $taskInfo.LastTaskResult }
    throw "Interactive Windows smoke produced no result after $($deadline.Elapsed.TotalSeconds)s (task state $taskState, last result $lastResult, target session $($matchingSessions[0]))."
}
finally {
    Stop-ScheduledTask -TaskName $taskName -ErrorAction SilentlyContinue
    Unregister-ScheduledTask -TaskName $taskName -Confirm:$false -ErrorAction SilentlyContinue
    Remove-Item -LiteralPath $resultFile -Force -ErrorAction SilentlyContinue
}
