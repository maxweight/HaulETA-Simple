$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'Enter-DevShell.ps1')

$shell = Enter-DevShell
$analyzeExitCode = 0

Invoke-HaulETAConfigure -Shell $shell
try {
    Invoke-HaulETABuild -Shell $shell -Preset analyze
}
catch {
    $analyzeExitCode = $LASTEXITCODE
}

if ($analyzeExitCode -ne 0) {
    Write-Host "Analysis failed: CMake reported exit code $analyzeExitCode"
    exit $analyzeExitCode
}
Write-Host 'Analysis passed: no analyser diagnostic failed the build.'
exit 0
