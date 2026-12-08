$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $MyInvocation.MyCommand.Path
. (Join-Path $root 'Enter-DevShell.ps1')

$shell = Enter-DevShell
$binaryDirectory = Join-Path $root 'build\cmake'

Push-Location $root
try {
    & $shell.CMake --preset default 2>&1 | ForEach-Object { Write-Host $_ }
    if ($LASTEXITCODE -ne 0) { throw "CMake configure failed with exit code $LASTEXITCODE" }

    & $shell.CMake --build $binaryDirectory --preset analyze 2>&1 | ForEach-Object { Write-Host $_ }
    $analyzeExitCode = $LASTEXITCODE
}
finally {
    Pop-Location
}

if ($analyzeExitCode -ne 0) {
    Write-Host "Analysis failed: CMake reported exit code $analyzeExitCode"
    exit $analyzeExitCode
}
Write-Host 'Analysis passed: every translation unit produced no diagnostics under its rule set'
exit 0
