[CmdletBinding()]
param()

$ErrorActionPreference = 'Stop'

$root = Split-Path -Parent (Split-Path -Parent $MyInvocation.MyCommand.Path)
$gate = Join-Path $root 'Check-Docs.ps1'
$work = Join-Path ([System.IO.Path]::GetTempPath()) ('DocsTests-' + [guid]::NewGuid().ToString('N'))

$zhName = 'README.md'
$enName = 'README.en.md'
$recordName = 'README.md.i18n.json'
$switchZh = '[简体中文](README.md) | [English](README.en.md)'
$switchEn = '[English](README.en.md) | [简体中文](README.md)'
$declaration = '> This English version is a translation. The Chinese original is authoritative.'

function Get-ZhLines {
    return @(
        '# 示例文档',
        '',
        $switchZh,
        '',
        '这是正文简介。',
        '',
        '## 用法',
        '',
        '安装说明。',
        '',
        '### 设置',
        '',
        '设置说明。',
        '',
        '```text',
        '示例代码',
        '```',
        '',
        '## 许可',
        '',
        '许可说明。'
    )
}

function Get-EnLines {
    return @(
        '# Sample document',
        '',
        $switchEn,
        '',
        $declaration,
        '',
        '## Usage',
        '',
        'Installation notes.',
        '',
        '### Settings',
        '',
        'Settings notes.',
        '',
        '```text',
        'sample code',
        '```',
        '',
        '## License',
        '',
        'License notes.'
    )
}

function Write-Doc {
    param([string]$Path, [string[]]$Lines, [string]$NewLine = "`n")
    [System.IO.File]::WriteAllText($Path, (($Lines -join $NewLine) + $NewLine))
}

function New-Pair {
    param([string]$Directory, [string[]]$Zh, [string[]]$En, [string]$NewLine = "`n")
    Write-Doc -Path (Join-Path $Directory $zhName) -Lines $Zh -NewLine $NewLine
    Write-Doc -Path (Join-Path $Directory $enName) -Lines $En -NewLine $NewLine
}

function New-BasePair {
    param([string]$Directory)
    New-Pair -Directory $Directory -Zh (Get-ZhLines) -En (Get-EnLines)
}

function Set-DocText {
    param([string]$Path, [string]$Old, [string]$New)
    $text = [System.IO.File]::ReadAllText($Path)
    [System.IO.File]::WriteAllText($Path, $text.Replace($Old, $New))
}

function New-BinaryDirectory {
    param([string]$Directory)
    $bin = Join-Path $Directory 'bin'
    New-Item -ItemType Directory -Path $bin -Force | Out-Null
    [System.IO.File]::WriteAllText((Join-Path $bin 'HaulETA.dll'), 'binary')
}

function New-AssetRoot {
    param([string]$Directory, [string]$Version = '0.3.0')

    $zh = Get-ZhLines
    $en = Get-EnLines
    $zh = @($zh[0..3]) + @("**版本 $Version** · 见 [CHANGELOG.md](CHANGELOG.md)", '') + @($zh[4..($zh.Count - 1)])
    $en = @($en[0..4]) + @('', "**Version $Version** · see [CHANGELOG.md](CHANGELOG.md)") + @($en[5..($en.Count - 1)])
    $zh = $zh + @('', '![预览](docs/preview.png)')
    $en = $en + @('', '![preview](docs/preview.png)')
    New-Pair -Directory $Directory -Zh $zh -En $en

    [System.IO.File]::WriteAllText((Join-Path $Directory 'VERSION.txt'), $Version + "`n")
    [System.IO.File]::WriteAllText((Join-Path $Directory 'Build.ps1'),
        'Write-Host "Built HaulETA Simple v' + $Version + ': out"' + "`n")

    $src = Join-Path $Directory 'src'
    New-Item -ItemType Directory -Path $src -Force | Out-Null
    [System.IO.File]::WriteAllText((Join-Path $src 'SettingsMenu.h'),
        'constexpr wchar_t kVersionTitle[] = L"HaulETA Simple ' + $Version + '";' + "`n")

    $docs = Join-Path $Directory 'docs'
    New-Item -ItemType Directory -Path $docs -Force | Out-Null
    [System.IO.File]::WriteAllText((Join-Path $docs 'preview.png'), 'png')

    Invoke-Record -Directory $Directory
}

