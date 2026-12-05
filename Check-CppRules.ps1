[CmdletBinding()]
param(
    [Parameter(ValueFromRemainingArguments = $true)]
    [string[]]$Path
)

$ErrorActionPreference = 'Stop'

$root = Split-Path -Parent $MyInvocation.MyCommand.Path
. (Join-Path $root 'Scan-CppSource.ps1')

if (-not $Path -or $Path.Count -eq 0) {
    $Path = Get-CppSourceFiles -Root $root -Extensions '*.cpp', '*.h'
}

$macroWhitelist = @(
    '#define WIN32_LEAN_AND_MEAN',
    '#define NOMINMAX',
    '#define scs_telemetry_init scs_telemetry_init_sdk_declaration',
    '#define scs_telemetry_shutdown scs_telemetry_shutdown_sdk_declaration',
    '#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN',
    '#undef scs_telemetry_init',
    '#undef scs_telemetry_shutdown'
)

$castAllowList = @(
    'FontInstalled',
    'FindGameWindowCallback',
    'FindGameWindow'
)

$keywordPattern = '\b(?:new|delete|malloc|calloc|realloc|free|goto|try|catch|throw|dynamic_cast|typeid|reinterpret_cast)\b'

$keywordMessages = @{
    'new' = 'new is not allowed; use automatic storage'
    'delete' = 'delete is not allowed; only = delete is permitted'
    'malloc' = 'malloc is not allowed; use automatic storage'
    'calloc' = 'calloc is not allowed; use automatic storage'
    'realloc' = 'realloc is not allowed; use automatic storage'
    'free' = 'free is not allowed; use automatic storage'
    'goto' = 'goto is not allowed'
    'try' = 'try is not allowed; use std::optional or bool'
    'catch' = 'catch is not allowed; use std::optional or bool'
    'throw' = 'throw is not allowed; use std::optional or bool'
    'dynamic_cast' = 'dynamic_cast is not allowed'
    'typeid' = 'typeid is not allowed'
    'reinterpret_cast' = 'reinterpret_cast is only allowed inside the Win32/SCS boundary functions'
}

$trailingSpecifiers = @('const', 'volatile', 'noexcept', 'override', 'final')

function Find-MatchingDelimiter {
    param([string]$Text, [int]$Offset, [char]$OpenChar, [char]$CloseChar)

    $depth = 0
    for ($k = $Offset; $k -lt $Text.Length; $k++) {
        if ($Text[$k] -ceq $OpenChar) {
            $depth++
        }
        elseif ($Text[$k] -ceq $CloseChar) {
            $depth--
            if ($depth -eq 0) { return $k }
        }
    }
    return -1
}

function Get-CppFunctionBodies {
    param([string]$Text)

    $excludedNames = @(
        'if', 'for', 'while', 'switch', 'catch', 'return', 'sizeof', 'do', 'else',
        'class', 'struct', 'union', 'enum', 'namespace', 'template', 'using',
        'extern', 'typedef', 'static_assert', 'decltype', 'operator', 'new', 'delete'
    )
    $starts = Get-CppLineStarts -Text $Text
    $bodies = New-Object System.Collections.Generic.List[object]
    $n = $Text.Length

    for ($index = 0; $index -lt $starts.Count; $index++) {
        $lineStart = $starts[$index]
        if ($lineStart -ge $n) { continue }
        $first = $lineStart
        while ($first -lt $n -and ($Text[$first] -ceq ' ' -or $Text[$first] -ceq "`t")) { $first++ }
        if ($first -ge $n) { continue }
        $lead = $Text[$first]
        if (-not ([char]::IsLetter($lead) -or $lead -ceq '_')) { continue }
        if ($index + 1 -lt $starts.Count) { $lineEnd = $starts[$index + 1] } else { $lineEnd = $n }
        $open = $Text.IndexOf('(', $first)
        if ($open -lt 0 -or $open -ge $lineEnd) { continue }

        $nameEnd = $open
        while ($nameEnd -gt $first -and ($Text[$nameEnd - 1] -ceq ' ' -or $Text[$nameEnd - 1] -ceq "`t")) {
            $nameEnd--
        }
        $nameStart = $nameEnd
        while ($nameStart -gt $first -and (
                [char]::IsLetterOrDigit($Text[$nameStart - 1]) -or $Text[$nameStart - 1] -ceq '_')) {
            $nameStart--
        }
        if ($nameStart -ge $nameEnd) { continue }
        $name = $Text.Substring($nameStart, $nameEnd - $nameStart)
        if ($excludedNames -contains $name) { continue }

        $closeParen = Find-MatchingDelimiter -Text $Text -Offset $open -OpenChar '(' -CloseChar ')'
        if ($closeParen -lt 0) { continue }

        $cursor = $closeParen + 1
        $isDefinition = $false
        while ($cursor -lt $n) {
            while ($cursor -lt $n -and [char]::IsWhiteSpace($Text[$cursor])) { $cursor++ }
            if ($cursor -ge $n) { break }
            $candidate = $Text[$cursor]
            if ($candidate -ceq '{') {
                $isDefinition = $true
                break
            }
            if ($candidate -ceq ';' -or $candidate -ceq '=' -or $candidate -ceq ',') { break }
            if ($candidate -ceq '&') {
                $cursor++
                continue
            }
            $wordEnd = $cursor
            while ($wordEnd -lt $n -and (
                    [char]::IsLetterOrDigit($Text[$wordEnd]) -or $Text[$wordEnd] -ceq '_')) {
                $wordEnd++
            }
            if ($wordEnd -eq $cursor) { break }
            $word = $Text.Substring($cursor, $wordEnd - $cursor)
            if ($trailingSpecifiers -notcontains $word) { break }
            $cursor = $wordEnd
            if ($word -ceq 'noexcept' -and $cursor -lt $n -and $Text[$cursor] -ceq '(') {
                $inner = Find-MatchingDelimiter -Text $Text -Offset $cursor -OpenChar '(' -CloseChar ')'
                if ($inner -lt 0) { break }
                $cursor = $inner + 1
            }
        }
        if (-not $isDefinition) { continue }

        $bodyEnd = Find-MatchingDelimiter -Text $Text -Offset $cursor -OpenChar '{' -CloseChar '}'
        if ($bodyEnd -lt 0) { continue }
        $bodies.Add([pscustomobject]@{ Name = $name; Open = $cursor; Close = $bodyEnd })
    }

    return $bodies
}

