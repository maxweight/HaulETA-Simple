function Get-MsvcEnvironment {
    $vswhere = 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe'
    if (-not (Test-Path -LiteralPath $vswhere)) {
        $vswhere = 'C:\Program Files\Microsoft Visual Studio\Installer\vswhere.exe'
    }
    if (-not (Test-Path -LiteralPath $vswhere)) { throw 'Visual Studio Installer / vswhere.exe was not found.' }
    $installation = & $vswhere -latest -products '*' -property installationPath
    if (-not $installation) { throw 'Visual Studio was not found.' }
    $vcvars = Join-Path $installation 'VC\Auxiliary\Build\vcvars64.bat'
    if (-not (Test-Path -LiteralPath $vcvars)) { throw 'The Visual C++ x64 build tools are missing. Install the Desktop development with C++ workload.' }
    return [pscustomobject]@{
        InstallerDirectory = Split-Path -Parent $vswhere
        Vcvars = $vcvars
    }
}

function Invoke-MsvcSourceGates {
    param([string]$Root)

    & (Join-Path $Root 'Check-Comments.ps1')
    if ($LASTEXITCODE -ne 0) { throw 'Comments found in the sources.' }
    & (Join-Path $Root 'Check-CppRules.ps1')
    if ($LASTEXITCODE -ne 0) { throw 'Banned constructs found in the C++ sources.' }
}

function Test-MsvcObjectNames {
    param([string[]]$Sources, [string]$ObjectDirectory)

    $owners = @{}
    foreach ($source in $Sources) {
        $name = [System.IO.Path]::GetFileNameWithoutExtension($source)
        if ($owners.ContainsKey($name)) {
            throw "Two sources would write $name.obj into $ObjectDirectory - $($owners[$name]) and $source"
        }
        $owners[$name] = $source
    }
}

function Invoke-MsvcBuild {
    [CmdletBinding()]
    param(
        [Parameter(Mandatory = $true)][string[]]$Sources,
        [Parameter(Mandatory = $true)][string]$Output,
        [Parameter(Mandatory = $true)][string]$Ruleset,
        [switch]$Dll,
        [switch]$IncludeResource,
        [string[]]$ExtraExternalIncludes = @(),
        [string[]]$ExtraLibs = @(),
        [string]$Implib,
        [string]$Target = 'Build'
    )

    $root = $PSScriptRoot
    Invoke-MsvcSourceGates -Root $root

    $objectDirectory = Split-Path -Parent $Output
    if (-not $objectDirectory) { throw "Output must name a directory: $Output" }
    Test-MsvcObjectNames -Sources $Sources -ObjectDirectory $objectDirectory
    New-Item -ItemType Directory -Path $objectDirectory -Force | Out-Null

    $environment = Get-MsvcEnvironment

    $includes = New-Object System.Collections.Generic.List[string]
    $includes.Add((Join-Path $root 'thirdparty\scs_sdk_include'))
    foreach ($include in $ExtraExternalIncludes) { $includes.Add($include) }

    $libs = New-Object System.Collections.Generic.List[string]
    foreach ($lib in 'user32.lib', 'gdi32.lib', 'shell32.lib', 'ole32.lib') { $libs.Add($lib) }
    foreach ($lib in $ExtraLibs) { $libs.Add($lib) }

    $commands = New-Object System.Collections.Generic.List[string]
    $resource = ''
    if ($IncludeResource) {
        $resource = Join-Path $objectDirectory 'HaulETA.res'
        $commands.Add(('rc.exe /nologo /fo "{0}" "{1}"' -f $resource, (Join-Path $root 'HaulETA.rc')))
    }

    $parts = New-Object System.Collections.Generic.List[string]
    $parts.Add('cl.exe /nologo')
    if ($Dll) { $parts.Add('/LD') }
    $parts.Add('/std:c++17 /utf-8 /O2 /W4 /WX /permissive- /sdl /GR- /EHsc /DUNICODE /D_UNICODE')
    $parts.Add('/analyze /analyze:plugin EspXEngine.dll')
    $parts.Add(('/analyze:ruleset "{0}"' -f $Ruleset))
    $parts.Add('/external:W0 /analyze:external-')
    foreach ($include in $includes) { $parts.Add(('/external:I "{0}"' -f $include)) }
    $parts.Add(('/Fo"{0}\\"' -f $objectDirectory.TrimEnd('\')))
    foreach ($source in $Sources) { $parts.Add(('"{0}"' -f $source)) }
    if ($resource) { $parts.Add(('"{0}"' -f $resource)) }
    $parts.Add(($libs -join ' '))
    $parts.Add(('/link /OUT:"{0}"' -f $Output))
    if ($Implib) { $parts.Add(('/IMPLIB:"{0}"' -f $Implib)) }
    $commands.Add(($parts -join ' '))

    $env:PATH = $environment.InstallerDirectory + ';' + $env:PATH
    $command = 'call "{0}" >nul && cd /d "{1}" && {2}' -f $environment.Vcvars, $root, ($commands -join ' && ')
    & $env:ComSpec /d /s /c $command
    if ($LASTEXITCODE -ne 0) { throw "$Target failed with exit code $LASTEXITCODE" }
}
