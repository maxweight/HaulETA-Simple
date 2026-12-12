[CmdletBinding()]
param(
    [switch]$Write,
    [string]$Root
)

$ErrorActionPreference = 'Stop'

if (-not $Root) { $Root = Split-Path -Parent $MyInvocation.MyCommand.Path }
$Root = [System.IO.Path]::GetFullPath($Root)

$pairs = @(
    @{ Zh = 'README.md'; En = 'README.en.md' }
    @{ Zh = 'CHANGELOG.md'; En = 'CHANGELOG.en.md' }
)

$switchPattern = '^\s*\[[^\]]+\]\([^)]+\)\s*\|\s*\[[^\]]+\]\([^)]+\)\s*$'
$declarationPattern = 'chinese original is authoritative'
$headingPattern = '^(#{1,6})[ \t]+(\S.*?)[ \t]*$'
$imageDocuments = @('README.md', 'README.en.md')
$imageReferencePattern = '!\[[^\]]*\]\(([^)\s]+)\)'
$versionSources = @(
    @{ Name = 'README.md'; Pattern = '\*\*版本 ([0-9][0-9.]*)\*\*' }
    @{ Name = 'README.en.md'; Pattern = '\*\*Version ([0-9][0-9.]*)\*\*' }
    @{ Name = 'Build.ps1'; Pattern = 'Built HaulETA Simple v([0-9][0-9.]*)' }
    @{ Name = 'src/SettingsMenu.h'; Pattern = 'kVersionTitle\[\] = L"HaulETA Simple ([0-9][0-9.]*)' }
)
$binaryDirectory = 'bin'

function Split-DocumentLines {
    param([string]$Text)
    $normalized = $Text.Replace("`r`n", "`n").Replace("`r", "`n")
    return $normalized.Split([char]10)
}

function Get-FenceMask {
    param([string[]]$Lines)

    $mask = New-Object 'bool[]' $Lines.Count
    $openChar = [char]0
    $openLength = 0

    for ($index = 0; $index -lt $Lines.Count; $index++) {
        $trimmed = $Lines[$index].TrimStart()
        if ($openLength -gt 0) {
            $mask[$index] = $true
            $run = 0
            while ($run -lt $trimmed.Length -and $trimmed[$run] -eq $openChar) { $run++ }
            if ($run -ge $openLength -and $trimmed.Substring($run).Trim().Length -eq 0) {
                $openChar = [char]0
                $openLength = 0
            }
            continue
        }
        if ($trimmed.Length -lt 3) { continue }
        $first = $trimmed[0]
        if ($first -ne [char]'`' -and $first -ne [char]'~') { continue }
        $run = 0
        while ($run -lt $trimmed.Length -and $trimmed[$run] -eq $first) { $run++ }
        if ($run -lt 3) { continue }
        $mask[$index] = $true
        $openChar = $first
        $openLength = $run
    }

    return $mask
}

function Get-Slug {
    param([string]$Text)

    $builder = New-Object System.Text.StringBuilder
    foreach ($character in $Text.ToLowerInvariant().ToCharArray()) {
        if ([char]::IsLetterOrDigit($character)) { [void]$builder.Append($character) }
        else { [void]$builder.Append('-') }
    }
    $slug = $builder.ToString() -replace '-{2,}', '-'
    $slug = $slug.Trim('-')
    if ($slug.Length -eq 0) { $slug = 'section' }
    return $slug
}

