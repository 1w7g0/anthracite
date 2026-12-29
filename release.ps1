# Packs the built mod into bin\Anthracite-<version>.zip, to be copied over an installed Coke.
# Needs build.bat, tools\app6.py and Coke built as in coke\README.md first.
#   .\release.ps1 0.1
param(
    [Parameter(Mandatory)]
    [string]$Version
)
$ErrorActionPreference = 'Stop'

$symbolData = Join-Path $PSScriptRoot 'build\anthracite_app6.dat'
if (-not (Test-Path -LiteralPath $symbolData)) {
    throw 'Run tools\app6.py first.'
}

$stage = Join-Path $PSScriptRoot 'build\release'
if (Test-Path -LiteralPath $stage) {
    Remove-Item -LiteralPath $stage -Recurse
}
New-Item -ItemType Directory $stage | Out-Null
& (Join-Path $PSScriptRoot 'install.ps1') -Game $stage | Out-Null

# these two are the player's, from their own Coke
Remove-Item -LiteralPath (Join-Path $stage 'coke_config.ini')
Remove-Item -LiteralPath (Join-Path $stage 'profiles') -Recurse

$ini = Join-Path $stage 'anthracite.ini'
(Get-Content -LiteralPath $ini) -replace '^logdir=.*', 'logdir=anthracite_logs' | Set-Content -LiteralPath $ini -Encoding ascii

$licences = foreach ($part in @(
        @('Anthracite', 'LICENSE'),
        @('Coke (coke_gl.dll), https://github.com/aktionkokain/coke, with coke\window-hook.patch', 'ext\coke\LICENSE'),
        @('milsymbol (shapes in anthracite_app6.dat), https://github.com/spatialillusions/milsymbol', 'ext\app6\node_modules\milsymbol\LICENSE')
    )) {
    $part[0]
    ''
    Get-Content -LiteralPath (Join-Path $PSScriptRoot $part[1]) -Encoding utf8
    ''
    ''
}
$licences | Set-Content -LiteralPath (Join-Path $stage 'anthracite_licences.txt') -Encoding utf8

$zip = Join-Path $PSScriptRoot "bin\Anthracite-$Version.zip"
Compress-Archive -Path (Join-Path $stage '*') -DestinationPath $zip -Force
$zip
