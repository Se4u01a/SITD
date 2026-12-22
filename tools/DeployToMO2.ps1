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
$pexSource   = Join-Path $repoRoot "scripts\ShadowsInTheDarkness.pex"
$pscSource   = Join-Path $repoRoot "scripts\Source\ShadowsInTheDarkness.psc"
$soundSource = Join-Path $repoRoot "sound\fx\ShadowsInTheDarkness"

if (-not (Test-Path -LiteralPath $dllSource)) {
    throw "ShadowsInTheDarkness.dll not found at '$dllSource'. Build with '.\tools\Dev.ps1 build' first."
}

$modRoot    = Join-Path $MO2ModsDir $ModName
$pluginsDir = Join-Path $modRoot "SKSE\Plugins"
$scriptsDir = Join-Path $modRoot "Scripts"
$sourceDir  = Join-Path $scriptsDir "Source"
$soundDir   = Join-Path $modRoot "Sound\fx\ShadowsInTheDarkness"

foreach ($dir in @($modRoot, $pluginsDir, $scriptsDir, $sourceDir, $soundDir)) {
    [System.IO.Directory]::CreateDirectory($dir) | Out-Null
}

Copy-Item -LiteralPath $dllSource -Destination (Join-Path $pluginsDir "ShadowsInTheDarkness.dll") -Force
if (Test-Path -LiteralPath $pdbSource) {
    Copy-Item -LiteralPath $pdbSource -Destination (Join-Path $pluginsDir "ShadowsInTheDarkness.pdb") -Force
}
if (Test-Path -LiteralPath $iniSource) {
    Copy-Item -LiteralPath $iniSource -Destination (Join-Path $pluginsDir "ShadowsInTheDarkness.ini") -Force
}
if (Test-Path -LiteralPath $pexSource) {
    Copy-Item -LiteralPath $pexSource -Destination (Join-Path $scriptsDir "ShadowsInTheDarkness.pex") -Force
}
if (Test-Path -LiteralPath $pscSource) {
    Copy-Item -LiteralPath $pscSource -Destination (Join-Path $sourceDir "ShadowsInTheDarkness.psc") -Force
}
if (Test-Path -LiteralPath $soundSource) {
    Get-ChildItem -LiteralPath $soundSource -Filter "*.wav" -File | ForEach-Object {
        Copy-Item -LiteralPath $_.FullName -Destination (Join-Path $soundDir $_.Name) -Force
    }
}

Write-Host "Deployed ShadowsInTheDarkness ($Mode) to: $modRoot"
