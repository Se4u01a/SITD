<#
.SYNOPSIS
    Unified developer & maintainer CLI for ShadowsInTheDarkness (SITD).

.DESCRIPTION
    Single entry point for verification, builds, unit tests, MO2 deployment,
    release packaging, compile_commands generation, Skyrim log inspection,
    and environment diagnostics.

    External paths can be overridden via environment variables:
      SITD_COMMONLIB      (default: D:/projects/CommonLibSSE-NG)
      SITD_MO2_MODS       (default: D:\Games\stb\[STB] Mod Organizer\mods)
      SITD_SKYRIM_TOOLS   (default: D:\projects\SkyrimTools)
      SITD_SKYRIM_LOG_DIR (default: <Documents>\My Games\Skyrim Special Edition\SKSE)
      SITD_PYTHON         (default: python on PATH or C:\Python315\python.exe)

.EXAMPLE
    .\tools\Dev.ps1 check
    .\tools\Dev.ps1 test
    .\tools\Dev.ps1 deploy
    .\tools\Dev.ps1 log
    .\tools\Dev.ps1 doctor
#>
param(
    [Parameter(Position = 0)]
    [ValidateSet("check", "build", "test", "invariants", "papyrus", "deploy", "package", "compdb", "log", "doctor", "help")]
    [string]$Task = "help",

    [ValidateSet("debug", "releasedbg", "release")]
    [string]$Mode = "releasedbg",

    [string]$Tag = "",
    [switch]$NoBuild,
    [int]$Tail = 30
)

$ErrorActionPreference = "Stop"

$RepoRoot    = Split-Path -Parent $PSScriptRoot
$CommonLib   = if ($env:SITD_COMMONLIB)    { $env:SITD_COMMONLIB }    elseif ($env:SOF9_COMMONLIB) { $env:SOF9_COMMONLIB } else { "D:/projects/CommonLibSSE-NG" }
$MO2ModsDir  = if ($env:SITD_MO2_MODS)     { $env:SITD_MO2_MODS }     else { "D:\Games\stb\[STB] Mod Organizer\mods" }
$SkyrimTools = if ($env:SITD_SKYRIM_TOOLS) { $env:SITD_SKYRIM_TOOLS } else { "D:\projects\SkyrimTools" }
$DocsDir     = [Environment]::GetFolderPath("MyDocuments")
$LogDir      = if ($env:SITD_SKYRIM_LOG_DIR) { $env:SITD_SKYRIM_LOG_DIR } elseif (-not [string]::IsNullOrWhiteSpace($DocsDir)) { Join-Path $DocsDir "My Games\Skyrim Special Edition\SKSE" } else { "" }

function Resolve-Python {
    if ($env:SITD_PYTHON -and (Test-Path -LiteralPath $env:SITD_PYTHON)) { return $env:SITD_PYTHON }
    $cmd = Get-Command python -ErrorAction SilentlyContinue
    if ($cmd) { return $cmd.Source }
    if (Test-Path -LiteralPath "C:\Python315\python.exe") { return "C:\Python315\python.exe" }
    throw "Python 3 not found. Set SITD_PYTHON or add python to PATH."
}

function Invoke-Step {
    param([string]$Title, [scriptblock]$Body)
    Write-Host "==> $Title" -ForegroundColor Cyan
    $global:LASTEXITCODE = 0
    & $Body
    if ($null -ne $LASTEXITCODE -and $LASTEXITCODE -ne 0) {
        throw "Step '$Title' failed with exit code $LASTEXITCODE."
    }
}

function Ensure-XmakeConfigured {
    param([string]$BuildMode)
    $xmakeConf = Join-Path $RepoRoot ".xmake\windows\x64\xmake.conf"
    if (-not (Test-Path -LiteralPath $xmakeConf)) {
        Invoke-Step "Configuring xmake ($BuildMode)" {
            xmake f -m $BuildMode --commonlib="$CommonLib"
        }
        return
    }
    $confText = Get-Content -LiteralPath $xmakeConf -Raw
    if ($confText -match 'mode\s*=\s*"([^"]+)"') {
        $currentMode = $Matches[1]
        if ($currentMode -eq $BuildMode) {
            return
        }
    }
    Invoke-Step "Switching xmake mode to $BuildMode" {
        xmake f -m $BuildMode --commonlib="$CommonLib"
    }
}