function Get-Document {
    param([string]$Path)

    $lines = Split-DocumentLines -Text ([System.IO.File]::ReadAllText($Path))
    $mask = Get-FenceMask -Lines $lines
    $headings = New-Object System.Collections.Generic.List[object]

    for ($index = 0; $index -lt $lines.Count; $index++) {
        if ($mask[$index]) { continue }
        $match = [regex]::Match($lines[$index], $headingPattern)
        if (-not $match.Success) { continue }
        $headings.Add([pscustomobject]@{
            Index = $index
            Level = $match.Groups[1].Value.Length
            Text = $match.Groups[2].Value
        })
    }

    $preambleEnd = $lines.Count - 1
    if ($headings.Count -gt 0) { $preambleEnd = $headings[0].Index - 1 }

    $hasPreamble = $false
    for ($index = 0; $index -le $preambleEnd; $index++) {
        if ($mask[$index]) { $hasPreamble = $true }
        elseif ($lines[$index].Trim().Length -gt 0) { $hasPreamble = $true }
    }

    $sections = New-Object System.Collections.Generic.List[object]
    if ($hasPreamble) {
        $sections.Add([pscustomobject]@{ Key = '/'; Level = 0; Start = 0; End = $preambleEnd })
    }

    $stack = New-Object System.Collections.Generic.List[string]
    $occurrences = @{}
    for ($index = 0; $index -lt $headings.Count; $index++) {
        $heading = $headings[$index]
        while ($stack.Count -ge $heading.Level) { $stack.RemoveAt($stack.Count - 1) }
        $stack.Add((Get-Slug -Text $heading.Text))
        $key = '/' + ($stack.ToArray() -join '/')
        $count = 0
        if ($occurrences.ContainsKey($key)) { $count = $occurrences[$key] }
        $count++
        $occurrences[$key] = $count
        if ($count -gt 1) { $key = $key + '~' + $count }
        $end = $lines.Count - 1
        if ($index + 1 -lt $headings.Count) { $end = $headings[$index + 1].Index - 1 }
        $sections.Add([pscustomobject]@{ Key = $key; Level = $heading.Level; Start = $heading.Index; End = $end })
    }

    return [pscustomobject]@{
        Lines = $lines
        Mask = $mask
        Headings = $headings
        Sections = $sections
    }
}

function Get-SectionDigest {
    param([string[]]$Lines, [bool[]]$Mask, [int]$Start, [int]$End)

    $kept = New-Object System.Collections.Generic.List[string]
    for ($index = $Start; $index -le $End; $index++) {
        if ($Mask[$index]) { continue }
        $line = $Lines[$index].TrimEnd()
        if ($line -match $switchPattern) { continue }
        $kept.Add($line)
    }
    while ($kept.Count -gt 0 -and $kept[$kept.Count - 1].Length -eq 0) { $kept.RemoveAt($kept.Count - 1) }

    $text = $kept.ToArray() -join "`n"
    $sha = [System.Security.Cryptography.SHA256]::Create()
    try { $hash = $sha.ComputeHash([System.Text.Encoding]::UTF8.GetBytes($text)) }
    finally { $sha.Dispose() }
    $hex = [System.BitConverter]::ToString($hash).Replace('-', '').ToLowerInvariant()
    return $hex.Substring(0, 16)
}

function Test-EnglishStructure {
    param($Document, [string]$Name)

    $problems = New-Object System.Collections.Generic.List[string]
    if ($Document.Headings.Count -eq 0 -or $Document.Headings[0].Level -ne 1) {
        $problems.Add("${Name}: the document does not start with a level 1 heading")
        return $problems
    }

    $h1 = $Document.Headings[0]
    $end = $Document.Lines.Count - 1
    if ($Document.Headings.Count -gt 1) { $end = $Document.Headings[1].Index - 1 }

    $switchFound = $false
    $blocks = New-Object System.Collections.Generic.List[object]
    $current = New-Object System.Collections.Generic.List[string]
    for ($index = $h1.Index + 1; $index -le $end; $index++) {
        if ($Document.Mask[$index]) { continue }
        $line = $Document.Lines[$index]
        if ($line.Trim().Length -eq 0) {
            if ($current.Count -gt 0) {
                $blocks.Add($current.ToArray())
                $current = New-Object System.Collections.Generic.List[string]
            }
            continue
        }
        if ($line -match $switchPattern) { $switchFound = $true }
        $current.Add($line)
    }
    if ($current.Count -gt 0) { $blocks.Add($current.ToArray()) }

    if (-not $switchFound) { $problems.Add("${Name}: the language switch line is missing after the level 1 heading") }

    $declared = $false
    foreach ($block in $blocks) {
        $switchOnly = $true
        foreach ($line in $block) {
            if ($line -notmatch $switchPattern) {
                $switchOnly = $false
                break
            }
        }
        if ($switchOnly) { continue }
        foreach ($line in $block) {
            if ($line.ToLowerInvariant().Contains($declarationPattern)) { $declared = $true }
        }
        break
    }
    if (-not $declared) { $problems.Add("${Name}: the first content block does not state that the Chinese original is authoritative") }

    return $problems
}

