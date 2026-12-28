# SPDX-License-Identifier: MIT
# Review and paste in an interactive PowerShell ConsoleHost with PSReadLine.
if ($Host.Name -ne 'ConsoleHost' -or -not (Get-Module -Name PSReadLine)) {
    Write-Warning 'kwiNG Command Timeline needs PowerShell ConsoleHost with PSReadLine loaded.'
} elseif (-not (Test-Path Variable:global:__KWI_TIMELINE_POWERSHELL)) {
    $Global:__KWI_TIMELINE_POWERSHELL = $true
    $Global:__KWI_TIMELINE_ORIGINAL_PROMPT = (Get-Item Function:prompt).ScriptBlock
    $Global:__KWI_TIMELINE_ORIGINAL_READLINE = (Get-Item Function:PSConsoleHostReadLine).ScriptBlock
    $Global:__KWI_TIMELINE_LAST_HISTORY_ID = -1
    $Global:__KWI_TIMELINE_ERROR_BEFORE_READ = $null

    function Global:__KWI_TIMELINE_ESCAPE_COMMAND {
        param([string]$CommandLine)
        $builder = [System.Text.StringBuilder]::new()
        foreach ($character in $CommandLine.ToCharArray()) {
            $code = [int]$character
            if ($character -eq '\') {
                [void]$builder.Append('\\')
            } elseif ($character -eq ';' -or $code -le 0x20) {
                [void]$builder.Append(('\x{0:x2}' -f $code))
            } else {
                [void]$builder.Append($character)
            }
        }
        return $builder.ToString()
    }

    function Global:PSConsoleHostReadLine {
        if ($Error.Count -gt 0) {
            $Global:__KWI_TIMELINE_ERROR_BEFORE_READ = $Error[0]
        } else {
            $Global:__KWI_TIMELINE_ERROR_BEFORE_READ = $null
        }
        $commandLine = $Global:__KWI_TIMELINE_ORIGINAL_READLINE.Invoke()
        if (-not [string]::IsNullOrWhiteSpace($commandLine)) {
            $escapedCommand = __KWI_TIMELINE_ESCAPE_COMMAND $commandLine
            [Console]::Write("$([char]27)]633;E;$escapedCommand$([char]7)$([char]27)]133;C$([char]7)")
        }
        return $commandLine
    }

    function Global:prompt {
        $commandSucceeded = $Global:?
        $lastHistoryEntry = Get-History -Count 1
        $newPowerShellError = $Error.Count -gt 0 -and
            -not [object]::ReferenceEquals($Error[0], $Global:__KWI_TIMELINE_ERROR_BEFORE_READ)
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
                } elseif ($newPowerShellError) {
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
