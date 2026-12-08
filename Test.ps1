$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $MyInvocation.MyCommand.Path
. (Join-Path $root 'Invoke-MsvcBuild.ps1')

$suiteTimeoutSeconds = 120

$header = Join-Path $root 'thirdparty\doctest\doctest.h'
$expectedHash = 'CFD518A3EF90F67E1F3BA514DF23FB3627437DE1A2FEEBA78CF5062A40021421'
$actualHash = (Get-FileHash -LiteralPath $header -Algorithm SHA256).Hash
if ($actualHash -ne $expectedHash) { throw "doctest.h does not match the pinned v2.5.3 checksum: $actualHash" }

function Invoke-BoundedTestRun {
    param([string]$Executable, [int]$TimeoutSeconds)

    $startInfo = New-Object System.Diagnostics.ProcessStartInfo
    $startInfo.FileName = $Executable
    $startInfo.UseShellExecute = $false
    $startInfo.RedirectStandardOutput = $true
    $startInfo.RedirectStandardError = $true
    $process = New-Object System.Diagnostics.Process
    $process.StartInfo = $startInfo
    [void]$process.Start()
    $stdout = $process.StandardOutput.ReadToEndAsync()
    $stderr = $process.StandardError.ReadToEndAsync()
    $completed = $process.WaitForExit($TimeoutSeconds * 1000)
    if (-not $completed -and -not $process.HasExited) { $process.Kill() }
    [void]$process.WaitForExit()
    Write-Host ($stdout.Result)
    Write-Host ($stderr.Result)
    $exitCode = $null
    if ($completed) { $exitCode = $process.ExitCode }
    else { Write-Host "Tests timed out: $Executable exceeded the $TimeoutSeconds second suite timeout and was terminated." }
    $process.Dispose()
    return $exitCode
}

& (Join-Path $root 'tests\CppRules.Tests.ps1')
if ($LASTEXITCODE -ne 0) { throw 'The C++ rule gate harness failed.' }

$output = Join-Path $root 'build\HaulETA.tests.exe'
Invoke-MsvcBuild -Sources (Join-Path $root 'src\Telemetry.cpp'), (Join-Path $root 'src\Settings.cpp'), (Join-Path $root 'src\Overlay.cpp'), (Join-Path $root 'src\Drawing.cpp'), (Join-Path $root 'src\PanelCompositor.cpp'), (Join-Path $root 'src\SettingsMenu.cpp'), (Join-Path $root 'tests\Telemetry.tests.cpp'), (Join-Path $root 'tests\MotionWindow.tests.cpp'), (Join-Path $root 'tests\Drawing.tests.cpp'), (Join-Path $root 'tests\PanelComposition.tests.cpp'), (Join-Path $root 'tests\Settings.tests.cpp'), (Join-Path $root 'tests\SettingsMenu.tests.cpp') -Output $output -Ruleset (Join-Path $root 'rulesets\HaulETA.tests.ruleset') -ExtraExternalIncludes (Join-Path $root 'thirdparty') -Target 'Test build'

$exitCode = Invoke-BoundedTestRun -Executable $output -TimeoutSeconds $suiteTimeoutSeconds
if ($null -eq $exitCode) { throw "The doctest suite exceeded the $suiteTimeoutSeconds second timeout." }
if ($exitCode -ne 0) {
    Write-Host "Tests failed: $output exited with code $exitCode"
    exit $exitCode
}
Write-Host "Tests passed: $output"
exit 0
