# Fetch the pinned LGPL *shared* FFmpeg build for the native port's movie path.
#
# Source: BtbN/FFmpeg-Builds, release autobuild-2026-12-02-15-56 (FFmpeg n8.1.4, build flags
# --disable-gpl --disable-nonfree, so LGPL v2.1+). Pinned by exact URL and SHA-256; the hash below
# is the GitHub release asset digest and is checked after download.
#
# Usage: powershell -NoProfile -File native\tools\fetch_ffmpeg.ps1 [-Force]
#   Downloads to build\tools\ffmpeg\download\, verifies SHA-256, then extracts into a fresh
#   folder build\tools\ffmpeg\ffmpeg-n8.1.4-win64-lgpl-shared-8.1\ (any previous copy is removed).
param([switch]$Force)

$ErrorActionPreference = 'Stop'

$Url    = 'https://github.com/FFmpeg-Builds/FFmpeg-Builds/releases/download/autobuild-2026-12-02-15-56/ffmpeg-n8.1.4-win64-lgpl-shared-8.1.zip'
$Sha256 = '0bb240b7edbdc115c647ae84164180412c0efa47fadffd2ba4ab70119f7d8bbd'
$Name   = 'ffmpeg-n8.1.4-win64-lgpl-shared-8.1'

$repo     = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
$toolsDir = Join-Path $repo 'build\tools\ffmpeg'
$dlDir    = Join-Path $toolsDir 'download'
$zipPath  = Join-Path $dlDir ($Url.Split('/')[-1])
$destDir  = Join-Path $toolsDir $Name

New-Item -ItemType Directory -Force -Path $dlDir | Out-Null

if ((Test-Path $zipPath) -and -not $Force) {
    Write-Host "Using cached archive: $zipPath"
} else {
    Write-Host "Downloading $Url"
    Invoke-WebRequest -Uri $Url -OutFile $zipPath -UseBasicParsing
}

$actual = (Get-FileHash -Algorithm SHA256 -Path $zipPath).Hash.ToLowerInvariant()
if ($actual -ne $Sha256) {
    Remove-Item -Force $zipPath
    throw "SHA-256 mismatch for $zipPath`n  expected $Sha256`n  actual   $actual"
}
Write-Host "SHA-256 OK: $actual"

if (Test-Path $destDir) {
    Remove-Item -Recurse -Force $destDir
}
# Extract into a fresh folder, then move the single top-level folder into place.
$staging = Join-Path $toolsDir ('_extract_' + [guid]::NewGuid().ToString('N'))
New-Item -ItemType Directory -Force -Path $staging | Out-Null
try {
    Expand-Archive -LiteralPath $zipPath -DestinationPath $staging -Force
    $top = Get-ChildItem -LiteralPath $staging -Directory | Select-Object -First 1
    if (-not $top) { throw 'archive has no top-level folder' }
    Move-Item -LiteralPath $top.FullName -Destination $destDir
} finally {
    Remove-Item -Recurse -Force $staging -ErrorAction SilentlyContinue
}

# Verify the pieces the native build needs.
$bin = Join-Path $destDir 'bin'
$inc = Join-Path $destDir 'include'
$lib = Join-Path $destDir 'lib'
foreach ($h in 'libavcodec','libavformat','libavutil','libswscale','libswresample') {
    if (-not (Test-Path (Join-Path $inc $h))) { throw "missing header folder include\$h" }
}
foreach ($l in 'avcodec.lib','avformat.lib','avutil.lib','swscale.lib') {
    if (-not (Test-Path (Join-Path $lib $l))) { throw "missing import library lib\$l" }
}
foreach ($d in 'avcodec-62.dll','avformat-62.dll','avutil-60.dll','swscale-9.dll','swresample-6.dll') {
    if (-not (Test-Path (Join-Path $bin $d))) { Write-Warning "DLL name differs from expectation: bin\$d not found" }
}
$ff = Join-Path $bin 'ffmpeg.exe'
if (-not (Test-Path $ff)) { throw "missing bin\ffmpeg.exe" }
$ver = (& $ff -hide_banner -version | Select-Object -First 1)
$conf = (& $ff -hide_banner -buildconf) -join ' '
if ($conf -match '--enable-gpl' -or $conf -match '--enable-nonfree') {
    throw "build is not LGPL: $conf"
}
Write-Host "Installed: $destDir"
Write-Host "  $ver"
Write-Host "  licence: LGPL (no --enable-gpl / --enable-nonfree in buildconf)"
Write-Host "  ffmpeg:  $ff"
