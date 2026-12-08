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
    param([string]$InstallationPath)

    $installation = if ($InstallationPath) { $InstallationPath } else { Get-VisualStudioInstallation }

    $module = Join-Path $installation 'Common7\Tools\Microsoft.VisualStudio.DevShell.dll'
    if (-not (Test-Path -LiteralPath $module)) { throw "The Visual Studio DevShell module was not found: $module" }
    Import-Module $module
    Enter-VsDevShell -VsInstallPath $installation -SkipAutomaticLocation -DevCmdArguments '-arch=x64 -host_arch=x64' | Out-Null

    $cmake = Join-Path $installation 'Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe'
    if (-not (Test-Path -LiteralPath $cmake)) {
        throw "CMake was not found inside the Visual Studio installation: $cmake"
    }
    $ninja = Join-Path $installation 'Common7\IDE\CommonExtensions\Microsoft\CMake\Ninja\ninja.exe'
    if (-not (Test-Path -LiteralPath $ninja)) {
        throw "Ninja was not found inside the Visual Studio installation: $ninja"
    }

    $env:HAULETA_CMAKE = $cmake
    $env:HAULETA_NINJA = $ninja
    $env:HAULETA_PWSH = (Get-Process -Id $PID).Path

    return [pscustomobject]@{
        InstallationPath = $installation
        CMake = $cmake
        Ninja = $ninja
        PowerShell = $env:HAULETA_PWSH
    }
}
