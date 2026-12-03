[CmdletBinding()]
param(
    [Parameter(ValueFromRemainingArguments = $true)]
    [string[]]$Path
)

$ErrorActionPreference = 'Stop'

$root = Split-Path -Parent $MyInvocation.MyCommand.Path

if (-not $Path -or $Path.Count -eq 0) {
    $Path = @(
        (Join-Path $root 'HaulETA.cpp'),
        (Join-Path $root 'HaulETA.rc'),
        (Join-Path $root 'Build.ps1'),
        (Join-Path $root 'Prepare-Textures.ps1'),
        (Join-Path $root 'Test.ps1'),
        (Join-Path $root 'tests\HaulETA.tests.cpp')
    )
}

function Get-DisplayPath {
    param([string]$File)
    $full = [System.IO.Path]::GetFullPath($File)
    $prefix = $root.TrimEnd('\', '/') + [System.IO.Path]::DirectorySeparatorChar
    if ($full.StartsWith($prefix, [System.StringComparison]::OrdinalIgnoreCase)) {
        return $full.Substring($prefix.Length)
    }
    return $full
}

function New-Finding {
    param([int]$Line, [string]$Text)
    return [pscustomobject]@{ Line = $Line; Text = $Text }
}

function Get-LineStarts {
    param([string]$Text)
    $starts = New-Object System.Collections.Generic.List[int]
    $starts.Add(0)
    for ($k = 0; $k -lt $Text.Length; $k++) {
        if ($Text[$k] -eq "`n") { $starts.Add($k + 1) }
    }
    return $starts
}

function Find-Line {
    param($Starts, [int]$Offset)
    $lo = 0
    $hi = $Starts.Count - 1
    while ($lo -lt $hi) {
        $mid = [int](($lo + $hi + 1) / 2)
        if ($Starts[$mid] -le $Offset) { $lo = $mid } else { $hi = $mid - 1 }
    }
    return $lo + 1
}

function Get-CLikeComments {
    param([string]$Text)
    $found = New-Object System.Collections.ArrayList
    $starts = Get-LineStarts -Text $Text
    $n = $Text.Length
    $i = 0

    while ($i -lt $n) {
        $c = $Text[$i]

        if ($c -eq '/' -and ($i + 1) -lt $n) {
            $next = $Text[$i + 1]
            if ($next -eq '/') {
                $begin = $i
                while ($i -lt $n -and $Text[$i] -ne "`n") { $i++ }
                $snippet = $Text.Substring($begin, $i - $begin).Trim()
                [void]$found.Add((New-Finding -Line (Find-Line -Starts $starts -Offset $begin) -Text $snippet))
                continue
            }
            if ($next -eq '*') {
                $begin = $i
                $i += 2
                while ($i -lt $n) {
                    if ($Text[$i] -eq '*' -and ($i + 1) -lt $n -and $Text[$i + 1] -eq '/') { $i += 2; break }
                    $i++
                }
                $snippet = ($Text.Substring($begin, $i - $begin) -replace '\s+', ' ').Trim()
                [void]$found.Add((New-Finding -Line (Find-Line -Starts $starts -Offset $begin) -Text $snippet))
                continue
            }
        }

        if ($c -eq 'R' -and ($i + 1) -lt $n -and $Text[$i + 1] -eq '"') {
            $i += 2
            $delimStart = $i
            while ($i -lt $n -and $Text[$i] -ne '(') { $i++ }
            $delim = $Text.Substring($delimStart, $i - $delimStart)
            $i++
            $end = ')' + $delim + '"'
            $hit = $Text.IndexOf($end, $i)
            if ($hit -lt 0) { $i = $n; break }
            $i = $hit + $end.Length
            continue
        }

        if ($c -eq '"' -or $c -eq "'") {
            $quote = $c
            $i++
            while ($i -lt $n) {
                if ($Text[$i] -eq '\') { $i += 2; continue }
                if ($Text[$i] -eq $quote) { $i++; break }
                if ($Text[$i] -eq "`n") { break }
                $i++
            }
            continue
        }

        $i++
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
    $extension = [System.IO.Path]::GetExtension($file).ToLowerInvariant()
    $name = Get-DisplayPath -File $file

    if ($extension -eq '.ps1') {
        $items = Get-PowerShellComments -File $file
    } else {
        $items = Get-CLikeComments -Text ([System.IO.File]::ReadAllText(
            [System.IO.Path]::GetFullPath($file)))
    }

    foreach ($item in $items) {
        [void]$findings.Add("${name}:$($item.Line): $($item.Text)")
    }
}

foreach ($line in $findings) { Write-Output $line }

if ($findings.Count -gt 0) { exit 1 }
exit 0
