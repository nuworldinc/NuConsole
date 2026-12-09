# Build NuConsole for Windows (run on a Windows machine with Visual Studio 2022).
#
# Prerequisite: Visual Studio 2022 with the "Desktop development with C++"
# workload installed (provides MSVC + the Windows SDK). No other tools needed:
# JUCE 8.0.4 sits next to this project in ..\JUCE (the GitHub workflow clones
# it there; for a local build, clone https://github.com/juce-framework/JUCE
# branch 8.0.4 into ..\JUCE first).
#
# Usage (PowerShell, from this folder):
#   .\build-windows.ps1
#
# Output (Release, everything the app needs in ONE folder):
#   build-windows\NuConsole_artefacts\Release\NuConsole.exe
#   build-windows\NuConsole_artefacts\Release\NuConsoleScanner.exe  (copied beside the app)
#   build-windows\NuConsole_artefacts\Release\vetted-plugins.txt    (copied beside the app)
#
# The app finds its scanner helper and its vetted plug-in list as siblings of
# NuConsole.exe, so the three files must stay together.

$ErrorActionPreference = "Stop"

cmake -S . -B build-windows -G "Visual Studio 17 2022" -A x64
if ($LASTEXITCODE -ne 0) { throw "CMake configure failed" }

cmake --build build-windows --config Release --target NuConsole NuConsoleScanner
if ($LASTEXITCODE -ne 0) { throw "Build failed" }

$appDir = "build-windows\NuConsole_artefacts\Release"
$scannerExe = "build-windows\NuConsoleScanner_artefacts\Release\NuConsoleScanner.exe"
Copy-Item $scannerExe "$appDir\NuConsoleScanner.exe" -Force
Copy-Item "Data\vetted-plugins.txt" "$appDir\vetted-plugins.txt" -Force

Write-Host ""
Write-Host "Built (keep these three files together):"
Write-Host "  $appDir\NuConsole.exe"
Write-Host "  $appDir\NuConsoleScanner.exe"
Write-Host "  $appDir\vetted-plugins.txt"
Write-Host ""
Write-Host "Run NuConsole.exe to start the console."