function Get-LevelSequence {
    param($Document)
    $levels = @()
    foreach ($section in $Document.Sections) { $levels += [string]$section.Level }
    return ($levels -join ',')
}

function Get-ImageReferences {
    param([string]$Path)

    $references = New-Object System.Collections.Generic.List[string]
    $text = [System.IO.File]::ReadAllText($Path)
    foreach ($match in [regex]::Matches($text, $imageReferencePattern)) {
        $target = $match.Groups[1].Value
        if ($target.StartsWith('docs/', [System.StringComparison]::Ordinal)) { $references.Add($target) }
    }
    return $references
}

function Get-ImageFindings {
    $problems = New-Object System.Collections.Generic.List[string]
    $referenced = @{}
    $present = $false
    foreach ($name in $imageDocuments) {
        $path = Join-Path $Root $name
        if (-not (Test-Path -LiteralPath $path -PathType Leaf)) { continue }
        $present = $true
        $references = Get-ImageReferences -Path $path
        $referenced[$name] = $references
        foreach ($reference in $references) {
            if (-not (Test-Path -LiteralPath (Join-Path $Root $reference) -PathType Leaf)) {
                $problems.Add("${name}: the referenced image $reference is missing")
            }
        }
    }
    if (-not $present) { return $problems }

    $docsPath = Join-Path $Root 'docs'
    if (-not (Test-Path -LiteralPath $docsPath -PathType Container)) { return $problems }
    foreach ($file in (Get-ChildItem -LiteralPath $docsPath -File -Filter '*.png' | Sort-Object -Property Name)) {
        $relative = 'docs/' + $file.Name
        foreach ($name in $imageDocuments) {
            if (-not $referenced.ContainsKey($name)) { continue }
            if (-not $referenced[$name].Contains($relative)) {
                $problems.Add("${relative}: the image is not referenced by $name")
            }
        }
    }
    return $problems
}

function Get-VersionFindings {
    $problems = New-Object System.Collections.Generic.List[string]
    $versionPath = Join-Path $Root 'VERSION.txt'
    if (-not (Test-Path -LiteralPath $versionPath -PathType Leaf)) { return $problems }
    $version = ([System.IO.File]::ReadAllText($versionPath)).Trim()

    foreach ($source in $versionSources) {
        $path = Join-Path $Root $source.Name
        if (-not (Test-Path -LiteralPath $path -PathType Leaf)) {
            $problems.Add("$($source.Name): the version line is missing")
            continue
        }
        $match = [regex]::Match([System.IO.File]::ReadAllText($path), $source.Pattern)
        if (-not $match.Success) {
            $problems.Add("$($source.Name): the version line is missing")
            continue
        }
        if ($match.Groups[1].Value -ne $version) {
            $problems.Add("$($source.Name): the version $($match.Groups[1].Value) does not match VERSION.txt ($version)")
        }
    }
    return $problems
}

function Get-BinaryFindings {
    $problems = New-Object System.Collections.Generic.List[string]
    if (Test-Path -LiteralPath (Join-Path $Root $binaryDirectory)) {
        $problems.Add("${binaryDirectory}: the repository ships a prebuilt binary directory")
    }
    return $problems
}

$findings = New-Object System.Collections.Generic.List[string]

