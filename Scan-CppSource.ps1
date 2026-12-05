function Get-CppSpans {
    param([string]$Text)

    $spans = New-Object System.Collections.Generic.List[object]
    if ([string]::IsNullOrEmpty($Text)) { return $spans }

    $n = $Text.Length
    $i = 0

    while ($i -lt $n) {
        $c = $Text[$i]

        if ($c -ceq '/' -and ($i + 1) -lt $n) {
            $next = $Text[$i + 1]
            if ($next -ceq '/') {
                $begin = $i
                while ($i -lt $n -and $Text[$i] -cne "`n") { $i++ }
                $spans.Add([pscustomobject]@{
                    Kind = 'Comment'
                    Start = $begin
                    Length = $i - $begin
                    Text = $Text.Substring($begin, $i - $begin)
                })
                continue
            }
            if ($next -ceq '*') {
                $begin = $i
                $i += 2
                while ($i -lt $n) {
                    if ($Text[$i] -ceq '*' -and ($i + 1) -lt $n -and $Text[$i + 1] -ceq '/') {
                        $i += 2
                        break
                    }
                    $i++
                }
                if ($i -gt $n) { $i = $n }
                $spans.Add([pscustomobject]@{
                    Kind = 'Comment'
                    Start = $begin
                    Length = $i - $begin
                    Text = $Text.Substring($begin, $i - $begin)
                })
                continue
            }
        }

        $prefixLength = 0
        $afterIdentifier = ($i -gt 0) -and (
            [char]::IsLetterOrDigit($Text[$i - 1]) -or $Text[$i - 1] -ceq '_')
        if (-not $afterIdentifier) {
            if ($c -ceq 'R' -and ($i + 1) -lt $n -and $Text[$i + 1] -ceq '"') {
                $prefixLength = 2
            }
            elseif ($c -ceq 'L' -or $c -ceq 'u' -or $c -ceq 'U') {
                $k = $i + 1
                if ($k -lt $n -and $Text[$k] -ceq '8') { $k++ }
                if (($k + 1) -lt $n -and $Text[$k] -ceq 'R' -and $Text[$k + 1] -ceq '"') {
                    $prefixLength = $k + 2 - $i
                }
            }
        }

        if ($prefixLength -gt 0) {
            $begin = $i
            $delimiterStart = $i + $prefixLength
            $k = $delimiterStart
            while ($k -lt $n -and $Text[$k] -cne '(') { $k++ }
            if ($k -ge $n) {
                $i = $n
            }
            else {
                $delimiter = $Text.Substring($delimiterStart, $k - $delimiterStart)
                $closing = ')' + $delimiter + '"'
                $hit = $Text.IndexOf($closing, $k + 1, [System.StringComparison]::Ordinal)
                if ($hit -lt 0) { $i = $n } else { $i = $hit + $closing.Length }
            }
            $spans.Add([pscustomobject]@{
                Kind = 'Literal'
                Start = $begin
                Length = $i - $begin
                Text = $Text.Substring($begin, $i - $begin)
            })
            continue
        }

        if ($c -ceq "'") {
            $runStart = $i - 1
            while ($runStart -ge 0 -and (
                    [char]::IsLetterOrDigit($Text[$runStart]) -or
                    $Text[$runStart] -ceq '_' -or
                    $Text[$runStart] -ceq '.')) {
                $runStart--
            }
            if (($i - 1 - $runStart) -gt 0 -and [char]::IsDigit($Text[$runStart + 1])) {
                $i++
                continue
            }
        }

        if ($c -ceq '"' -or $c -ceq "'") {
            $begin = $i
            $quote = $c
            $i++
            while ($i -lt $n) {
                $d = $Text[$i]
                if ($d -ceq '\') {
                    $i += 2
                    continue
                }
                if ($d -ceq $quote) {
                    $i++
                    break
                }
                if ($d -ceq "`n") { break }
                $i++
            }
            if ($i -gt $n) { $i = $n }
            $spans.Add([pscustomobject]@{
                Kind = 'Literal'
                Start = $begin
                Length = $i - $begin
                Text = $Text.Substring($begin, $i - $begin)
            })
            continue
        }

        $i++
    }

    return $spans
}

function Get-CppStrippedText {
    param([string]$Text)

    $chars = $Text.ToCharArray()
    foreach ($span in (Get-CppSpans -Text $Text)) {
        for ($k = 0; $k -lt $span.Length; $k++) {
            $index = $span.Start + $k
            if ($chars[$index] -cne "`n") { $chars[$index] = [char]' ' }
        }
    }
    return [System.String]::new($chars)
}

function Get-CppLineStarts {
    param([string]$Text)

    $starts = New-Object System.Collections.Generic.List[int]
    $starts.Add(0)
    for ($k = 0; $k -lt $Text.Length; $k++) {
        if ($Text[$k] -ceq "`n") { $starts.Add($k + 1) }
    }
    return $starts
}

function Find-CppLine {
    param($Starts, [int]$Offset)

    $lo = 0
    $hi = $Starts.Count - 1
    while ($lo -lt $hi) {
        $mid = [int](($lo + $hi + 1) / 2)
        if ($Starts[$mid] -le $Offset) { $lo = $mid } else { $hi = $mid - 1 }
    }
    return $lo + 1
}

function Get-CppDisplayPath {
    param([string]$Root, [string]$File)

    $full = [System.IO.Path]::GetFullPath($File)
    $prefix = $Root.TrimEnd('\', '/') + [System.IO.Path]::DirectorySeparatorChar
    if ($full.StartsWith($prefix, [System.StringComparison]::OrdinalIgnoreCase)) {
        return $full.Substring($prefix.Length)
    }
    return $full
}

function Get-CppSourceFiles {
    param([string]$Root, [string[]]$Extensions)

    $excluded = @('thirdparty', 'build')
    $files = New-Object System.Collections.Generic.List[string]
    $pending = New-Object System.Collections.Generic.Queue[string]
    $pending.Enqueue([System.IO.Path]::GetFullPath($Root))

    while ($pending.Count -gt 0) {
        $directory = $pending.Dequeue()
        foreach ($extension in $Extensions) {
            foreach ($file in [System.IO.Directory]::GetFiles($directory, $extension)) {
                $files.Add($file)
            }
        }
        foreach ($child in [System.IO.Directory]::GetDirectories($directory)) {
            $leaf = [System.IO.Path]::GetFileName($child)
            if ($excluded -contains $leaf) { continue }
            $pending.Enqueue($child)
        }
    }

    return $files
}
