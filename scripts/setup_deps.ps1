$ErrorActionPreference = "Stop"

$Root = Split-Path -Parent $PSScriptRoot
$ThirdParty = Join-Path $Root "third_party"
New-Item -ItemType Directory -Force -Path $ThirdParty | Out-Null

# 1. Dear ImGui (docking branch)
$ImGuiDir = Join-Path $ThirdParty "imgui"
if (-not (Test-Path (Join-Path $ImGuiDir "imgui.h"))) {
    Write-Host "[deps] Cloning Dear ImGui (docking branch)..."
    & git clone --depth 1 --branch docking https://github.com/ocornut/imgui.git $ImGuiDir
    if ($LASTEXITCODE -ne 0) { throw "Failed to clone imgui" }
} else {
    Write-Host "[deps] Dear ImGui already present."
}

# 2. nlohmann/json single header
$JsonDir = Join-Path $ThirdParty "json"
$JsonHeader = Join-Path $JsonDir "json.hpp"
if (-not (Test-Path $JsonHeader)) {
    Write-Host "[deps] Downloading nlohmann/json.hpp..."
    New-Item -ItemType Directory -Force -Path $JsonDir | Out-Null
    Invoke-WebRequest -Uri "https://github.com/nlohmann/json/releases/latest/download/json.hpp" -OutFile $JsonHeader -UseBasicParsing
} else {
    Write-Host "[deps] nlohmann/json.hpp already present."
}

# 3. FFmpeg win64-gpl-shared (includes headers, MSVC .lib import libs, and runtime .dlls)
$FfmpegDir = Join-Path $ThirdParty "ffmpeg"
if (-not (Test-Path (Join-Path $FfmpegDir "lib\avcodec.lib"))) {
    Write-Host "[deps] Downloading BtbN FFmpeg win64-gpl-shared..."
    $ZipPath = Join-Path $ThirdParty "ffmpeg-win64-gpl-shared.zip"
    $ExtractDir = Join-Path $ThirdParty "ffmpeg_extract"
    if (Test-Path $ExtractDir) { Remove-Item -Recurse -Force $ExtractDir }
    if (Test-Path $FfmpegDir) { Remove-Item -Recurse -Force $FfmpegDir }

    $Url = "https://github.com/BtbN/FFmpeg-Builds/releases/download/latest/ffmpeg-master-latest-win64-gpl-shared.zip"
    Invoke-WebRequest -Uri $Url -OutFile $ZipPath -UseBasicParsing

    Write-Host "[deps] Extracting FFmpeg..."
    Expand-Archive -Path $ZipPath -DestinationPath $ExtractDir -Force
    $Inner = Get-ChildItem -Path $ExtractDir -Directory | Select-Object -First 1
    if (-not $Inner) { throw "Unexpected FFmpeg archive structure" }
    Move-Item -Path $Inner.FullName -Destination $FfmpegDir
    Remove-Item -Recurse -Force $ExtractDir
    Remove-Item -Force $ZipPath
} else {
    Write-Host "[deps] FFmpeg already present."
}

Write-Host "[deps] Checking required files..."
$Required = @(
    (Join-Path $ImGuiDir "imgui.h"),
    (Join-Path $ImGuiDir "backends\imgui_impl_win32.cpp"),
    (Join-Path $ImGuiDir "backends\imgui_impl_dx11.cpp"),
    $JsonHeader,
    (Join-Path $FfmpegDir "include\libavcodec\avcodec.h"),
    (Join-Path $FfmpegDir "lib\avcodec.lib")
)
foreach ($f in $Required) {
    if (-not (Test-Path $f)) { throw "Missing required dependency file: $f" }
}
Write-Host "[deps] All dependencies ready."
