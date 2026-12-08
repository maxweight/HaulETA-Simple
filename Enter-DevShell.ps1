$HaulETARoot = $PSScriptRoot
$HaulETABinaryDirectory = Join-Path $HaulETARoot 'build\cmake'

function Get-VisualStudioInstallation {
    $vswhere = 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe'
    if (-not (Test-Path -LiteralPath $vswhere)) {
        $vswhere = 'C:\Program Files\Microsoft Visual Studio\Installer\vswhere.exe'
    }
    if (-not (Test-Path -LiteralPath $vswhere)) { throw 'Visual Studio Installer / vswhere.exe was not found.' }
    $installation = & $vswhere -latest -products '*' -property installationPath
    if (-not $installation) { throw 'Visual Studio was not found.' }
    return $installation.Trim()
}

function Enter-DevShell {
    [CmdletBinding()]
    param()

    $installation = Get-VisualStudioInstallation

    $module = Join-Path $installation 'Common7\Tools\Microsoft.VisualStudio.DevShell.dll'
    if (-not (Test-Path -LiteralPath $module)) { throw "The Visual Studio DevShell module was not found: $module" }
    Import-Module $module
    Enter-VsDevShell -VsInstallPath $installation -SkipAutomaticLocation -DevCmdArguments '-arch=x64 -host_arch=x64' | Out-Null

    $cmakeBin = Join-Path $installation 'Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin'
    $cmake = Join-Path $cmakeBin 'cmake.exe'
    if (-not (Test-Path -LiteralPath $cmake)) {
        throw "CMake was not found inside the Visual Studio installation: $cmake"
    }
    $ctest = Join-Path $cmakeBin 'ctest.exe'
    if (-not (Test-Path -LiteralPath $ctest)) {
        throw "CTest was not found inside the Visual Studio installation: $ctest"
    }
    $ninja = Join-Path $installation 'Common7\IDE\CommonExtensions\Microsoft\CMake\Ninja\ninja.exe'
    if (-not (Test-Path -LiteralPath $ninja)) {
        throw "Ninja was not found inside the Visual Studio installation: $ninja"
    }

    $env:HAULETA_CMAKE = $cmake
    $env:HAULETA_NINJA = $ninja
    $env:HAULETA_PWSH = (Get-Process -Id $PID).Path

    return [pscustomobject]@{
        CMake = $cmake
        CTest = $ctest
        Ninja = $ninja
    }
}

function Invoke-HaulETAProcess {
    [CmdletBinding()]
    param(
        [Parameter(Mandatory)][string]$FilePath,
        [Parameter(Mandatory)][string]$WorkingDirectory,
        [string[]]$Arguments = @())

    $exitCode = 0
    Push-Location $WorkingDirectory
    try {
        & $FilePath @Arguments 2>&1 | ForEach-Object { Write-Host $_ }
        $exitCode = $LASTEXITCODE
    }
    finally {
        Pop-Location
    }
    return $exitCode
}

function Invoke-HaulETAConfigure {
    [CmdletBinding()]
    param(
        [Parameter(Mandatory)][pscustomobject]$Shell,
        [string]$Preset = 'default')

    $exitCode = Invoke-HaulETAProcess -FilePath $Shell.CMake -WorkingDirectory $HaulETARoot -Arguments @('--preset', $Preset)
    if ($exitCode -ne 0) { throw "CMake configure failed with exit code $exitCode" }
}

function Invoke-HaulETABuild {
    [CmdletBinding()]
    param(
        [Parameter(Mandatory)][pscustomobject]$Shell,
        [Parameter(Mandatory)][string]$Preset)

    $exitCode = Invoke-HaulETAProcess -FilePath $Shell.CMake -WorkingDirectory $HaulETARoot -Arguments @('--build', $HaulETABinaryDirectory, '--preset', $Preset)
    if ($exitCode -ne 0) { throw "CMake build failed with exit code $exitCode" }
}