function New-InjectedGate {
    param([string]$Path, [string[]]$Entries)

    $text = [System.IO.File]::ReadAllText($gate)
    $block = '$pairs = @(' + "`n" + (($Entries | ForEach-Object { '    ' + $_ }) -join "`n") + "`n" + ')'
    $match = [regex]::Match($text, '(?s)\$pairs = @\(.*?\n\)')
    if (-not $match.Success) { throw 'the pair list was not found in Check-Docs.ps1' }
    $patched = $text.Substring(0, $match.Index) + $block + $text.Substring($match.Index + $match.Length)
    [System.IO.File]::WriteAllText($Path, $patched)
}

function Invoke-Gate {
    param([string]$Directory, [string]$Gate = $injectedGate)
    $collected = New-Object System.Collections.Generic.List[string]
    $raw = & $Gate -Root $Directory
    foreach ($item in $raw) { $collected.Add([string]$item) }
    return [pscustomobject]@{ ExitCode = $LASTEXITCODE; Output = $collected }
}

function Invoke-Record {
    param([string]$Directory)
    $null = & $injectedGate -Root $Directory -Write
    if ($LASTEXITCODE -ne 0) { throw "recording $Directory failed with exit code $LASTEXITCODE" }
}

function Get-RecordText {
    param([string]$Directory)
    return [System.IO.File]::ReadAllText((Join-Path $Directory $recordName))
}

function Get-RecordKeys {
    param([string]$Text)
    $keys = @()
    foreach ($match in [regex]::Matches($Text, '(?m)^  "([^"]+)": \{')) { $keys += $match.Groups[1].Value }
    return $keys
}

