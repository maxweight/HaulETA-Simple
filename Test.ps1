$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'Enter-DevShell.ps1')

$header = Join-Path $HaulETARoot 'thirdparty\doctest\doctest.h'
$expectedHash = 'CFD518A3EF90F67E1F3BA514DF23FB3627437DE1A2FEEBA78CF5062A40021421'
$actualHash = (Get-FileHash -LiteralPath $header -Algorithm SHA256).Hash
if ($actualHash -ne $expectedHash) { throw "doctest.h does not match the pinned v2.5.3 checksum: $actualHash" }

& (Join-Path $HaulETARoot 'tests\CppRules.Tests.ps1')
if ($LASTEXITCODE -ne 0) { throw 'The C++ rule gate harness failed.' }

& (Join-Path $HaulETARoot 'tests\Docs.Tests.ps1')
if ($LASTEXITCODE -ne 0) { throw 'The documentation pairing harness failed.' }

$shell = Enter-DevShell
Invoke-HaulETAConfigure -Shell $shell
Invoke-HaulETABuild -Shell $shell -Preset tests

$output = Join-Path $HaulETABinaryDirectory 'HaulETA.tests.exe'
$testExitCode = Invoke-HaulETAProcess -FilePath $shell.CTest -WorkingDirectory $HaulETARoot -Arguments @('--preset', 'default')
if ($testExitCode -ne 0) {
    Write-Host "Tests failed: the suite at $output exited with code $testExitCode (reported by CTest, which also enforces the 120 s suite timeout)"
    exit $testExitCode
}
Write-Host "Tests passed: $output"
exit 0
