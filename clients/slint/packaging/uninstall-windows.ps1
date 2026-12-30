# SPDX-FileCopyrightText: 2026 SnapeTech contributors
# SPDX-License-Identifier: GPL-3.0-only
param(
    [string] $InstallRoot = (Join-Path $env:LOCALAPPDATA 'Programs\kwiNG'),
    [string] $StartMenuDirectory = (Join-Path $env:APPDATA 'Microsoft\Windows\Start Menu\Programs\kwiNG')
)

$ErrorActionPreference = 'Stop'
$InstallRoot = [IO.Path]::GetFullPath($InstallRoot)
$executable = Join-Path $InstallRoot 'kwing-slint.exe'
if (-not (Test-Path -LiteralPath $executable -PathType Leaf)) {
    throw "No kwiNG Slint installation was found at '$InstallRoot'."
}

$shortcut = Join-Path $StartMenuDirectory 'kwiNG.lnk'
Remove-Item -LiteralPath $shortcut -Force -ErrorAction SilentlyContinue
if ((Test-Path -LiteralPath $StartMenuDirectory -PathType Container) -and
    -not (Get-ChildItem -LiteralPath $StartMenuDirectory -Force | Select-Object -First 1)) {
    Remove-Item -LiteralPath $StartMenuDirectory -Force
}
Remove-Item -LiteralPath $InstallRoot -Recurse -Force
Write-Output 'Uninstalled kwiNG Slint client.'
