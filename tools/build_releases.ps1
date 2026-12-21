[CmdletBinding()]
param(
    [ValidateSet("Debug", "Release", "RelWithDebInfo", "MinSizeRel")]
    [string]$Configuration = "Release",
    [string]$BuildDir = "build",
    [string]$ReleaseDir = "release",
    [switch]$SkipDll,
    [switch]$SkipPbo
)

$ErrorActionPreference = "Stop"

$RepoRoot = Split-Path -Parent $PSScriptRoot
$BuildPath = if ([System.IO.Path]::IsPathRooted($BuildDir)) { $BuildDir } else { Join-Path $RepoRoot $BuildDir }
$ReleasePath = if ([System.IO.Path]::IsPathRooted($ReleaseDir)) { $ReleaseDir } else { Join-Path $RepoRoot $ReleaseDir }

$SpRoot = Join-Path $ReleasePath "@DynamicFOV_SP"
$SpAddons = Join-Path $SpRoot "addons"
$MpRoot = Join-Path $ReleasePath "@DynamicFOV_MP"
$MpAddons = Join-Path $MpRoot "addons"

function Ensure-Directory {
    param([Parameter(Mandatory = $true)][string]$Path)
    if (-not (Test-Path -LiteralPath $Path)) {
        New-Item -ItemType Directory -Path $Path -Force | Out-Null
    }
}

function Find-PboTool {
    $hemtt = Get-Command "hemtt" -ErrorAction SilentlyContinue
    if ($hemtt) {
        return @{ Kind = "hemtt"; Path = $hemtt.Source }
    }

    $makePbo = Get-Command "MakePbo" -ErrorAction SilentlyContinue
    if ($makePbo) {
        return @{ Kind = "MakePbo"; Path = $makePbo.Source }
    }

    $mikeroDefault = "C:\Program Files (x86)\Mikero\DePboTools\bin\MakePbo.exe"
    if (Test-Path -LiteralPath $mikeroDefault) {
        return @{ Kind = "MakePbo"; Path = $mikeroDefault }
    }

    $addonBuilderCandidates = @(
        "C:\Program Files (x86)\Steam\steamapps\common\Arma 3 Tools\AddonBuilder\AddonBuilder.exe",
        "D:\SteamLibrary\steamapps\common\Arma 3 Tools\AddonBuilder\AddonBuilder.exe"
    )
    foreach ($candidate in $addonBuilderCandidates) {
        if (Test-Path -LiteralPath $candidate) {
            return @{ Kind = "AddonBuilder"; Path = $candidate }
        }
    }

    $abCmd = Get-Command "AddonBuilder" -ErrorAction SilentlyContinue
    if ($abCmd) {
        return @{ Kind = "AddonBuilder"; Path = $abCmd.Source }
    }

    return $null
}

