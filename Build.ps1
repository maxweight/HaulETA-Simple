$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $MyInvocation.MyCommand.Path
. (Join-Path $root 'Enter-DevShell.ps1')

foreach ($asset in 'carbon_788x104.bmp', 'diffuser_816x132.bmp', 'metal_62x62.bmp') {
    if (-not (Test-Path -LiteralPath (Join-Path $root "assets\$asset"))) { throw "Missing assets\$asset - run Prepare-Textures.ps1 first." }
}

$shell = Enter-DevShell
$binaryDirectory = Join-Path $root 'build\cmake'

Push-Location $root
try {
    & $shell.CMake --preset default 2>&1 | ForEach-Object { Write-Host $_ }
    if ($LASTEXITCODE -ne 0) { throw "CMake configure failed with exit code $LASTEXITCODE" }

    & $shell.CMake --build $binaryDirectory --preset default 2>&1 | ForEach-Object { Write-Host $_ }
    if ($LASTEXITCODE -ne 0) { throw "CMake build failed with exit code $LASTEXITCODE" }
}
finally {
    Pop-Location
}

$output = Join-Path $binaryDirectory 'HaulETA.dll'
if (-not (Test-Path -LiteralPath $output)) { throw "The build produced no DLL at $output" }
Write-Host "Built HaulETA Simple v0.2.0: $output"
exit 0