foreach ($pair in $pairs) {
    $zhName = $pair.Zh
    $enName = $pair.En
    $recordName = $pair.Zh + '.i18n.json'
    $zhPath = Join-Path $Root $zhName
    $enPath = Join-Path $Root $enName
    $recordPath = Join-Path $Root $recordName

    if (-not (Test-Path -LiteralPath $zhPath -PathType Leaf)) {
        $findings.Add("${zhName}: the document file is missing")
        continue
    }
    if (-not (Test-Path -LiteralPath $enPath -PathType Leaf)) {
        $findings.Add("${enName}: the document file is missing")
        continue
    }

    $zh = Get-Document -Path $zhPath
    $en = Get-Document -Path $enPath

    $structural = $false

    foreach ($problem in (Test-EnglishStructure -Document $en -Name $enName)) {
        $findings.Add($problem)
        $structural = $true
    }

    if ($zh.Sections.Count -ne $en.Sections.Count) {
        $findings.Add("${recordName}: the section count differs (zh: $($zh.Sections.Count), en: $($en.Sections.Count))")
        $structural = $true
    }
    elseif ((Get-LevelSequence -Document $zh) -ne (Get-LevelSequence -Document $en)) {
        $findings.Add("${recordName}: the section order differs (zh: $(Get-LevelSequence -Document $zh); en: $(Get-LevelSequence -Document $en))")
        $structural = $true
    }

    if ($structural) { continue }

    $keys = New-Object System.Collections.Generic.List[string]
    $zhDigests = New-Object System.Collections.Generic.List[string]
    $enDigests = New-Object System.Collections.Generic.List[string]
    for ($index = 0; $index -lt $zh.Sections.Count; $index++) {
        $zhSection = $zh.Sections[$index]
        $enSection = $en.Sections[$index]
        $keys.Add($zhSection.Key)
        $zhDigests.Add((Get-SectionDigest -Lines $zh.Lines -Mask $zh.Mask -Start $zhSection.Start -End $zhSection.End))
        $enDigests.Add((Get-SectionDigest -Lines $en.Lines -Mask $en.Mask -Start $enSection.Start -End $enSection.End))
    }

    if ($Write) {
        $record = [ordered]@{}
        for ($index = 0; $index -lt $keys.Count; $index++) {
            $record[$keys[$index]] = [ordered]@{ zh = $zhDigests[$index]; en = $enDigests[$index] }
        }
        $text = (ConvertTo-Json -InputObject $record -Depth 4) -replace "`r`n", "`n"
        $text = $text + "`n"
        $existing = ''
        if (Test-Path -LiteralPath $recordPath -PathType Leaf) {
            $existing = [System.IO.File]::ReadAllText($recordPath)
        }
        if ($existing -ne $text) { [System.IO.File]::WriteAllText($recordPath, $text) }
        continue
    }

    if (-not (Test-Path -LiteralPath $recordPath -PathType Leaf)) {
        $findings.Add("${recordName}: the record file is missing")
        continue
    }

    $record = $null
    try {
        $record = ConvertFrom-Json -InputObject ([System.IO.File]::ReadAllText($recordPath)) -AsHashtable
    }
    catch {
        $findings.Add("${recordName}: the record file is not a JSON object of section entries")
        continue
    }
    if ($record -isnot [System.Collections.IDictionary]) {
        $findings.Add("${recordName}: the record file is not a JSON object of section entries")
        continue
    }

    for ($index = 0; $index -lt $keys.Count; $index++) {
        $key = $keys[$index]
        if (-not $record.Contains($key)) {
            $findings.Add("${recordName}: section $key is not recorded")
            continue
        }
        $entry = $record[$key]
        if ($entry -isnot [System.Collections.IDictionary]) {
            $findings.Add("${recordName}: section $key has no digest pair")
            continue
        }
        $sides = New-Object System.Collections.Generic.List[string]
        if (-not $entry.Contains('zh') -or $entry['zh'] -ne $zhDigests[$index]) { $sides.Add('zh') }
        if (-not $entry.Contains('en') -or $entry['en'] -ne $enDigests[$index]) { $sides.Add('en') }
        if ($sides.Count -gt 0) {
            $findings.Add("${recordName}: section $key is out of sync ($($sides.ToArray() -join ', '))")
        }
    }

    foreach ($recordKey in $record.Keys) {
        if (-not $keys.Contains($recordKey)) {
            $findings.Add("${recordName}: the recorded section $recordKey is not present in the documents")
        }
    }
}

if (-not $Write) {
    foreach ($problem in (Get-ImageFindings)) { $findings.Add($problem) }
    foreach ($problem in (Get-VersionFindings)) { $findings.Add($problem) }
    foreach ($problem in (Get-BinaryFindings)) { $findings.Add($problem) }
}

foreach ($line in $findings) { Write-Output $line }

if ($findings.Count -gt 0) { exit 1 }
exit 0
