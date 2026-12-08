$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'Enter-DevShell.ps1')
$root = $HaulETARoot
$binaryDirectory = $HaulETABinaryDirectory

$shell = Enter-DevShell
$output = Join-Path $binaryDirectory 'Render-Docs.exe'

Invoke-HaulETAConfigure -Shell $shell
Invoke-HaulETABuild -Shell $shell -Preset render-docs

if (-not (Test-Path -LiteralPath $output)) { throw "The build produced no renderer at $output" }

$previewOut = Join-Path $root 'docs\preview.png'
$settingsOut = Join-Path $root 'docs\settings.png'
Push-Location $root
try {
    & $output $previewOut $settingsOut 2>&1 | ForEach-Object { Write-Host $_ }
    $rendererExitCode = $LASTEXITCODE
}
finally {
    Pop-Location
}
if ($rendererExitCode -ne 0) { throw "Render tool exited with code $rendererExitCode" }
Write-Host "Rendered $previewOut and $settingsOut"
exit 0
