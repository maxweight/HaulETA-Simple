$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'Enter-DevShell.ps1')
$root = $HaulETARoot
$binaryDirectory = $HaulETABinaryDirectory

foreach ($asset in 'carbon_788x104.bmp', 'diffuser_816x132.bmp', 'metal_62x62.bmp') {
    if (-not (Test-Path -LiteralPath (Join-Path $root "assets\$asset"))) { throw "Missing assets\$asset - run Prepare-Textures.ps1 first." }
}

$shell = Enter-DevShell
Invoke-HaulETAConfigure -Shell $shell
Invoke-HaulETABuild -Shell $shell -Preset default

$output = Join-Path $binaryDirectory 'HaulETA.dll'
if (-not (Test-Path -LiteralPath $output)) { throw "The build produced no DLL at $output" }
Write-Host "Built HaulETA Simple v0.2.0: $output"
exit 0
