$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'Enter-DevShell.ps1')

$shell = Enter-DevShell
$failure = $null
$analyzeExitCode = 1

try {
    Invoke-HaulETAConfigure -Shell $shell
    Invoke-HaulETABuild -Shell $shell -Preset analyze
}
catch {
    $failure = $_.Exception.Message
    if ($LASTEXITCODE -is [int] -and $LASTEXITCODE -gt 0) { $analyzeExitCode = $LASTEXITCODE }
}

if ($failure) {
    Write-Host "Analysis failed: $failure"
    exit $analyzeExitCode
}
Write-Host 'Analysis passed: no analyser diagnostic failed the build.'
exit 0
