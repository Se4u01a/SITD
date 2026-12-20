param(
    [string]$Mode = "releasedbg",
    [string]$MO2ModsDir = $(if ($env:SITD_MO2_MODS) { $env:SITD_MO2_MODS } else { "D:\Games\stb\[F9] Mod Organizer\mods" }),
    [string]$ModName = "ShadowsInTheDarkness"
)

$ErrorActionPreference = "Stop"

$repoRoot  = Split-Path -Parent $PSScriptRoot
$dllSource = Join-Path $repoRoot "build\windows\x64\$Mode\ShadowsInTheDarkness.dll"
$pdbSource = Join-Path $repoRoot "build\windows\x64\$Mode\ShadowsInTheDarkness.pdb"
$iniSource = Join-Path $repoRoot "config\ShadowsInTheDarkness.ini"

if (-not (Test-Path -LiteralPath $dllSource)) {
    throw "ShadowsInTheDarkness.dll not found at '$dllSource'. Build with '.\tools\Dev.ps1 build' first."
}

$modRoot    = Join-Path $MO2ModsDir $ModName
$pluginsDir = Join-Path $modRoot "SKSE\Plugins"

foreach ($dir in @($modRoot, $pluginsDir)) {
    [System.IO.Directory]::CreateDirectory($dir) | Out-Null
}

Copy-Item -LiteralPath $dllSource -Destination (Join-Path $pluginsDir "ShadowsInTheDarkness.dll") -Force
if (Test-Path -LiteralPath $pdbSource) {
    Copy-Item -LiteralPath $pdbSource -Destination (Join-Path $pluginsDir "ShadowsInTheDarkness.pdb") -Force
}
if (Test-Path -LiteralPath $iniSource) {
    Copy-Item -LiteralPath $iniSource -Destination (Join-Path $pluginsDir "ShadowsInTheDarkness.ini") -Force
}

Write-Host "Deployed ShadowsInTheDarkness ($Mode) to: $modRoot"