$cases = @(
    @{
        Name = 'passing-pair'
        Setup = { param($dir) New-BasePair -Directory $dir; Invoke-Record -Directory $dir }
        ExpectedExit = 0
        Contains = @()
    },
    @{
        Name = 'zh-side-change-is-reported'
        Setup = {
            param($dir)
            New-BasePair -Directory $dir
            Invoke-Record -Directory $dir
            $zh = Get-ZhLines
            $zh[8] = '安装说明已更新。'
            Write-Doc -Path (Join-Path $dir $zhName) -Lines $zh
        }
        ExpectedExit = 1
        Contains = @('README.md.i18n.json: section /示例文档/用法 is out of sync (zh)')
    },
    @{
        Name = 'en-side-change-is-reported'
        Setup = {
            param($dir)
            New-BasePair -Directory $dir
            Invoke-Record -Directory $dir
            $en = Get-EnLines
            $en[8] = 'Installation notes, revised.'
            Write-Doc -Path (Join-Path $dir $enName) -Lines $en
        }
        ExpectedExit = 1
        Contains = @('README.md.i18n.json: section /示例文档/用法 is out of sync (en)')
    },
    @{
        Name = 'both-sides-change-is-reported'
        Setup = {
            param($dir)
            New-BasePair -Directory $dir
            Invoke-Record -Directory $dir
            $zh = Get-ZhLines
            $en = Get-EnLines
            $zh[20] = '许可说明已更新。'
            $en[20] = 'License notes, revised.'
            New-Pair -Directory $dir -Zh $zh -En $en
        }
        ExpectedExit = 1
        Contains = @('section /示例文档/许可 is out of sync (zh, en)')
    },
    @{
        Name = 'missing-record-file'
        Setup = { param($dir) New-BasePair -Directory $dir }
        ExpectedExit = 1
        Contains = @('README.md.i18n.json: the record file is missing')
    },
    @{
        Name = 'record-not-json'
        Setup = {
            param($dir)
            New-BasePair -Directory $dir
            [System.IO.File]::WriteAllText((Join-Path $dir $recordName), '{ not json')
        }
        ExpectedExit = 1
        Contains = @('README.md.i18n.json: the record file is not a JSON object of section entries')
    },
    @{
        Name = 'section-count-mismatch'
        Setup = {
            param($dir)
            New-BasePair -Directory $dir
            Invoke-Record -Directory $dir
            $en = @(
                '# Sample document',
                '',
                $switchEn,
                '',
                $declaration,
                '',
                '## Usage',
                '',
                'Installation notes.',
                '',
                '## License',
                '',
                'License notes.'
            )
            Write-Doc -Path (Join-Path $dir $enName) -Lines $en
        }
        ExpectedExit = 1
        Contains = @('README.md.i18n.json: the section count differs (zh: 4, en: 3)')
    },
    @{
        Name = 'section-order-mismatch'
        Setup = {
            param($dir)
            New-BasePair -Directory $dir
            Invoke-Record -Directory $dir
            $en = Get-EnLines
            $en[10] = '#### Settings'
            Write-Doc -Path (Join-Path $dir $enName) -Lines $en
        }
        ExpectedExit = 1
        Contains = @('README.md.i18n.json: the section order differs (zh: 1,2,3,2; en: 1,2,4,2)')
    },
    @{
        Name = 'fenced-code-change-only'
        Setup = {
            param($dir)
            New-BasePair -Directory $dir
            Invoke-Record -Directory $dir
            $zh = Get-ZhLines
            $en = Get-EnLines
            $zh[15] = '示例代码 v2'
            $en[15] = 'sample code v2'
            New-Pair -Directory $dir -Zh $zh -En $en
        }
        ExpectedExit = 0
        Contains = @()
    },
    @{
        Name = 'fenced-info-string-change-only'
        Setup = {
            param($dir)
            New-BasePair -Directory $dir
            Invoke-Record -Directory $dir
            $zh = Get-ZhLines
            $en = Get-EnLines
            $zh[14] = '~~~powershell'
            $zh[16] = '~~~'
            $en[14] = '~~~powershell'
            $en[16] = '~~~'
            New-Pair -Directory $dir -Zh $zh -En $en
        }
        ExpectedExit = 0
        Contains = @()
    },
    @{
        Name = 'switch-line-change-only'
        Setup = {
            param($dir)
            New-BasePair -Directory $dir
            Invoke-Record -Directory $dir
            $zh = Get-ZhLines
            $en = Get-EnLines
            $zh[2] = '[中文](README.md) | [English](README.en.md)'
            $en[2] = '[English](README.en.md) | [中文](README.md)'
            New-Pair -Directory $dir -Zh $zh -En $en
        }
        ExpectedExit = 0
        Contains = @()
    },
    @{
        Name = 'english-missing-statement'
        Setup = {
            param($dir)
            New-BasePair -Directory $dir
            Invoke-Record -Directory $dir
            $en = Get-EnLines
            $en[4] = '> An English translation of the Chinese document.'
            Write-Doc -Path (Join-Path $dir $enName) -Lines $en
        }
        ExpectedExit = 1
        Contains = @('README.en.md: the first content block does not state that the Chinese original is authoritative')
    },
    @{
        Name = 'english-missing-switch-line'
        Setup = {
            param($dir)
            New-BasePair -Directory $dir
            Invoke-Record -Directory $dir
            $en = Get-EnLines
            $en[2] = ''
            Write-Doc -Path (Join-Path $dir $enName) -Lines $en
        }
        ExpectedExit = 1
        Contains = @('README.en.md: the language switch line is missing after the level 1 heading')
    },
    @{
        Name = 'english-missing-h1'
        Setup = {
            param($dir)
            New-BasePair -Directory $dir
            Invoke-Record -Directory $dir
            $en = Get-EnLines
            $en[0] = '## Sample document'
            Write-Doc -Path (Join-Path $dir $enName) -Lines $en
        }
        ExpectedExit = 1
        Contains = @('README.en.md: the document does not start with a level 1 heading')
    },
    @{
        Name = 'write-then-validate'
        Setup = {
            param($dir)
            New-BasePair -Directory $dir
            Invoke-Record -Directory $dir
        }
        ExpectedExit = 0
        Contains = @()
        After = {
            param($dir)
            $problems = @()
            $path = Join-Path $dir $recordName
            if (-not (Test-Path -LiteralPath $path)) { $problems += 'the record file was not created' }
            return $problems
        }
    },
    @{
        Name = 'write-is-skipped-when-nothing-changed'
        Setup = { param($dir) New-BasePair -Directory $dir; Invoke-Record -Directory $dir }
        ExpectedExit = 0
        Contains = @()
        After = {
            param($dir)
            $problems = @()
            $path = Join-Path $dir $recordName
            $before = [System.IO.File]::ReadAllBytes($path)
            $stamp = (Get-Item -LiteralPath $path).LastWriteTimeUtc
            Start-Sleep -Milliseconds 40
            Invoke-Record -Directory $dir
            $after = [System.IO.File]::ReadAllBytes($path)
            if ((Get-Item -LiteralPath $path).LastWriteTimeUtc -ne $stamp) { $problems += 'the record file was rewritten although nothing changed' }
            if ([System.Convert]::ToBase64String($before) -ne [System.Convert]::ToBase64String($after)) { $problems += 'the record file bytes changed although nothing changed' }
            return $problems
        }
    },
    @{
        Name = 'record-order-and-line-endings'
        Setup = { param($dir) New-BasePair -Directory $dir; Invoke-Record -Directory $dir }
        ExpectedExit = 0
        Contains = @()
        After = {
            param($dir)
            $problems = @()
            $text = Get-RecordText -Directory $dir
            if ($text.Contains("`r")) { $problems += 'the record file contains a carriage return' }
            if (-not $text.EndsWith("`n")) { $problems += 'the record file does not end with a line feed' }
            if ($text.EndsWith("`n`n")) { $problems += 'the record file ends with more than one line feed' }
            $expected = @('/示例文档', '/示例文档/用法', '/示例文档/用法/设置', '/示例文档/许可')
            $actual = Get-RecordKeys -Text $text
            if (($actual -join '|') -ne ($expected -join '|')) { $problems += "record key order is '$($actual -join ',')', expected '$($expected -join ',')'" }
            return $problems
        }
    },
    @{
        Name = 'duplicate-headings-get-suffixes'
        Setup = {
            param($dir)
            $zh = @(
                '# 示例文档',
                '',
                $switchZh,
                '',
                '## 备注',
                '',
                '第一次。',
                '',
                '## 备注',
                '',
                '第二次。',
                '',
                '## 备注',
                '',
                '第三次。'
            )
            $en = @(
                '# Sample document',
                '',
                $switchEn,
                '',
                $declaration,
                '',
                '## Notes',
                '',
                'First.',
                '',
                '## Notes',
                '',
                'Second.',
                '',
                '## Notes',
                '',
                'Third.'
            )
            New-Pair -Directory $dir -Zh $zh -En $en
            Invoke-Record -Directory $dir
        }
        ExpectedExit = 0
        Contains = @()
        After = {
            param($dir)
            $problems = @()
            $actual = Get-RecordKeys -Text (Get-RecordText -Directory $dir)
            $expected = @('/示例文档', '/示例文档/备注', '/示例文档/备注~2', '/示例文档/备注~3')
            if (($actual -join '|') -ne ($expected -join '|')) { $problems += "record keys are '$($actual -join ',')', expected '$($expected -join ',')'" }
            return $problems
        }
    },
    @{
        Name = 'crlf-and-lf-produce-the-same-record'
        Setup = {
            param($dir)
            New-Pair -Directory $dir -Zh (Get-ZhLines) -En (Get-EnLines) -NewLine "`r`n"
            Invoke-Record -Directory $dir
            $script:crlfRecord = Get-RecordText -Directory $dir
            New-Pair -Directory $dir -Zh (Get-ZhLines) -En (Get-EnLines) -NewLine "`n"
        }
        ExpectedExit = 0
        Contains = @()
        After = {
            param($dir)
            $problems = @()
            $text = Get-RecordText -Directory $dir
            if ($text.Contains("`r")) { $problems += 'the record file contains a carriage return' }
            if ($text -ne $script:crlfRecord) { $problems += 'CRLF and LF sources produced different records' }
            return $problems
        }
    },
    @{
        Name = 'trailing-whitespace-is-ignored'
        Setup = {
            param($dir)
            New-BasePair -Directory $dir
            Invoke-Record -Directory $dir
            $zh = Get-ZhLines
            $en = Get-EnLines
            $zh[8] = '安装说明。   '
            $en[8] = 'Installation notes.' + "`t"
            New-Pair -Directory $dir -Zh $zh -En $en
        }
        ExpectedExit = 0
        Contains = @()
    },
    @{
        Name = 'unlisted-document-is-silent'
        Setup = {
            param($dir)
            New-BasePair -Directory $dir
            Invoke-Record -Directory $dir
            [System.IO.File]::WriteAllText((Join-Path $dir 'NOTES.md'), "# Notes`n`nsome text`n")
            [System.IO.File]::WriteAllText((Join-Path $dir 'NOTES.en.md'), "# Notes`n`nsome text`n")
        }
        ExpectedExit = 0
        Contains = @()
    },
    @{
        Name = 'section-added-to-both-sides-is-unrecorded'
        Setup = {
            param($dir)
            New-BasePair -Directory $dir
            Invoke-Record -Directory $dir
            $zh = Get-ZhLines
            $en = Get-EnLines
            $zh += @('', '## 附录', '', '附录说明。')
            $en += @('', '## Appendix', '', 'Appendix notes.')
            New-Pair -Directory $dir -Zh $zh -En $en
        }
        ExpectedExit = 1
        Contains = @('README.md.i18n.json: section /示例文档/附录 is not recorded')
    },
    @{
        Name = 'repository-documents-are-in-sync'
        Setup = { param($dir) }
        Gate = $gate
        Target = $root
        ExpectedExit = 0
        Contains = @()
    },
    @{
        Name = 'asset-and-version-checks-pass'
        Setup = { param($dir) New-AssetRoot -Directory $dir }
        ExpectedExit = 0
        Contains = @()
    },
    @{
        Name = 'missing-referenced-image-is-reported'
        Setup = {
            param($dir)
            New-AssetRoot -Directory $dir
            Set-DocText -Path (Join-Path $dir $zhName) -Old 'docs/preview.png' -New 'docs/ghost.png'
            Invoke-Record -Directory $dir
        }
        ExpectedExit = 1
        Contains = @('README.md: the referenced image docs/ghost.png is missing')
    },
    @{
        Name = 'unreferenced-image-is-reported'
        Setup = {
            param($dir)
            New-AssetRoot -Directory $dir
            [System.IO.File]::WriteAllText((Join-Path (Join-Path $dir 'docs') 'orphan.png'), 'png')
        }
        ExpectedExit = 1
        Contains = @(
            'docs/orphan.png: the image is not referenced by README.md',
            'docs/orphan.png: the image is not referenced by README.en.md'
        )
    },
    @{
        Name = 'version-drift-in-readme-is-reported'
        Setup = {
            param($dir)
            New-AssetRoot -Directory $dir
            Set-DocText -Path (Join-Path $dir $zhName) -Old '**版本 0.3.0**' -New '**版本 0.2.9**'
            Invoke-Record -Directory $dir
        }
        ExpectedExit = 1
        Contains = @('README.md: the version 0.2.9 does not match VERSION.txt (0.3.0)')
    },
    @{
        Name = 'version-drift-in-english-readme-is-reported'
        Setup = {
            param($dir)
            New-AssetRoot -Directory $dir
            Set-DocText -Path (Join-Path $dir $enName) -Old '**Version 0.3.0**' -New '**Version 0.2.9**'
            Invoke-Record -Directory $dir
        }
        ExpectedExit = 1
        Contains = @('README.en.md: the version 0.2.9 does not match VERSION.txt (0.3.0)')
    },
    @{
        Name = 'version-drift-in-build-script-is-reported'
        Setup = {
            param($dir)
            New-AssetRoot -Directory $dir
            Set-DocText -Path (Join-Path $dir 'Build.ps1') -Old 'v0.3.0' -New 'v0.2.9'
        }
        ExpectedExit = 1
        Contains = @('Build.ps1: the version 0.2.9 does not match VERSION.txt (0.3.0)')
    },
    @{
        Name = 'version-drift-in-version-title-is-reported'
        Setup = {
            param($dir)
            New-AssetRoot -Directory $dir
            Set-DocText -Path (Join-Path $dir 'src/SettingsMenu.h') -Old '0.3.0' -New '0.2.9'
        }
        ExpectedExit = 1
        Contains = @('src/SettingsMenu.h: the version 0.2.9 does not match VERSION.txt (0.3.0)')
    },
    @{
        Name = 'missing-version-line-is-reported'
        Setup = {
            param($dir)
            New-AssetRoot -Directory $dir
            Set-DocText -Path (Join-Path $dir $enName) -Old "`n**Version 0.3.0** · see [CHANGELOG.md](CHANGELOG.md)" -New ''
            Invoke-Record -Directory $dir
        }
        ExpectedExit = 1
        Contains = @('README.en.md: the version line is missing')
    },
    @{
        Name = 'prebuilt-binary-directory-is-reported'
        Setup = {
            param($dir)
            New-AssetRoot -Directory $dir
            New-BinaryDirectory -Directory $dir
        }
        ExpectedExit = 1
        Contains = @('bin: the repository ships a prebuilt binary directory')
    },
    @{
        Name = 'recording-does-not-change-the-asset-checks'
        Setup = {
            param($dir)
            New-AssetRoot -Directory $dir
            New-BinaryDirectory -Directory $dir
            Set-DocText -Path (Join-Path $dir 'Build.ps1') -Old 'v0.3.0' -New 'v0.2.9'
            $null = & $injectedGate -Root $dir -Write
            if ($LASTEXITCODE -ne 0) { throw "recording failed with exit code $LASTEXITCODE" }
        }
        ExpectedExit = 1
        Contains = @(
            'bin: the repository ships a prebuilt binary directory',
            'Build.ps1: the version 0.2.9 does not match VERSION.txt (0.3.0)'
        )
    }
)

