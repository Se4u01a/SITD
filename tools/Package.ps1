param(
    [string]$Mode = "releasedbg",
    [string]$Tag = ""
)

$ErrorActionPreference = "Stop"

$repoRoot = Split-Path -Parent $PSScriptRoot
if ([string]::IsNullOrWhiteSpace($Tag)) {
    $xmakeText = Get-Content -LiteralPath (Join-Path $repoRoot "xmake.lua") -Raw
    if ($xmakeText -match 'set_version\("([^"]+)"\)') {
        $Tag = $Matches[1]
    } else {
        $Tag = "0.1.0"
    }
}

$dllSource = Join-Path $repoRoot "build\windows\x64\$Mode\ShadowsInTheDarkness.dll"
$pdbSource = Join-Path $repoRoot "build\windows\x64\$Mode\ShadowsInTheDarkness.pdb"
$iniSource = Join-Path $repoRoot "config\ShadowsInTheDarkness.ini"

if (-not (Test-Path -LiteralPath $dllSource)) {
    throw "ShadowsInTheDarkness.dll not found at '$dllSource'. Build with '.\tools\Dev.ps1 build' first."
}

$distRoot  = Join-Path $repoRoot "dist"
$stageRoot = Join-Path $distRoot "ShadowsInTheDarkness-$Tag"
$zipPath   = Join-Path $distRoot "ShadowsInTheDarkness-$Tag.zip"

if (Test-Path -LiteralPath $stageRoot) {
    Remove-Item -LiteralPath $stageRoot -Recurse -Force
}
if (Test-Path -LiteralPath $zipPath) {
    Remove-Item -LiteralPath $zipPath -Force
}

$pluginsDir = Join-Path $stageRoot "SKSE\Plugins"
$scriptsDir = Join-Path $stageRoot "Scripts"
$sourceDir  = Join-Path $scriptsDir "Source"
$soundDir   = Join-Path $stageRoot "Sound\fx\ShadowsInTheDarkness"
$meshDir    = Join-Path $stageRoot "Meshes\ShadowsInTheDarkness"
$textureDir = Join-Path $stageRoot "Textures\ShadowsInTheDarkness"
$iconsDir   = Join-Path $pluginsDir "ShadowsInTheDarkness\Icons"
$sdkDir     = Join-Path $stageRoot "SDK\include"
$docsDir    = Join-Path $stageRoot "Docs"

foreach ($dir in @($stageRoot, $pluginsDir, $scriptsDir, $sourceDir, $soundDir, $meshDir, $textureDir, $iconsDir, $sdkDir, $docsDir)) {
    [System.IO.Directory]::CreateDirectory($dir) | Out-Null
}

Copy-Item -LiteralPath $dllSource -Destination (Join-Path $pluginsDir "ShadowsInTheDarkness.dll") -Force
if (Test-Path -LiteralPath $pdbSource) {
    Copy-Item -LiteralPath $pdbSource -Destination (Join-Path $pluginsDir "ShadowsInTheDarkness.pdb") -Force
}
Copy-Item -LiteralPath $iniSource -Destination (Join-Path $pluginsDir "ShadowsInTheDarkness.ini") -Force
$pexSource = Join-Path $repoRoot "scripts\ShadowsInTheDarkness.pex"
$pscSource = Join-Path $repoRoot "scripts\Source\ShadowsInTheDarkness.psc"
if (Test-Path -LiteralPath $pexSource) {
    Copy-Item -LiteralPath $pexSource -Destination (Join-Path $scriptsDir "ShadowsInTheDarkness.pex") -Force
}
if (Test-Path -LiteralPath $pscSource) {
    Copy-Item -LiteralPath $pscSource -Destination (Join-Path $sourceDir "ShadowsInTheDarkness.psc") -Force
}
$soundSource = Join-Path $repoRoot "sound\fx\ShadowsInTheDarkness"
if (Test-Path -LiteralPath $soundSource) {
    Get-ChildItem -LiteralPath $soundSource -Filter "*.wav" -File | ForEach-Object {
        Copy-Item -LiteralPath $_.FullName -Destination (Join-Path $soundDir $_.Name) -Force
    }
}
$eslSource = Join-Path $repoRoot "ShadowsInTheDarkness.esl"
if (Test-Path -LiteralPath $eslSource) {
    Copy-Item -LiteralPath $eslSource -Destination (Join-Path $stageRoot "ShadowsInTheDarkness.esl") -Force
}
$meshSource = Join-Path $repoRoot "meshes\ShadowsInTheDarkness"
if (Test-Path -LiteralPath $meshSource) {
    Get-ChildItem -LiteralPath $meshSource -Filter "*.nif" -File | ForEach-Object {
        Copy-Item -LiteralPath $_.FullName -Destination (Join-Path $meshDir $_.Name) -Force
    }
}
$textureSource = Join-Path $repoRoot "textures\ShadowsInTheDarkness"
if (Test-Path -LiteralPath $textureSource) {
    Get-ChildItem -LiteralPath $textureSource -Filter "*.dds" -File | ForEach-Object {
        Copy-Item -LiteralPath $_.FullName -Destination (Join-Path $textureDir $_.Name) -Force
    }
}
$iconsSource = Join-Path $repoRoot "assets\Icons"
if (Test-Path -LiteralPath $iconsSource) {
    Get-ChildItem -LiteralPath $iconsSource -Filter "*.png" -File | ForEach-Object {
        Copy-Item -LiteralPath $_.FullName -Destination (Join-Path $iconsDir $_.Name) -Force
    }
}
Copy-Item -LiteralPath (Join-Path $repoRoot "include\ShadowsInTheDarknessAPI.h") -Destination (Join-Path $sdkDir "ShadowsInTheDarknessAPI.h") -Force
Copy-Item -LiteralPath (Join-Path $repoRoot "README.md") -Destination (Join-Path $docsDir "README.md") -Force
Copy-Item -LiteralPath (Join-Path $repoRoot "docs\SPEC.md") -Destination (Join-Path $docsDir "SPEC.md") -Force
Copy-Item -LiteralPath (Join-Path $repoRoot "docs\ARCHITECTURE.md") -Destination (Join-Path $docsDir "ARCHITECTURE.md") -Force

Compress-Archive -LiteralPath $stageRoot -DestinationPath $zipPath -Force
Write-Host "Packaged ShadowsInTheDarkness-$Tag -> $zipPath"
