$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $MyInvocation.MyCommand.Path
. (Join-Path $root 'Invoke-MsvcBuild.ps1')

$output = Join-Path $root 'build\Render-Docs.exe'
Invoke-MsvcBuild -Sources (Join-Path $root 'src\Telemetry.cpp'), (Join-Path $root 'src\Settings.cpp'), (Join-Path $root 'src\Overlay.cpp'), (Join-Path $root 'src\Drawing.cpp'), (Join-Path $root 'src\PanelCompositor.cpp'), (Join-Path $root 'src\SettingsMenu.cpp'), (Join-Path $root 'tools\Render-Docs.cpp') -Output $output -Ruleset (Join-Path $root 'rulesets\HaulETA.ruleset') -IncludeResource -ExtraLibs 'windowscodecs.lib' -Target 'Render tool build'

$previewOut = Join-Path $root 'docs\preview.png'
$settingsOut = Join-Path $root 'docs\settings.png'
& $output $previewOut $settingsOut
if ($LASTEXITCODE -ne 0) { throw "Render tool exited with code $LASTEXITCODE" }
Write-Host "Rendered $previewOut and $settingsOut"