New-Item -ItemType Directory -Path $work -Force | Out-Null

$injectedGate = Join-Path $work 'Check-Docs.injected.ps1'
New-InjectedGate -Path $injectedGate -Entries @("@{ Zh = '$zhName'; En = '$enName' }")

function Test-Case {
    param([hashtable]$Case)

    $dir = Join-Path $work $Case.Name
    New-Item -ItemType Directory -Path $dir -Force | Out-Null
    $problems = New-Object System.Collections.Generic.List[string]
    $result = $null
    $gatePath = $injectedGate
    if ($Case.Gate) { $gatePath = [string]$Case.Gate }
    $target = $dir
    if ($Case.Target) { $target = [string]$Case.Target }

    try {
        & $Case.Setup $dir
        $result = Invoke-Gate -Directory $target -Gate $gatePath
        if ($result.ExitCode -ne $Case.ExpectedExit) {
            $problems.Add("exit code $($result.ExitCode), expected $($Case.ExpectedExit)")
        }
        foreach ($needle in $Case.Contains) {
            $hit = $false
            foreach ($line in $result.Output) {
                if ($line.Contains($needle)) { $hit = $true }
            }
            if (-not $hit) { $problems.Add("missing output containing '$needle'") }
        }
        if ($Case.Contains.Count -eq 0 -and $result.Output.Count -gt 0) {
            $problems.Add("expected no output, found $($result.Output.Count) line(s)")
        }
        if ($Case.ContainsKey('After')) {
            foreach ($problem in (& $Case.After $dir)) { $problems.Add($problem) }
        }
    }
    catch {
        $problems.Add("unhandled error: $($_.Exception.Message)")
    }

    if ($problems.Count -eq 0) {
        Write-Host "PASS $($Case.Name)"
        return $true
    }
    Write-Host "FAIL $($Case.Name)"
    foreach ($problem in $problems) { Write-Host "  $problem" }
    if ($null -ne $result) {
        foreach ($line in $result.Output) { Write-Host "  output: $line" }
    }
    return $false
}

$passed = 0
$failed = 0
$total = $cases.Count
try {
    foreach ($case in $cases) {
        if (Test-Case -Case $case) { $passed++ } else { $failed++ }
    }
}
finally {
    Remove-Item -LiteralPath $work -Recurse -Force -ErrorAction SilentlyContinue
}

Write-Host "Documentation gate harness: $passed passed, $failed failed, $total total"

if ($failed -gt 0) { exit 1 }
exit 0