function Invoke-Invariants {
    $py = Resolve-Python
    Invoke-Step "Running architectural & contract invariants" {
        & $py (Join-Path $RepoRoot "tools\VerifyInvariants.py")
    }
}

function Invoke-Build {
    Ensure-XmakeConfigured -BuildMode $Mode
    Invoke-Step "Building ShadowsInTheDarkness, ShadowsInTheDarkness.Tests, ShadowsInTheDarkness.SDKCheck ($Mode)" {
        xmake build ShadowsInTheDarkness ShadowsInTheDarkness.Tests ShadowsInTheDarkness.SDKCheck
    }
}

function Invoke-Test {
    Ensure-XmakeConfigured -BuildMode $Mode
    Invoke-Step "Building & running ShadowsInTheDarkness.Tests" {
        xmake build ShadowsInTheDarkness.Tests
        if ($LASTEXITCODE -eq 0) {
            xmake run ShadowsInTheDarkness.Tests
        }
    }
}

function Invoke-LogSummary {
    $logPath = Join-Path $LogDir "ShadowsInTheDarkness.log"
    if (-not (Test-Path -LiteralPath $logPath)) {
        Write-Host "ShadowsInTheDarkness.log not found at: $logPath" -ForegroundColor Yellow
        return
    }
    $item  = Get-Item -LiteralPath $logPath
    $lines = Get-Content -LiteralPath $logPath
    $warns = @($lines | Where-Object { $_ -match '\[warning\]|\[warn\]' })
    $errs  = @($lines | Where-Object { $_ -match '\[error\]|\[critical\]' })

    Write-Host "ShadowsInTheDarkness.log: $($item.FullName)" -ForegroundColor Cyan
    Write-Host ("  Updated : {0}  ({1} bytes, {2} lines)" -f $item.LastWriteTime, $item.Length, $lines.Count)
    Write-Host ("  Warnings: {0} | Errors: {1}" -f $warns.Count, $errs.Count)

    if ($errs.Count -gt 0) {
        Write-Host "`nErrors:" -ForegroundColor Red
        $errs | Select-Object -Last 10 | ForEach-Object { Write-Host "  $_" -ForegroundColor Red }
    }
    if ($warns.Count -gt 0) {
        Write-Host "`nWarnings:" -ForegroundColor Yellow
        $warns | Select-Object -Last 10 | ForEach-Object { Write-Host "  $_" -ForegroundColor Yellow }
    }

    Write-Host "`nLast $Tail lines:" -ForegroundColor Cyan
    $lines | Select-Object -Last $Tail | ForEach-Object { Write-Host "  $_" }
}

function Invoke-Doctor {
    Write-Host "ShadowsInTheDarkness Developer Environment Doctor" -ForegroundColor Cyan
    $checks = @(
        @{ Name = "xmake";           Ok = [bool](Get-Command xmake -ErrorAction SilentlyContinue); Detail = (Get-Command xmake -ErrorAction SilentlyContinue).Source },
        @{ Name = "git";             Ok = [bool](Get-Command git -ErrorAction SilentlyContinue);   Detail = (Get-Command git -ErrorAction SilentlyContinue).Source },
        @{ Name = "python";          Ok = $true; Detail = (Resolve-Python) },
        @{ Name = "CommonLibSSE-NG"; Ok = (Test-Path -LiteralPath $CommonLib); Detail = $CommonLib },
        @{ Name = "SkyrimTools";     Ok = (Test-Path -LiteralPath $SkyrimTools); Detail = $SkyrimTools },
        @{ Name = "MO2 mods dir";    Ok = (Test-Path -LiteralPath $MO2ModsDir); Detail = $MO2ModsDir },
        @{ Name = "MO2 SMF mod";     Ok = (Test-Path -LiteralPath (Join-Path $MO2ModsDir "SKSE Menu Framework\SKSE\Plugins\SKSEMenuFramework.dll")); Detail = (Join-Path $MO2ModsDir "SKSE Menu Framework") }
    )
    foreach ($c in $checks) {
        $mark  = if ($c.Ok) { "[OK]  " } else { "[MISS]" }
        $color = if ($c.Ok) { "Green" } else { "Yellow" }
        Write-Host ("  {0} {1,-16} -> {2}" -f $mark, $c.Name, $c.Detail) -ForegroundColor $color
    }

    $hooksPath = (git -C $RepoRoot config --local --get core.hooksPath 2>$null)
    if ($hooksPath -eq ".githooks") {
        Write-Host "  [OK]   git hooksPath    -> .githooks" -ForegroundColor Green
    } else {
        Write-Host "  [HINT] git hooksPath not set. Enable with: git config core.hooksPath .githooks" -ForegroundColor Yellow
    }
}

