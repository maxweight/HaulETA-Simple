$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $MyInvocation.MyCommand.Path
. (Join-Path $root 'Invoke-MsvcBuild.ps1')

foreach ($asset in 'carbon_788x104.bmp', 'diffuser_816x132.bmp', 'metal_62x62.bmp', 'paper_788x104.bmp') {
    if (-not (Test-Path -LiteralPath (Join-Path $root "assets\$asset"))) { throw "Missing assets\$asset - run Prepare-Textures.ps1 first." }
}

$output = Join-Path $root 'build\HaulETA.dll'
Invoke-MsvcBuild -Sources (Join-Path $root 'src\Telemetry.cpp'), (Join-Path $root 'src\Settings.cpp'), (Join-Path $root 'src\Overlay.cpp'), (Join-Path $root 'src\Drawing.cpp'), (Join-Path $root 'src\PanelCompositor.cpp'), (Join-Path $root 'src\SettingsMenu.cpp'), (Join-Path $root 'HaulETA.cpp') -Output $output -Ruleset (Join-Path $root 'rulesets\HaulETA.ruleset') -Dll -IncludeResource -Implib (Join-Path $root 'build\HaulETA.lib')
Write-Host "Built HaulETA Simple v0.2.0: $output"
