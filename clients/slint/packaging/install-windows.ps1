# SPDX-FileCopyrightText: 2026 SnapeTech contributors
# SPDX-License-Identifier: GPL-3.0-only
param(
    [string] $InstallRoot = (Join-Path $env:LOCALAPPDATA 'Programs\kwiNG'),
    [string] $StartMenuDirectory = (Join-Path $env:APPDATA 'Microsoft\Windows\Start Menu\Programs\kwiNG')
)

$ErrorActionPreference = 'Stop'
$packageRoot = Split-Path -Parent $PSCommandPath
$requiredFiles = @('kwing-slint.exe', 'README.md', 'GPL-3.0-only.txt', 'version.txt', 'uninstall.ps1')
foreach ($file in $requiredFiles) {
    if (-not (Test-Path -LiteralPath (Join-Path $packageRoot $file) -PathType Leaf)) {
        throw "Install bundle is missing '$file'."
    }
}

$InstallRoot = [IO.Path]::GetFullPath($InstallRoot)
$parent = Split-Path -Parent $InstallRoot
if ([string]::IsNullOrWhiteSpace($parent) -or $InstallRoot -eq $parent) {
    throw 'Choose a dedicated directory for the kwiNG installation.'
}
if (Test-Path -LiteralPath $InstallRoot) {
    $existingExecutable = Join-Path $InstallRoot 'kwing-slint.exe'
    $existingVersion = Join-Path $InstallRoot 'version.txt'
    if (-not (Test-Path -LiteralPath $existingExecutable -PathType Leaf) -or
        -not (Test-Path -LiteralPath $existingVersion -PathType Leaf)) {
        throw "The target directory '$InstallRoot' already exists and is not a kwiNG installation."
    }
}
New-Item -ItemType Directory -Force -Path $parent | Out-Null
$leaf = Split-Path -Leaf $InstallRoot
$staging = Join-Path $parent ".$leaf.installing.$PID"
$previous = Join-Path $parent ".$leaf.previous.$PID"
Remove-Item -LiteralPath $staging, $previous -Recurse -Force -ErrorAction SilentlyContinue
New-Item -ItemType Directory -Path $staging | Out-Null

try {
    foreach ($file in $requiredFiles) {
        Copy-Item -LiteralPath (Join-Path $packageRoot $file) -Destination $staging
    }

    $hadPrevious = Test-Path -LiteralPath $InstallRoot -PathType Container
    if ($hadPrevious) {
        Move-Item -LiteralPath $InstallRoot -Destination $previous
    }
    try {
        Move-Item -LiteralPath $staging -Destination $InstallRoot
    }
    catch {
        if ($hadPrevious -and (Test-Path -LiteralPath $previous) -and -not (Test-Path -LiteralPath $InstallRoot)) {
            Move-Item -LiteralPath $previous -Destination $InstallRoot
        }
        throw
    }
    if ($hadPrevious) {
        Remove-Item -LiteralPath $previous -Recurse -Force -ErrorAction SilentlyContinue
    }

    New-Item -ItemType Directory -Force -Path $StartMenuDirectory | Out-Null
    $shortcutPath = Join-Path $StartMenuDirectory 'kwiNG.lnk'
    $shell = New-Object -ComObject WScript.Shell
    $shortcut = $shell.CreateShortcut($shortcutPath)
    $shortcut.TargetPath = Join-Path $InstallRoot 'kwing-slint.exe'
    $shortcut.WorkingDirectory = $InstallRoot
    $shortcut.IconLocation = Join-Path $InstallRoot 'kwing-slint.exe'
    $shortcut.Save()
    Write-Output "Installed kwiNG $((Get-Content -LiteralPath (Join-Path $InstallRoot 'version.txt') -Raw).Trim()) to $InstallRoot"
}
finally {
    Remove-Item -LiteralPath $staging -Recurse -Force -ErrorAction SilentlyContinue
}