Push-Location -LiteralPath $RepoRoot
try {
    switch ($Task) {
        "invariants" { Invoke-Invariants }
        "papyrus" {
            $py = Resolve-Python
            $papyrusc = Join-Path $SkyrimTools "scripts\papyrus\papyrusc.py"
            if (-not (Test-Path -LiteralPath $papyrusc)) {
                throw "papyrusc.py not found at '$papyrusc'."
            }
            Invoke-Step "Compiling scripts\Source\ShadowsInTheDarkness.psc -> scripts\ShadowsInTheDarkness.pex" {
                & $py $papyrusc compile (Join-Path $RepoRoot "scripts\Source\ShadowsInTheDarkness.psc") -o (Join-Path $RepoRoot "scripts") --no-mo2 --no-vanilla-headers
            }
        }
        "build"      { Invoke-Build }
        "test"       { Invoke-Test }
        "check" {
            Invoke-Invariants
            Invoke-Build
            Invoke-Step "Running ShadowsInTheDarkness.Tests" {
                xmake run ShadowsInTheDarkness.Tests
            }
            Write-Host "`nAll ShadowsInTheDarkness checks passed!" -ForegroundColor Green
        }
        "deploy" {
            if (-not $NoBuild) { Invoke-Build }
            Invoke-Step "Deploying ShadowsInTheDarkness ($Mode) to MO2" {
                & (Join-Path $RepoRoot "tools\DeployToMO2.ps1") -Mode $Mode -MO2ModsDir $MO2ModsDir
            }
        }
        "package" {
            Invoke-Invariants
            if (-not $NoBuild) {
                Invoke-Build
                Invoke-Step "Running ShadowsInTheDarkness.Tests" {
                    xmake run ShadowsInTheDarkness.Tests
                }
            }
            Invoke-Step "Packaging release + SDK + docs" {
                if ([string]::IsNullOrWhiteSpace($Tag)) {
                    & (Join-Path $RepoRoot "tools\Package.ps1") -Mode $Mode
                } else {
                    & (Join-Path $RepoRoot "tools\Package.ps1") -Mode $Mode -Tag $Tag
                }
            }
        }
        "compdb" {
            Ensure-XmakeConfigured -BuildMode $Mode
            Invoke-Step "Generating .vscode\compile_commands.json" {
                xmake project -k compile_commands .vscode
            }
        }
        "log"    { Invoke-LogSummary }
        "doctor" { Invoke-Doctor }
        default {
            Write-Host "ShadowsInTheDarkness Developer CLI - usage: .\tools\Dev.ps1 <task> [-Mode releasedbg|debug|release]" -ForegroundColor Cyan
            Write-Host "  check       Full pre-commit gate: invariants + build (all 3 targets) + unit tests"
            Write-Host "  test        Fast inner loop: build & run ShadowsInTheDarkness.Tests"
            Write-Host "  build       Build ShadowsInTheDarkness, ShadowsInTheDarkness.Tests, ShadowsInTheDarkness.SDKCheck"
            Write-Host "  invariants  Run fast (<0.2s) domain/ABI/Papyrus/INI/encoding checks"
            Write-Host "  papyrus     Compile scripts\Source\ShadowsInTheDarkness.psc -> scripts\ShadowsInTheDarkness.pex"
            Write-Host "  deploy      Build and deploy into MO2 (use -NoBuild to skip compilation)"
            Write-Host "  package     Run checks and build dist\ShadowsInTheDarkness-<version>.zip"
            Write-Host "  compdb      Generate .vscode\compile_commands.json for IDE/clangd"
            Write-Host "  log         Summarize latest Skyrim SKSE\ShadowsInTheDarkness.log"
            Write-Host "  doctor      Verify local toolchain, MO2, SMF, and git hooks"
        }
    }
} finally {
    Pop-Location
}
