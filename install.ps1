# Copies the DLL (logging, processor and drawing fixes) into the game folder. Never overwrites a DLL that isn't ours.
# Close the game first.
#   .\install.ps1             install with fixes
#   .\install.ps1 -NoFixes    logging only
#   .\install.ps1 -NoCoke     without Coke (window modes, FPS counter)
#   .\install.ps1 -NoList     without the unit list; -Side left and -Size 125 place and scale it
#   .\install.ps1 -Camera 250 jumps of the camera glide longer (ms); 0 = as the game does it
#   .\install.ps1 -Turn 150   turn faster with the mouse (per cent); 0 = as the game does it
#   .\install.ps1 -Uninstall  remove
param(
    [string]$Game = 'C:\GOG Games\Combat Mission - Cold War',
    [switch]$Uninstall,
    [switch]$NoFixes,
    [switch]$NoCoke,
    [switch]$NoList,
    [ValidateSet('right', 'left')]
    [string]$Side = 'right',
    [int]$Size = 100,
    [int]$Camera = 80,
    [int]$Turn = 100
)
$ErrorActionPreference = 'Stop'

function Remove-IfPresent([string]$Path) {
    if (Test-Path -LiteralPath $Path) {
        Remove-Item -LiteralPath $Path
    }
}

# in the game folder
$dll = Join-Path $Game 'opengl32.dll'
$ini = Join-Path $Game 'anthracite.ini'
$listData = Join-Path $Game 'anthracite_ui.dat'
$symbolData = Join-Path $Game 'anthracite_app6.dat'
$cokeDll = Join-Path $Game 'coke_gl.dll'
$cokeIni = Join-Path $Game 'coke_config.ini'
$profilePath = 'profiles\CM Cold War.exe\gog-32.ini'
$cokeProfile = Join-Path $Game $profilePath

# here
$builtDll = Join-Path $PSScriptRoot 'bin\opengl32.dll'
$builtCoke = Join-Path $PSScriptRoot 'ext\coke\target\i686-pc-windows-msvc\release\opengl32.dll'
$builtListData = Join-Path $PSScriptRoot 'build\anthracite_ui.dat'      # made by tools\uipack.py
$builtSymbolData = Join-Path $PSScriptRoot 'build\anthracite_app6.dat'  # made by tools\app6.py

if (-not (Test-Path -LiteralPath $Game)) {
    throw "Game folder not found: $Game"
}
if (Test-Path -LiteralPath $dll) {
    # Latin-1 keeps every byte. The second marker is that of builds before the mod was renamed.
    $text = [Text.Encoding]::GetEncoding(28591).GetString([IO.File]::ReadAllBytes($dll))
    if (-not ($text.Contains('ANTHRACITE-MARKER') -or $text.Contains('CMTRACE-SHIM-MARKER'))) {
        throw "$dll is not an Anthracite DLL. Leaving it alone."
    }
}

if ($Uninstall) {
    $textures = Join-Path $Game 'anthracite_textures'
    if (Test-Path -LiteralPath $textures -PathType Container) {
        Get-ChildItem -LiteralPath $textures -Filter '*.tex' -File | Remove-Item
        if (-not (Get-ChildItem -LiteralPath $textures -Force)) {
            Remove-Item -LiteralPath $textures
        }
    }
    foreach ($file in $dll, $ini, $listData, $symbolData, $cokeDll, $cokeIni, $cokeProfile) {
        Remove-IfPresent $file
    }
    'Removed.'
    return
}

$fixes = if ($NoFixes) { 0 } else { 1 }
$coke = -not $NoCoke
if (-not (Test-Path -LiteralPath $builtDll)) {
    throw 'Run build.bat first.'
}
if ($coke -and -not (Test-Path -LiteralPath $builtCoke)) {
    throw 'Coke is not built: see coke\README.md, or use -NoCoke.'
}

if ($coke) {
    Copy-Item -LiteralPath $builtCoke -Destination $cokeDll -Force
    # only written once, so that changes made in the game folder survive
    if (-not (Test-Path -LiteralPath $cokeIni)) {
        Copy-Item -LiteralPath (Join-Path $PSScriptRoot 'coke\coke_config.ini') -Destination $cokeIni
    }
    New-Item -ItemType Directory -Force (Split-Path $cokeProfile) | Out-Null
    Copy-Item -LiteralPath (Join-Path $PSScriptRoot "ext\coke\$profilePath") -Destination $cokeProfile -Force
} else {
    Remove-IfPresent $cokeDll
}

$list = 0
if ((Test-Path -LiteralPath $builtListData) -and -not $NoList) {
    Copy-Item -LiteralPath $builtListData -Destination $listData -Force
    $list = 1
}
if (Test-Path -LiteralPath $builtSymbolData) {
    Copy-Item -LiteralPath $builtSymbolData -Destination $symbolData -Force
}

# What was chosen in the game is kept: some settings by name, and the [look] section as a whole.
$chosen = @{ mode = 'auto'; fps = 'auto'; app6 = '1'; thread = "$fixes"; path = "$fixes" }
$look = if ($fixes) { 'models=1', 'ground=1', 'ao=1', 'aa=1', 'sharp=1', 'map=1' } else { 'models=0' }
if (Test-Path -LiteralPath $ini) {
    $inLook = $false
    $oldLook = @()
    foreach ($line in Get-Content -LiteralPath $ini) {
        if ($line -match '^(mode|fps|app6|thread|path)=(.+)$') {
            $chosen[$Matches[1]] = $Matches[2]
        }
        if ($line -match '^\[') {
            $inLook = $line -eq '[look]'
        } elseif ($inLook -and $line -match '^\w+=\d+$') {
            $oldLook += $line
        }
    }
    if ($oldLook -match '^models=') {
        $look = $oldLook
    }
}

$settings = @(
    '[anthracite]'
    "logdir=$PSScriptRoot\logs"
    "sample_every=0"
    "cpu_sampler=0"
    'sample_ms=5'
    if ($coke) { 'chain=coke_gl.dll' }
    '[fixes]'
    "alloc=$fixes"
    "pow=$fixes"
    "tiles=$fixes"
    "quads=$fixes"
    "uniforms=$fixes"
    "state=$fixes"
    "marks=$fixes"
    "batch=$fixes"
    "still=$fixes"
    "grass=$fixes"
    "moving=$fixes"
    "ground=$fixes"
    "smooth=$fixes"
    "stream=$fixes"
    "models=$fixes"
    "trees=$fixes"
    "textures=$fixes"
    "thread=$($chosen.thread)"
    # the others follow 'path'
    foreach ($name in 'path', 'routes', 'houses', 'sight', 'powers', 'rays', 'boxes') { "$name=$($chosen.path)" }
    '[ui]'
    "unitlist=$list"
    "side=$Side"
    "size=$Size"
    "camera=$Camera"
    "turn=$Turn"
    "input=$fixes"
    "menus=$fixes"
    "app6=$($chosen.app6)"
    '[display]'
    "mode=$($chosen.mode)"
    "fps=$($chosen.fps)"
    '[look]'
    $look
)
($settings -join "`r`n") + "`r`n" | Out-File -LiteralPath $ini -Encoding ascii -NoNewline
Copy-Item -LiteralPath $builtDll -Destination $dll -Force

$onOff = @{ $true = 'ON'; $false = 'OFF' }
"Installed to $Game, processor and drawing fixes $($onOff[[bool]$fixes]), Coke $($onOff[$coke]), " +
    "unit list $($onOff[[bool]$list])."