function Pack-Pbo {
    param(
        [Parameter(Mandatory = $true)][hashtable]$Tool,
        [Parameter(Mandatory = $true)][string]$SourceDir,
        [Parameter(Mandatory = $true)][string]$OutputDir,
        [Parameter(Mandatory = $true)][string]$PboName
    )

    Ensure-Directory -Path $OutputDir
    $outputPbo = Join-Path $OutputDir "$PboName.pbo"

    switch ($Tool.Kind) {
        "MakePbo" {
            # Mikero MakePbo v2.16 validates \prefix\... references against P:\<prefix>\...
            $stagePath = "P:\$PboName"
            $createdJunction = $false
            if ((Test-Path -LiteralPath "P:\") -and (-not (Test-Path -LiteralPath $stagePath))) {
                New-Item -ItemType Junction -Path $stagePath -Target $SourceDir | Out-Null
                $createdJunction = $true
            }
            $packTarget = if ($createdJunction) { $stagePath } else { $SourceDir }
            try {
                & $Tool.Path -P "-@=$PboName" "$packTarget" "$outputPbo"
                if ($LASTEXITCODE -ne 0) {
                    throw "MakePbo failed for $PboName (exit code $LASTEXITCODE)."
                }
            } finally {
                if ($createdJunction -and (Test-Path -LiteralPath $stagePath)) {
                    # Remove only the junction reparse point (never Remove-Item -Recurse in PS 5.1).
                    [System.IO.Directory]::Delete($stagePath)
                }
            }
        }
        "AddonBuilder" {
            $tempDir = Join-Path $BuildPath "ab_temp_$PboName"
            Ensure-Directory -Path $tempDir
            & $Tool.Path "$SourceDir" "$OutputDir" -clear -temp="$tempDir" -prefix="$PboName"
            if ($LASTEXITCODE -ne 0) {
                throw "AddonBuilder failed for $PboName (exit code $LASTEXITCODE)."
            }
        }
        "hemtt" {
            # Individual addon pack via hemtt build is handled at the mod root if configured.
            throw "Detected hemtt at '$($Tool.Path)', but no hemtt.toml is configured yet. Use MakePbo or AddonBuilder."
        }
        default {
            throw "Unsupported PBO tool: $($Tool.Kind)"
        }
    }

    if (-not (Test-Path -LiteralPath $outputPbo)) {
        throw "Expected PBO output not found: $outputPbo"
    }
    Write-Host "Packed: $outputPbo"
}

Ensure-Directory -Path $SpAddons
Ensure-Directory -Path $MpAddons

if (-not $SkipDll) {
    $cmakeCmd = Get-Command "cmake" -ErrorAction SilentlyContinue
    if (-not $cmakeCmd) {
        throw @"
CMake was not found on PATH. Install CMake and Visual Studio 2022 C++ Build Tools, then re-run:
  winget install --id Kitware.CMake -e
  winget install --id Microsoft.VisualStudio.2022.BuildTools -e --override "--wait --passive --add Microsoft.VisualStudio.Workload.VCTools --includeRecommended"
"@
    }

    Write-Host "Configuring CMake project ($Configuration x64)..."
    & $cmakeCmd.Source -S "$RepoRoot" -B "$BuildPath" -A x64
    if ($LASTEXITCODE -ne 0) {
        throw "CMake configure failed (exit code $LASTEXITCODE)."
    }

    Write-Host "Building dynamic_fov_x64 ($Configuration x64)..."
    & $cmakeCmd.Source --build "$BuildPath" --config $Configuration --target dynamic_fov_x64
    if ($LASTEXITCODE -ne 0) {
        throw "CMake build failed (exit code $LASTEXITCODE)."
    }

    $dllCandidates = @(
        (Join-Path $BuildPath "$Configuration\dynamic_fov_x64.dll"),
        (Join-Path $BuildPath "dynamic_fov_x64.dll")
    )
    $builtDll = $dllCandidates | Where-Object { Test-Path -LiteralPath $_ } | Select-Object -First 1
    if (-not $builtDll) {
        throw "Build succeeded, but dynamic_fov_x64.dll was not found in '$BuildPath'."
    }

    $spDllPath = Join-Path $SpRoot "dynamic_fov_x64.dll"
    Copy-Item -LiteralPath $builtDll -Destination $spDllPath -Force
    Write-Host "Copied DLL: $spDllPath"
}

if (-not $SkipPbo) {
    $pboTool = Find-PboTool
    if (-not $pboTool) {
        throw "No PBO packing tool found (checked: hemtt, MakePbo, AddonBuilder)."
    }
    Write-Host "Using PBO tool: $($pboTool.Kind) ($($pboTool.Path))"

    $fovCoreSrc = Join-Path $RepoRoot "mod\addons\fov_core"
    $fovLiteSrc = Join-Path $RepoRoot "mod\optionals\fov_lite_config"

    Pack-Pbo -Tool $pboTool -SourceDir $fovCoreSrc -OutputDir $SpAddons -PboName "fov_core"
    Pack-Pbo -Tool $pboTool -SourceDir $fovLiteSrc -OutputDir $MpAddons -PboName "fov_lite_config"
}

# Non-negotiable BattlEye safety invariant: zero DLLs inside @DynamicFOV_MP.
$mpDlls = @(Get-ChildItem -Path $MpRoot -Recurse -Filter "*.dll" -ErrorAction SilentlyContinue)
if ($mpDlls.Count -gt 0) {
    $names = ($mpDlls | ForEach-Object { $_.FullName }) -join ", "
    throw "SAFETY VIOLATION: Found DLL file(s) inside @DynamicFOV_MP: $names"
}

Write-Host "Release verification passed (0 DLLs in @DynamicFOV_MP)."
