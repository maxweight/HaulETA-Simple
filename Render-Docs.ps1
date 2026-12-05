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

$toolSource = Join-Path $root 'tools\Render-Docs.cpp'
& (Join-Path $root 'Check-Comments.ps1')
if ($LASTEXITCODE -ne 0) { throw 'Comments found in the sources.' }
& (Join-Path $root 'Check-CppRules.ps1')
if ($LASTEXITCODE -ne 0) { throw 'Banned constructs found in the C++ sources.' }

$outDir = Join-Path $root 'build'
New-Item -ItemType Directory -Path $outDir -Force | Out-Null
$resourceScript = Join-Path $root 'HaulETA.rc'
$resource = Join-Path $outDir 'HaulETA.res'
$object = Join-Path $outDir 'Render-Docs.obj'
$include = Join-Path $root 'thirdparty\scs_sdk_include'
$ruleset = Join-Path $root 'rulesets\HaulETA.ruleset'
$output = Join-Path $outDir 'Render-Docs.exe'

$rc = 'rc.exe /nologo /fo "{0}" "{1}"' -f $resource, $resourceScript
$compile = 'cl.exe /nologo /std:c++17 /utf-8 /O2 /W4 /WX /permissive- /sdl /GR- /EHsc /DUNICODE /D_UNICODE /analyze /analyze:plugin EspXEngine.dll /analyze:ruleset "{0}" /external:W0 /analyze:external- /external:I "{1}" /Fo"{2}" "{3}" "{4}" user32.lib gdi32.lib shell32.lib ole32.lib windowscodecs.lib /link /OUT:"{5}"' -f $ruleset, $include, $object, $toolSource, $resource, $output

$env:PATH = (Split-Path -Parent $vswhere) + ';' + $env:PATH
$cmd = 'call "{0}" >nul && cd /d "{1}" && {2} && {3}' -f $vcvars, $root, $rc, $compile
& $env:ComSpec /d /s /c $cmd
if ($LASTEXITCODE -ne 0) { throw "Render tool build failed with exit code $LASTEXITCODE" }

$previewOut = Join-Path $root 'docs\preview.png'
$settingsOut = Join-Path $root 'docs\settings.png'
& $output $previewOut $settingsOut
if ($LASTEXITCODE -ne 0) { throw "Render tool exited with code $LASTEXITCODE" }
Write-Host "Rendered $previewOut and $settingsOut"
