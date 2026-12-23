param(
    [ValidateSet("All", "Tests", "App", "Deps")]
    [string]$Target = "All"
)

$ErrorActionPreference = "Stop"
$Root = $PSScriptRoot

# Ensure dependencies exist
& "$Root\scripts\setup_deps.ps1"
if ($Target -eq "Deps") { exit 0 }

$VcVars = "C:\Program Files\Microsoft Visual Studio\18\Community\VC\Auxiliary\Build\vcvars64.bat"
$CMake = "C:\Program Files\Microsoft Visual Studio\18\Community\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe"
$Ninja = "C:\Program Files\Microsoft Visual Studio\18\Community\Common7\IDE\CommonExtensions\Microsoft\CMake\Ninja\ninja.exe"

if (-not (Test-Path $VcVars)) { throw "Missing vcvars64.bat: $VcVars" }
if (-not (Test-Path $CMake)) { throw "Missing cmake.exe: $CMake" }
if (-not (Test-Path $Ninja)) { throw "Missing ninja.exe: $Ninja" }

$envDump = cmd /c "`"$VcVars`" >nul 2>&1 && set"
foreach ($line in $envDump) {
    $idx = $line.IndexOf('=')
    if ($idx -gt 0) {
        Set-Item -Path "Env:$($line.Substring(0, $idx))" -Value $line.Substring($idx + 1)
    }
}

$BuildDir = Join-Path $Root "build"
New-Item -ItemType Directory -Force -Path $BuildDir | Out-Null

& $CMake -S $Root -B $BuildDir -G Ninja "-DCMAKE_MAKE_PROGRAM=$Ninja" -DCMAKE_BUILD_TYPE=Release
if ($LASTEXITCODE -ne 0) { throw "CMake configure failed ($LASTEXITCODE)" }

if ($Target -eq "Tests") {
    & $CMake --build $BuildDir --target kinetik_tests
} elseif ($Target -eq "App") {
    & $CMake --build $BuildDir --target Kinetik
} else {
    & $CMake --build $BuildDir
}
if ($LASTEXITCODE -ne 0) { throw "Build failed ($LASTEXITCODE)" }

Write-Host "Kinetik build complete ($Target)."
