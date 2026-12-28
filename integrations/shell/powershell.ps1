# SPDX-License-Identifier: MIT
# Review and paste in an interactive PowerShell ConsoleHost with PSReadLine.
if ($Host.Name -ne 'ConsoleHost' -or -not (Get-Module -Name PSReadLine)) {
    Write-Warning 'kwiNG Command Timeline needs PowerShell ConsoleHost with PSReadLine loaded.'
} elseif (-not (Test-Path Variable:global:__KWI_TIMELINE_POWERSHELL)) {
    $Global:__KWI_TIMELINE_POWERSHELL = $true
    $Global:__KWI_TIMELINE_ORIGINAL_PROMPT = (Get-Item Function:prompt).ScriptBlock
    $Global:__KWI_TIMELINE_ORIGINAL_READLINE = (Get-Item Function:PSConsoleHostReadLine).ScriptBlock
    $Global:__KWI_TIMELINE_LAST_HISTORY_ID = -1

    function Global:PSConsoleHostReadLine {
        $commandLine = $Global:__KWI_TIMELINE_ORIGINAL_READLINE.Invoke()
        if (-not [string]::IsNullOrWhiteSpace($commandLine)) {
            [Console]::Write("$([char]27)]133;C$([char]7)")
        }
        return $commandLine
    }

    function Global:prompt {
        $commandSucceeded = $Global:?
        $lastHistoryEntry = Get-History -Count 1
        $out = ''

        if ($Global:__KWI_TIMELINE_LAST_HISTORY_ID -ne -1) {
            if ($null -eq $lastHistoryEntry -or
                $lastHistoryEntry.Id -eq $Global:__KWI_TIMELINE_LAST_HISTORY_ID) {
                # Ctrl+C or an empty line: finish without inventing a status.
                $out += "$([char]27)]133;D$([char]7)"
            } else {
                $exitCode = $null
                if ($commandSucceeded) {
                    $exitCode = 0
                } elseif ($Error.Count -gt 0 -and
                          $Error[0].InvocationInfo.HistoryId -eq $lastHistoryEntry.Id) {
                    # PowerShell errors have no process exit code.
                    $exitCode = $null
                } else {
                    $exitCode = $Global:LASTEXITCODE
                }

                if ($null -ne $exitCode -and $exitCode -ge 0 -and $exitCode -le 255) {
                    $out += "$([char]27)]133;D;$exitCode$([char]7)"
                } else {
                    $out += "$([char]27)]133;D$([char]7)"
                }
            }
        }

        $out += "$([char]27)]133;A$([char]7)"
        [Console]::Write($out)
        $promptText = @($Global:__KWI_TIMELINE_ORIGINAL_PROMPT.Invoke()) -join ''
        if ($null -eq $lastHistoryEntry) {
            $Global:__KWI_TIMELINE_LAST_HISTORY_ID = -1
        } else {
            $Global:__KWI_TIMELINE_LAST_HISTORY_ID = $lastHistoryEntry.Id
        }
        return $promptText + "$([char]27)]133;B$([char]7)"
    }
}
