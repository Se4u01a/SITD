param(
    [string]$Mode = "releasedbg",
    [string]$MO2ModsDir = $(if ($env:SITD_MO2_MODS) { $env:SITD_MO2_MODS } else { "D:\Games\stb\[STB] Mod Organizer\mods" }),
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
$eslSource     = Join-Path $repoRoot "ShadowsInTheDarkness.esl"
$meshSource    = Join-Path $repoRoot "meshes\ShadowsInTheDarkness"
$textureSource = Join-Path $repoRoot "textures\ShadowsInTheDarkness"
$iconsSource   = Join-Path $repoRoot "assets\Icons"

if (-not (Test-Path -LiteralPath $dllSource)) {
    throw "ShadowsInTheDarkness.dll not found at '$dllSource'. Build with '.\tools\Dev.ps1 build' first."
}

$modRoot    = Join-Path $MO2ModsDir $ModName
$pluginsDir = Join-Path $modRoot "SKSE\Plugins"
$scriptsDir = Join-Path $modRoot "Scripts"
$sourceDir  = Join-Path $scriptsDir "Source"
$soundDir   = Join-Path $modRoot "Sound\fx\ShadowsInTheDarkness"
$meshDir    = Join-Path $modRoot "Meshes\ShadowsInTheDarkness"
$textureDir = Join-Path $modRoot "Textures\ShadowsInTheDarkness"
$iconsDir   = Join-Path $pluginsDir "ShadowsInTheDarkness\Icons"

foreach ($dir in @($modRoot, $pluginsDir, $scriptsDir, $sourceDir, $soundDir, $meshDir, $textureDir, $iconsDir)) {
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
if (Test-Path -LiteralPath $eslSource) {
    Copy-Item -LiteralPath $eslSource -Destination (Join-Path $modRoot "ShadowsInTheDarkness.esl") -Force
}
if (Test-Path -LiteralPath $meshSource) {
    Get-ChildItem -LiteralPath $meshSource -Filter "*.nif" -File | ForEach-Object {
        Copy-Item -LiteralPath $_.FullName -Destination (Join-Path $meshDir $_.Name) -Force
    }
}
if (Test-Path -LiteralPath $textureSource) {
    Get-ChildItem -LiteralPath $textureSource -Filter "*.dds" -File | ForEach-Object {
        Copy-Item -LiteralPath $_.FullName -Destination (Join-Path $textureDir $_.Name) -Force
    }
}
if (Test-Path -LiteralPath $iconsSource) {
    Get-ChildItem -LiteralPath $iconsSource -Filter "*.png" -File | ForEach-Object {
        Copy-Item -LiteralPath $_.FullName -Destination (Join-Path $iconsDir $_.Name) -Force
    }
}

function Enable-PluginInListFile {
    param(
        [string]$FilePath,
        [string]$PluginName,
        [bool]$PrefixStar
    )
    if (-not (Test-Path -LiteralPath $FilePath)) {
        return
    }
    $utf8NoBom = [System.Text.UTF8Encoding]::new($false)
    $rawLines = [System.IO.File]::ReadAllLines($FilePath)
    $lines = [System.Collections.Generic.List[string]]::new()
    foreach ($ln in $rawLines) {
        $lines.Add($ln)
    }

    $entry = if ($PrefixStar) { "*$PluginName" } else { $PluginName }
    $foundIdx = -1
    for ($i = 0; $i -lt $lines.Count; $i++) {
        $trimmed = $lines[$i].Trim()
        if ($trimmed -ieq $PluginName -or $trimmed -ieq "*$PluginName") {
            $foundIdx = $i
            break
        }
    }

    $changed = $false
    if ($foundIdx -ge 0) {
        if ($lines[$foundIdx].Trim() -cne $entry) {
            $lines[$foundIdx] = $entry
            $changed = $true
        }
    } else {
        # Append at end so new light plugin takes the next free 0xFExxx slot without shifting existing save indices.
        $lines.Add($entry)
        $changed = $true
    }

    if ($changed) {
        $content = [string]::Join("`r`n", $lines) + "`r`n"
        [System.IO.File]::WriteAllText($FilePath, $content, $utf8NoBom)
        Write-Host "Enabled $PluginName in: $FilePath"
    }
}

$mo2Root = Split-Path -Parent $MO2ModsDir
$profilesRoot = Join-Path $mo2Root "profiles"
if ((Test-Path -LiteralPath $eslSource) -and (Test-Path -LiteralPath $profilesRoot)) {
    Get-ChildItem -LiteralPath $profilesRoot -Directory | ForEach-Object {
        $modlistFile = Join-Path $_.FullName "modlist.txt"
        $modEnabled = $false
        if (Test-Path -LiteralPath $modlistFile) {
            foreach ($ml in [System.IO.File]::ReadAllLines($modlistFile)) {
                if ($ml.Trim() -ieq "+$ModName") {
                    $modEnabled = $true
                    break
                }
            }
        }
        if (-not $modEnabled) {
            return
        }
        $pluginsFile = Join-Path $_.FullName "plugins.txt"
        $loadOrderFile = Join-Path $_.FullName "loadorder.txt"
        if (Test-Path -LiteralPath $pluginsFile) {
            Enable-PluginInListFile -FilePath $pluginsFile -PluginName "ShadowsInTheDarkness.esl" -PrefixStar $true
            Enable-PluginInListFile -FilePath $loadOrderFile -PluginName "ShadowsInTheDarkness.esl" -PrefixStar $false
        }
    }
}

Write-Host "Deployed ShadowsInTheDarkness ($Mode) to: $modRoot"
