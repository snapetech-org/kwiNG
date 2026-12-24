# SPDX-License-Identifier: BSD-2-Clause
param([Parameter(Mandatory=$true)][string]$Sdk,[Parameter(Mandatory=$true)][string]$Output,
      [switch]$Sign)
$ErrorActionPreference = "Stop"
function Invoke-Checked([string]$Exe, [string[]]$Arguments) {
    & $Exe @Arguments
    if ($LASTEXITCODE -ne 0) { throw "$Exe failed with $LASTEXITCODE" }
}
$root = (Resolve-Path "$PSScriptRoot/../..").Path
$Sdk = (Resolve-Path $Sdk).Path.Replace('\','/')
$Output = [IO.Path]::GetFullPath($Output)
$stage = Join-Path $Output "stage"
$artifacts = Join-Path $Output "artifacts"
New-Item -ItemType Directory -Force $stage,$artifacts | Out-Null
$version = [regex]::Match((Get-Content "$root/CMakeLists.txt" -Raw),'project\(kwi VERSION ([0-9.]+)').Groups[1].Value
if (!$version) { throw "Version not found" }
$env:PATH = "$Sdk/bin;$env:PATH"
$env:CMAKE_PREFIX_PATH = $Sdk
Push-Location $root
try {
    Invoke-Checked cmake @("--preset","native-desktop","-DKWI_PACKAGE_NATIVE=ON")
    Invoke-Checked cmake @("--build","--preset","native-desktop","--parallel","4")
    Invoke-Checked ctest @("--preset","native-desktop")
    Invoke-Checked cmake @("--install","build/native-desktop","--prefix",$stage)
    $exe = Join-Path $stage "bin/kwing.exe"
    if (!(Test-Path $exe)) { throw "Native executable missing" }
    # Non-Qt providers (KIO, platform themes, etc.) are in the curated SDK.
    foreach ($relative in @("plugins/kf6","lib/plugins/kf6","plugins/kf6/kioworkers")) {
        $source = Join-Path $Sdk $relative
        if (Test-Path $source) {
            $destination = Join-Path $stage "plugins/kf6"
            if ($relative.EndsWith("/kioworkers")) { $destination = Join-Path $destination "kioworkers" }
            New-Item -ItemType Directory -Force $destination | Out-Null
            Copy-Item "$source/*" $destination -Recurse -Force
        }
    }
    foreach ($relative in @("share/icons","share/color-schemes","share/locale","share/kservices6","share/kservicetypes6")) {
        if (Test-Path "$Sdk/$relative") { New-Item -ItemType Directory -Force "$stage/$relative" | Out-Null; Copy-Item "$Sdk/$relative/*" "$stage/$relative" -Recurse -Force }
    }
    $stageCmake = $stage.Replace('\','/')
    Invoke-Checked cmake @("-DSTAGE=$stageCmake","-DSDK=$Sdk","-P","$PSScriptRoot/windows-dependencies.cmake")
    # Verify on a runner with the SDK PATH removed; clean-machine install/GUI
    # testing is a separate release gate.
    $savedPath = $env:PATH
    $env:PATH = "$env:SystemRoot/System32;$env:SystemRoot"
    $process = Start-Process -FilePath $exe -ArgumentList "--version" -Wait -PassThru
    $env:PATH = $savedPath
    if ($process.ExitCode -ne 0) { throw "Deployed application version check failed" }
} finally { Pop-Location }
# Signing is independent of the build environment. Use a certificate/provider
# installed in the runner user's Personal store, pinned by thumbprint.
if ($Sign) {
    $thumbprint = if ($env:KWI_WINDOWS_SIGNING_THUMBPRINT) { $env:KWI_WINDOWS_SIGNING_THUMBPRINT } else { $env:KWI_LOCAL_WINDOWS_SIGNING_THUMBPRINT }
    if ($thumbprint -notmatch '^[A-Fa-f0-9]{40}$') { throw "Trusted signing thumbprint missing" }
    $signTool = $env:KWI_SIGNTOOL
    if (!$signTool -or !(Test-Path $signTool)) { throw "Set KWI_SIGNTOOL to the Windows SDK signtool.exe path" }
    $signArgs = @("sign","/sha1",$thumbprint,"/fd","SHA256","/tr","http://timestamp.digicert.com","/td","SHA256")
    Invoke-Checked $signTool ($signArgs + @($exe))
    Invoke-Checked $signTool @("verify","/pa","/v",$exe)
}
if (!$env:KWI_ISCC -or !(Test-Path $env:KWI_ISCC)) { throw "Set KWI_ISCC to the installed Inno Setup compiler" }
$setupArgs = @("/DStage=$stage","/DAppVersion=$version","/O$artifacts")
if ($Sign) {
    $setupArgs += @("/DRequireSigning","/Skwing=`"$signTool`" sign /sha1 $thumbprint /fd SHA256 /tr http://timestamp.digicert.com /td SHA256 " + '$f')
}
Invoke-Checked $env:KWI_ISCC ($setupArgs + @("$PSScriptRoot/kwing.iss"))
$setup = Join-Path $artifacts "kwiNG-$version-windows-x64-setup.exe"
if ($Sign) { Invoke-Checked $signTool @("verify","/pa","/v",$setup) }
Compress-Archive -Path "$stage/*" -DestinationPath "$artifacts/kwiNG-$version-windows-x64-portable.zip" -Force
Get-ChildItem $artifacts -File | Get-FileHash -Algorithm SHA256 | ForEach-Object { "$($_.Hash.ToLower())  $([IO.Path]::GetFileName($_.Path))" } | Set-Content "$artifacts/SHA256SUMS" -Encoding ascii