function Get-CppEnclosingFunction {
    param($Bodies, [int]$Offset)

    $enclosing = $null
    foreach ($body in $Bodies) {
        if ($Offset -gt $body.Open -and $Offset -lt $body.Close) {
            if ($null -eq $enclosing -or $body.Open -gt $enclosing.Open) { $enclosing = $body }
        }
    }
    if ($null -eq $enclosing) { return '' }
    return $enclosing.Name
}

$output = New-Object System.Collections.Generic.List[string]
$total = 0

foreach ($file in $Path) {
    if (-not (Test-Path -LiteralPath $file)) {
        throw "Not found: $file"
    }
    $full = [System.IO.Path]::GetFullPath($file)
    $name = Get-CppDisplayPath -Root $root -File $full
    $stripped = Get-CppStrippedText -Text ([System.IO.File]::ReadAllText($full))
    $starts = Get-CppLineStarts -Text $stripped

    $scanChars = $stripped.ToCharArray()
    $lineTexts = New-Object System.Collections.Generic.List[string]
    for ($index = 0; $index -lt $starts.Count; $index++) {
        $lineBegin = $starts[$index]
        if ($index + 1 -lt $starts.Count) { $lineEnd = $starts[$index + 1] } else { $lineEnd = $stripped.Length }
        $lineText = $stripped.Substring($lineBegin, $lineEnd - $lineBegin).TrimEnd("`r", "`n")
        $lineTexts.Add($lineText)
        if ($lineText -cnotmatch '^\s*#\s*(?:include|pragma)\b') { continue }
        for ($k = $lineBegin; $k -lt $lineEnd; $k++) {
            if ($scanChars[$k] -cne "`n") { $scanChars[$k] = [char]' ' }
        }
    }
    $scanText = [System.String]::new($scanChars)

    $bodies = Get-CppFunctionBodies -Text $stripped
    $findings = New-Object System.Collections.Generic.List[object]

    foreach ($match in [regex]::Matches($scanText, $keywordPattern)) {
        $keyword = $match.Value
        if ($keyword -ceq 'delete') {
            $probe = $match.Index - 1
            while ($probe -ge 0 -and ($scanText[$probe] -ceq ' ' -or $scanText[$probe] -ceq "`t")) {
                $probe--
            }
            if ($probe -ge 0 -and $scanText[$probe] -ceq '=') { continue }
        }
        if ($keyword -ceq 'reinterpret_cast') {
            $owner = Get-CppEnclosingFunction -Bodies $bodies -Offset $match.Index
            if ($castAllowList -contains $owner) { continue }
        }
        $findings.Add([pscustomobject]@{
            Offset = $match.Index
            Line = (Find-CppLine -Starts $starts -Offset $match.Index)
            Message = $keywordMessages[$keyword]
        })
    }

    foreach ($match in [regex]::Matches($scanText, '\busing\s+namespace\b')) {
        $findings.Add([pscustomobject]@{
            Offset = $match.Index
            Line = (Find-CppLine -Starts $starts -Offset $match.Index)
            Message = 'using namespace is not allowed'
        })
    }

    for ($index = 0; $index -lt $lineTexts.Count; $index++) {
        $line = $lineTexts[$index]
        if ($line -cnotmatch '^\s*#\s*(?:define|undef)\b') { continue }
        $directive = (($line -replace '\s+', ' ').Trim() -replace '^#\s+', '#')
        if ($macroWhitelist -ccontains $directive) { continue }
        $findings.Add([pscustomobject]@{
            Offset = $starts[$index]
            Line = $index + 1
            Message = "non-whitelisted preprocessor directive: $directive"
        })
    }

    foreach ($finding in ($findings | Sort-Object -Property Offset)) {
        $output.Add("${name}:$($finding.Line): $($finding.Message)")
        $total++
    }
}

foreach ($line in $output) { Write-Output $line }

if ($total -gt 0) { exit 1 }
exit 0
