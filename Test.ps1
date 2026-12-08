$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $MyInvocation.MyCommand.Path
. (Join-Path $root 'Enter-DevShell.ps1')

$header = Join-Path $root 'thirdparty\doctest\doctest.h'
$expectedHash = 'CFD518A3EF90F67E1F3BA514DF23FB3627437DE1A2FEEBA78CF5062A40021421'
$actualHash = (Get-FileHash -LiteralPath $header -Algorithm SHA256).Hash
if ($actualHash -ne $expectedHash) { throw "doctest.h does not match the pinned v2.5.3 checksum: $actualHash" }

& (Join-Path $root 'tests\CppRules.Tests.ps1')
if ($LASTEXITCODE -ne 0) { throw 'The C++ rule gate harness failed.' }

$shell = Enter-DevShell
$binaryDirectory = Join-Path $root 'build\cmake'

Push-Location $root
try {
    & $shell.CMake --preset default 2>&1 | ForEach-Object { Write-Host $_ }
    if ($LASTEXITCODE -ne 0) { throw "CMake configure failed with exit code $LASTEXITCODE" }

    & $shell.CMake --build $binaryDirectory --preset tests 2>&1 | ForEach-Object { Write-Host $_ }
    if ($LASTEXITCODE -ne 0) { throw "CMake test build failed with exit code $LASTEXITCODE" }

    & (Join-Path (Split-Path -Parent $shell.CMake) 'ctest.exe') --preset default 2>&1 | ForEach-Object { Write-Host $_ }
    $testExitCode = $LASTEXITCODE
}
finally {
    Pop-Location
}

$output = Join-Path $binaryDirectory 'HaulETA.tests.exe'
if ($testExitCode -ne 0) {
    Write-Host "Tests failed: CTest reported exit code $testExitCode for $output"
    exit $testExitCode
}
Write-Host "Tests passed: $output"
exit 0
