$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $MyInvocation.MyCommand.Path
. (Join-Path $root 'Invoke-MsvcBuild.ps1')

$header = Join-Path $root 'thirdparty\doctest\doctest.h'
$expectedHash = 'CFD518A3EF90F67E1F3BA514DF23FB3627437DE1A2FEEBA78CF5062A40021421'
$actualHash = (Get-FileHash -LiteralPath $header -Algorithm SHA256).Hash
if ($actualHash -ne $expectedHash) { throw "doctest.h does not match the pinned v2.5.3 checksum: $actualHash" }

& (Join-Path $root 'tests\CppRules.Tests.ps1')
if ($LASTEXITCODE -ne 0) { throw 'The C++ rule gate harness failed.' }

$output = Join-Path $root 'build\HaulETA.tests.exe'
Invoke-MsvcBuild -Sources (Join-Path $root 'src\Telemetry.cpp'), (Join-Path $root 'src\Settings.cpp'), (Join-Path $root 'src\Overlay.cpp'), (Join-Path $root 'src\Drawing.cpp'), (Join-Path $root 'src\PanelCompositor.cpp'), (Join-Path $root 'src\SettingsMenu.cpp'), (Join-Path $root 'tests\HaulETA.tests.cpp') -Output $output -Ruleset (Join-Path $root 'rulesets\HaulETA.tests.ruleset') -ExtraExternalIncludes (Join-Path $root 'thirdparty') -Target 'Test build'

& $output
$exitCode = $LASTEXITCODE
if ($exitCode -ne 0) {
    Write-Host "Tests failed: $output exited with code $exitCode"
    exit $exitCode
}
Write-Host "Tests passed: $output"
exit 0
