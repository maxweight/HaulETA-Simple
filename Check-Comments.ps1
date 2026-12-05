[CmdletBinding()]
param(
    [Parameter(ValueFromRemainingArguments = $true)]
    [string[]]$Path
)

$ErrorActionPreference = 'Stop'

$root = Split-Path -Parent $MyInvocation.MyCommand.Path
. (Join-Path $root 'Scan-CppSource.ps1')

if (-not $Path -or $Path.Count -eq 0) {
    $Path = Get-CppSourceFiles -Root $root -Extensions '*.cpp', '*.h', '*.rc', '*.ps1'
}

function New-Finding {
    param([int]$Line, [string]$Text)
    return [pscustomobject]@{ Line = $Line; Text = $Text }
}

function Get-CLikeComments {
    param([string]$Text)

    $found = New-Object System.Collections.ArrayList
    $starts = Get-CppLineStarts -Text $Text

    foreach ($span in (Get-CppSpans -Text $Text)) {
        if ($span.Kind -ne 'Comment') { continue }
        if ($span.Text.StartsWith('//', [System.StringComparison]::Ordinal)) {
            $snippet = $span.Text.Trim()
        }
        else {
            $snippet = ($span.Text -replace '\s+', ' ').Trim()
        }
        [void]$found.Add((New-Finding -Line (Find-CppLine -Starts $starts -Offset $span.Start) -Text $snippet))
    }

    return $found
}

function Get-PowerShellComments {
    param([string]$File)

    $tokens = $null
    $errors = $null
    [void][System.Management.Automation.Language.Parser]::ParseFile(
        [System.IO.Path]::GetFullPath($File), [ref]$tokens, [ref]$errors)
    $found = New-Object System.Collections.ArrayList
    foreach ($token in $tokens) {
        if ($token.Kind -ne 'Comment') { continue }
        [void]$found.Add((New-Finding -Line $token.Extent.StartLineNumber -Text ($token.Text -replace '\s+', ' ').Trim()))
    }
    return $found
}

$findings = New-Object System.Collections.ArrayList

foreach ($file in $Path) {
    if (-not (Test-Path -LiteralPath $file)) {
        throw "Not found: $file"
    }
    $full = [System.IO.Path]::GetFullPath($file)
    $extension = [System.IO.Path]::GetExtension($full).ToLowerInvariant()
    $name = Get-CppDisplayPath -Root $root -File $full

    if ($extension -eq '.ps1') {
        $items = Get-PowerShellComments -File $full
    }
    else {
        $items = Get-CLikeComments -Text ([System.IO.File]::ReadAllText($full))
    }

    foreach ($item in $items) {
        [void]$findings.Add("${name}:$($item.Line): $($item.Text)")
    }
}

foreach ($line in $findings) { Write-Output $line }

if ($findings.Count -gt 0) { exit 1 }
exit 0
