$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $MyInvocation.MyCommand.Path
$vswhere = 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe'
if (-not (Test-Path -LiteralPath $vswhere)) {
    $vswhere = 'C:\Program Files\Microsoft Visual Studio\Installer\vswhere.exe'
}
if (-not (Test-Path -LiteralPath $vswhere)) { throw 'Visual Studio Installer / vswhere.exe was not found.' }
$vs = & $vswhere -latest -products '*' -property installationPath
if (-not $vs) { throw 'Visual Studio was not found.' }
$vcvars = Join-Path $vs 'VC\Auxiliary\Build\vcvars64.bat'
if (-not (Test-Path -LiteralPath $vcvars)) { throw 'The Visual C++ x64 build tools are missing. Install the Desktop development with C++ workload.' }

$testsDir = Join-Path $root 'tests'
$header = Join-Path $root 'thirdparty\doctest\doctest.h'
$testSource = Join-Path $testsDir 'HaulETA.tests.cpp'
$expectedHash = 'CFD518A3EF90F67E1F3BA514DF23FB3627437DE1A2FEEBA78CF5062A40021421'
$actualHash = (Get-FileHash -LiteralPath $header -Algorithm SHA256).Hash
if ($actualHash -ne $expectedHash) { throw "doctest.h does not match the pinned v2.5.3 checksum: $actualHash" }

& (Join-Path $root 'Check-Comments.ps1')
if ($LASTEXITCODE -ne 0) { throw 'Comments found in the sources.' }
& (Join-Path $root 'Check-CppRules.ps1')
if ($LASTEXITCODE -ne 0) { throw 'Banned constructs found in the C++ sources.' }
& (Join-Path $root 'tests\CppRules.Tests.ps1')
if ($LASTEXITCODE -ne 0) { throw 'The C++ rule gate harness failed.' }

$outDir = Join-Path $root 'build'
New-Item -ItemType Directory -Path $outDir -Force | Out-Null
$object = Join-Path $outDir 'HaulETA.tests.obj'
$include = Join-Path $root 'thirdparty\scs_sdk_include'
$thirdParty = Join-Path $root 'thirdparty'
$ruleset = Join-Path $root 'rulesets\HaulETA.tests.ruleset'
$output = Join-Path $outDir 'HaulETA.tests.exe'
$compile = 'cl.exe /nologo /std:c++17 /utf-8 /O2 /W4 /WX /permissive- /sdl /GR- /EHsc /DUNICODE /D_UNICODE /analyze /analyze:plugin EspXEngine.dll /analyze:ruleset "{0}" /external:W0 /analyze:external- /external:I "{1}" /external:I "{2}" /Fo"{3}" "{4}" user32.lib gdi32.lib shell32.lib ole32.lib /link /OUT:"{5}"' -f $ruleset, $include, $thirdParty, $object, $testSource, $output

$env:PATH = (Split-Path -Parent $vswhere) + ';' + $env:PATH
$cmd = 'call "{0}" >nul && cd /d "{1}" && {2}' -f $vcvars, $root, $compile
& $env:ComSpec /d /s /c $cmd
if ($LASTEXITCODE -ne 0) { throw "Test build failed with exit code $LASTEXITCODE" }

& $output
$exitCode = $LASTEXITCODE
if ($exitCode -ne 0) {
    Write-Host "Tests failed: $output exited with code $exitCode"
    exit $exitCode
}
Write-Host "Tests passed: $output"
exit 0
