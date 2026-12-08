$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $MyInvocation.MyCommand.Path
. (Join-Path $root 'Enter-DevShell.ps1')

$shell = Enter-DevShell
$binaryDirectory = Join-Path $root 'build\cmake'
$output = Join-Path $binaryDirectory 'Render-Docs.exe'

Push-Location $root
try {
    & $shell.CMake --preset default 2>&1 | ForEach-Object { Write-Host $_ }
    if ($LASTEXITCODE -ne 0) { throw "CMake configure failed with exit code $LASTEXITCODE" }

    & $shell.CMake --build $binaryDirectory --preset render-docs 2>&1 | ForEach-Object { Write-Host $_ }
    if ($LASTEXITCODE -ne 0) { throw "CMake build failed with exit code $LASTEXITCODE" }
}
finally {
    Pop-Location
}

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
