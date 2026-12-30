# SPDX-FileCopyrightText: 2026 SnapeTech contributors
# SPDX-License-Identifier: GPL-3.0-only
param(
    [Parameter(Mandatory = $true)]
    [string] $OldArchive,
    [Parameter(Mandatory = $true)]
    [string] $CurrentArchive
)

$ErrorActionPreference = 'Stop'
$taskRoot = Join-Path $env:RUNNER_TEMP "kwing-slint-installer-smoke-$PID"
$oldBundle = Join-Path $taskRoot 'old'
$currentBundle = Join-Path $taskRoot 'current'
$installRoot = Join-Path $taskRoot 'installed\kwiNG'
$startMenu = Join-Path $taskRoot 'start-menu\kwiNG'
New-Item -ItemType Directory -Force -Path $oldBundle, $currentBundle | Out-Null

try {
    Expand-Archive -LiteralPath (Resolve-Path -LiteralPath $OldArchive) -DestinationPath $oldBundle
    Expand-Archive -LiteralPath (Resolve-Path -LiteralPath $CurrentArchive) -DestinationPath $currentBundle
    $oldInstaller = Get-ChildItem -LiteralPath $oldBundle -Filter 'install.ps1' -Recurse | Select-Object -First 1
    $currentInstaller = Get-ChildItem -LiteralPath $currentBundle -Filter 'install.ps1' -Recurse | Select-Object -First 1
    if (-not $oldInstaller -or -not $currentInstaller) {
        throw 'A Windows bundle did not contain install.ps1.'
    }

    & $oldInstaller.FullName -InstallRoot $installRoot -StartMenuDirectory $startMenu
    $versionFile = Join-Path $installRoot 'version.txt'
    if ((Get-Content -LiteralPath $versionFile -Raw).Trim() -ne '0.0.0') {
        throw 'The initial Windows install did not install version 0.0.0.'
    }
    if (-not (Test-Path -LiteralPath (Join-Path $startMenu 'kwiNG.lnk'))) {
        throw 'The initial Windows install did not create a Start menu shortcut.'
    }

    & $currentInstaller.FullName -InstallRoot $installRoot -StartMenuDirectory $startMenu
    if ((Get-Content -LiteralPath $versionFile -Raw).Trim() -ne '0.1.0') {
        throw 'The Windows bundle did not upgrade the installed version.'
    }
    & (Join-Path $PSScriptRoot 'smoke-windows.ps1') -Executable (Join-Path $installRoot 'kwing-slint.exe')

    & (Join-Path $installRoot 'uninstall.ps1') -InstallRoot $installRoot -StartMenuDirectory $startMenu
    if (Test-Path -LiteralPath $installRoot) {
        throw 'Windows uninstall left the application directory behind.'
    }
    if (Test-Path -LiteralPath (Join-Path $startMenu 'kwiNG.lnk')) {
        throw 'Windows uninstall left the Start menu shortcut behind.'
    }
    Write-Host 'Windows per-user install, upgrade, launch and uninstall passed.'
}
finally {
    Remove-Item -LiteralPath $taskRoot -Recurse -Force -ErrorAction SilentlyContinue
}
