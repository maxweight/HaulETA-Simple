$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'Enter-DevShell.ps1')

$shell = Enter-DevShell
$output = Join-Path $HaulETABinaryDirectory 'Render-Docs.exe'

Invoke-HaulETAConfigure -Shell $shell
Invoke-HaulETABuild -Shell $shell -Preset render-docs

if (-not (Test-Path -LiteralPath $output)) { throw "The build produced no renderer at $output" }

$previewOut = Join-Path $HaulETARoot 'docs\preview.png'
$settingsOut = Join-Path $HaulETARoot 'docs\settings.png'
$gmeterOut = Join-Path $HaulETARoot 'docs\gmeter.png'
$rendererExitCode = Invoke-HaulETAProcess -FilePath $output -WorkingDirectory $HaulETARoot -Arguments @($previewOut, $settingsOut, $gmeterOut)
if ($rendererExitCode -ne 0) { throw "Render tool exited with code $rendererExitCode" }
Write-Host "Rendered $previewOut, $settingsOut and $gmeterOut"
exit 0
