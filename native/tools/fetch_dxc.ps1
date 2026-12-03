# Downloads the pinned DirectXShaderCompiler release, verifies its SHA-256 and extracts it to
# build\tools\dxc\ (bin\x64\dxc.exe). The zip is kept in build\tools\downloads\. No admin, nothing
# installed system-wide. Run once per clean checkout; compile_shaders.ps1 uses the result for SPIR-V.
#
# Pin: https://github.com/microsoft/DirectXShaderCompiler/releases/tag/v1.10.2611 (published 2026-12-02,
# not a prerelease). Asset dxc_2026_11_26.zip; its SHA-256 is also GitHub's asset digest.
$ErrorActionPreference = 'Stop'
$tag    = 'v1.10.2611'
$asset  = 'dxc_2026_11_26.zip'
$sha256 = 'c3a3a2ae487b80907671eb2b141749a875fe316f50de228d1bf20eb96374f113'
$url    = "https://github.com/microsoft/DirectXShaderCompiler/releases/download/$tag/$asset"

$native   = Split-Path -Parent $PSScriptRoot
$repo     = Split-Path -Parent $native
$tools    = Join-Path $repo 'build\tools'
$dl       = Join-Path $tools 'downloads'
$dxcDir   = Join-Path $tools 'dxc'
$zip      = Join-Path $dl $asset
$exe      = Join-Path $dxcDir 'bin\x64\dxc.exe'

New-Item -ItemType Directory -Force -Path $dl | Out-Null

if (-not (Test-Path $zip) -or (Get-FileHash $zip -Algorithm SHA256).Hash.ToLower() -ne $sha256) {
    Write-Host "downloading $url"
    Invoke-WebRequest -Uri $url -OutFile $zip -UseBasicParsing
}
$got = (Get-FileHash $zip -Algorithm SHA256).Hash.ToLower()
if ($got -ne $sha256) {
    Remove-Item -Force $zip
    throw "SHA-256 mismatch for ${asset}: expected $sha256, got $got"
}

# Extract into a fresh, empty folder so no stale DLLs from an older pin survive.
if (Test-Path $dxcDir) { Remove-Item -Recurse -Force $dxcDir }
New-Item -ItemType Directory -Force -Path $dxcDir | Out-Null
Expand-Archive -Path $zip -DestinationPath $dxcDir

if (-not (Test-Path $exe)) { throw "dxc.exe not found after extraction: $exe" }
$ver = & $exe -help 2>&1 | Select-Object -First 1
Write-Host "dxc ready: $exe"
Write-Host "tag $tag, sha256 $sha256"
Write-Host $ver
exit 0
