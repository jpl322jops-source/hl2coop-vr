param(
    [string]$TargetDir = (Join-Path $PSScriptRoot "source-sdk-2013")
)

$ErrorActionPreference = "Stop"
$SdkCommit = "93cc9fd08e7fcf31c91429bedf205f4d369eadea"
$PatchPath = Join-Path $PSScriptRoot "hl2coop-vr.patch"
$OverlayPath = Join-Path $PSScriptRoot "overlay"

if (-not (Test-Path (Join-Path $TargetDir ".git"))) {
    Write-Host "Cloning ValveSoftware/source-sdk-2013 into $TargetDir..."
    git clone -c core.autocrlf=false --depth 1 https://github.com/ValveSoftware/source-sdk-2013.git $TargetDir
    if ($LASTEXITCODE -ne 0) { throw "git clone failed ($LASTEXITCODE)" }
}

Push-Location $TargetDir
$TempPatch = Join-Path $env:TEMP ("hl2coop-vr-" + [guid]::NewGuid().ToString("N") + ".patch")
try {
    git config core.autocrlf false
    git fetch --depth 1 origin $SdkCommit 2>$null | Out-Null
    git checkout -f $SdkCommit
    if ($LASTEXITCODE -ne 0) { throw "git checkout failed ($LASTEXITCODE)" }
    $patchBytes = [System.IO.File]::ReadAllBytes($PatchPath)
    $lfBytes = [System.Text.Encoding]::UTF8.GetBytes(([System.Text.Encoding]::UTF8.GetString($patchBytes) -replace "`r`n", "`n"))
    [System.IO.File]::WriteAllBytes($TempPatch, $lfBytes)
    git apply --whitespace=nowarn $TempPatch
    if ($LASTEXITCODE -ne 0) { throw "git apply failed ($LASTEXITCODE)" }
    Copy-Item -Path (Join-Path $OverlayPath "*") -Destination $TargetDir -Recurse -Force
} finally {
    if (Test-Path $TempPatch) { Remove-Item $TempPatch -Force }
    Pop-Location
}

Write-Host "Applied HL2 Co-op VR patch and overlay to $TargetDir"
Write-Host "Next steps:"
Write-Host "  1. Open 'Developer Command Prompt for VS 2022' (x64)."
Write-Host "  2. cd `"$TargetDir\src`""
Write-Host "  3. devtools\bin\vpc.exe /hl2mp /define:SOURCESDK +everything /nosrcctl /mksln hl2coop_vr.sln"
Write-Host "  4. msbuild hl2coop_vr.sln /p:Configuration=Release /p:Platform=x64 /m -> game\mod_hl2mp\bin\x64\client.dll & server.dll"
Write-Host "  5. Copy game\mod_hl2mp to Steam\steamapps\sourcemods\hl2coop_vr (add openvr_api.dll to bin\x64\ for VR)."
