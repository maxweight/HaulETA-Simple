[CmdletBinding()]
param()

$ErrorActionPreference = 'Stop'

$root = Split-Path -Parent (Split-Path -Parent $MyInvocation.MyCommand.Path)
$gate = Join-Path $root 'Check-CppRules.ps1'
$comments = Join-Path $root 'Check-Comments.ps1'
$work = Join-Path ([System.IO.Path]::GetTempPath()) ('CppRulesTests-' + [guid]::NewGuid().ToString('N'))

function New-Fixture {
    param([string]$Name, [string[]]$Lines)
    $file = Join-Path $work ($Name + '.cpp')
    [System.IO.File]::WriteAllText($file, (($Lines -join "`r`n") + "`r`n"))
    return $file
}

function Invoke-Gate {
    param([string]$File)
    $collected = New-Object System.Collections.Generic.List[string]
    $raw = & $gate $File
    foreach ($item in $raw) { $collected.Add([string]$item) }
    return [pscustomobject]@{ ExitCode = $LASTEXITCODE; Findings = $collected }
}

function Invoke-CommentCheck {
    param([string]$File)
    $collected = New-Object System.Collections.Generic.List[string]
    $raw = & $comments $File
    foreach ($item in $raw) { $collected.Add([string]$item) }
    return [pscustomobject]@{ ExitCode = $LASTEXITCODE; Findings = $collected }
}

function Test-CommentCase {
    param([string]$Name, [string[]]$Lines, [int]$ExpectedExit, [int]$ExpectedLine, [string]$ExpectedText)

    $file = New-Fixture -Name $Name -Lines $Lines
    $result = Invoke-CommentCheck -File $file
    $problems = New-Object System.Collections.Generic.List[string]

    if ($result.ExitCode -ne $ExpectedExit) {
        $problems.Add("exit code $($result.ExitCode), expected $ExpectedExit")
    }
    $pattern = ':' + $ExpectedLine + ': ' + [regex]::Escape($ExpectedText)
    $hit = $false
    foreach ($line in $result.Findings) {
        if ($line -match $pattern) { $hit = $true }
    }
    if (-not $hit) {
        $problems.Add("missing '$ExpectedText' on line $ExpectedLine")
    }

    if ($problems.Count -eq 0) {
        Write-Host "PASS $Name"
        return $true
    }
    Write-Host "FAIL $Name"
    foreach ($problem in $problems) { Write-Host "  $problem" }
    foreach ($line in $result.Findings) { Write-Host "  finding: $line" }
    return $false
}

function Test-Case {
    param([string]$Name, [string[]]$Lines, [int]$ExpectedExit, [object[]]$Expected)

    $file = New-Fixture -Name $Name -Lines $Lines
    $result = Invoke-Gate -File $file
    $problems = New-Object System.Collections.Generic.List[string]

    if ($result.ExitCode -ne $ExpectedExit) {
        $problems.Add("exit code $($result.ExitCode), expected $ExpectedExit")
    }
    foreach ($item in $Expected) {
        $pattern = ':' + $item.Line + ': ' + [regex]::Escape($item.Text)
        $hit = $false
        foreach ($line in $result.Findings) {
            if ($line -match $pattern) { $hit = $true }
        }
        if (-not $hit) {
            $problems.Add("missing '$($item.Text)' on line $($item.Line)")
        }
    }
    if ($result.Findings.Count -ne $Expected.Count) {
        $problems.Add("reported $($result.Findings.Count) findings, expected $($Expected.Count)")
    }

    if ($problems.Count -eq 0) {
        Write-Host "PASS $Name"
        return $true
    }
    Write-Host "FAIL $Name"
    foreach ($problem in $problems) { Write-Host "  $problem" }
    foreach ($line in $result.Findings) { Write-Host "  finding: $line" }
    return $false
}

$cases = @(
    @{
        Name = 'heap-allocation'
        Lines = @(
            'void UseNew() {',
            '    int* p = new int;',
            '    (void)p;',
            '}'
        )
        ExpectedExit = 1
        Expected = @(@{ Line = 2; Text = 'new is not allowed; use automatic storage' })
    },
    @{
        Name = 'heap-release'
        Lines = @(
            'void UseDelete() {',
            '    int* p = nullptr;',
            '    delete p;',
            '}'
        )
        ExpectedExit = 1
        Expected = @(@{ Line = 3; Text = 'delete is not allowed; only = delete is permitted' })
    },
    @{
        Name = 'c-allocation-malloc'
        Lines = @(
            'void UseMalloc() {',
            '    void* p = malloc(4);',
            '    (void)p;',
            '}'
        )
        ExpectedExit = 1
        Expected = @(@{ Line = 2; Text = 'malloc is not allowed; use automatic storage' })
    },
    @{
        Name = 'c-allocation-calloc'
        Lines = @(
            'void UseCalloc() {',
            '    void* p = calloc(1, 4);',
            '    (void)p;',
            '}'
        )
        ExpectedExit = 1
        Expected = @(@{ Line = 2; Text = 'calloc is not allowed; use automatic storage' })
    },
    @{
        Name = 'c-allocation-realloc'
        Lines = @(
            'void UseRealloc() {',
            '    void* q = nullptr;',
            '    void* p = realloc(q, 4);',
            '    (void)p;',
            '}'
        )
        ExpectedExit = 1
        Expected = @(@{ Line = 3; Text = 'realloc is not allowed; use automatic storage' })
    },
    @{
        Name = 'c-allocation-free'
        Lines = @(
            'void UseFree() {',
            '    void* p = nullptr;',
            '    free(p);',
            '}'
        )
        ExpectedExit = 1
        Expected = @(@{ Line = 3; Text = 'free is not allowed; use automatic storage' })
    },
    @{
        Name = 'control-flow-goto'
        Lines = @(
            'void UseGoto() {',
            'done:',
            '    goto done;',
            '}'
        )
        ExpectedExit = 1
        Expected = @(@{ Line = 3; Text = 'goto is not allowed' })
    },
    @{
        Name = 'symbol-import'
        Lines = @(
            'using namespace std;'
        )
        ExpectedExit = 1
        Expected = @(@{ Line = 1; Text = 'using namespace is not allowed' })
    },
    @{
        Name = 'exceptions-try-catch'
        Lines = @(
            'void UseTry() {',
            '    try { } catch (...) { }',
            '}'
        )
        ExpectedExit = 1
        Expected = @(
            @{ Line = 2; Text = 'try is not allowed; use std::optional or bool' },
            @{ Line = 2; Text = 'catch is not allowed; use std::optional or bool' }
        )
    },
    @{
        Name = 'exceptions-throw'
        Lines = @(
            'void UseThrow() {',
            '    throw 1;',
            '}'
        )
        ExpectedExit = 1
        Expected = @(@{ Line = 2; Text = 'throw is not allowed; use std::optional or bool' })
    },
    @{
        Name = 'rtti-dynamic-cast'
        Lines = @(
            'void UseDynamicCast(void* p) {',
            '    dynamic_cast<int*>(p);',
            '}'
        )
        ExpectedExit = 1
        Expected = @(@{ Line = 2; Text = 'dynamic_cast is not allowed' })
    },
    @{
        Name = 'rtti-typeid'
        Lines = @(
            'void UseTypeId(int x) {',
            '    typeid(x);',
            '}'
        )
        ExpectedExit = 1
        Expected = @(@{ Line = 2; Text = 'typeid is not allowed' })
    },
    @{
        Name = 'preprocessor-macro'
        Lines = @(
            '#define HELPER(x) x',
            '',
            'void UseHelper() { }'
        )
        ExpectedExit = 1
        Expected = @(@{ Line = 1; Text = 'non-whitelisted preprocessor directive: #define HELPER(x) x' })
    },
    @{
        Name = 'type-punning'
        Lines = @(
            'void DomainFunction(void* p) {',
            '    int value = 0;',
            '    int x = reinterpret_cast<int>(p);',
            '    (void)value;',
            '    (void)x;',
            '}'
        )
        ExpectedExit = 1
        Expected = @(@{ Line = 3; Text = 'reinterpret_cast is only allowed inside the Win32/SCS boundary functions' })
    },
    @{
        Name = 'digit-separator-banned-construct'
        Lines = @(
            'void UseSeparatorLiteral() {',
            '    int amount = 1''000; int* p = new int;',
            '    (void)amount;',
            '    (void)p;',
            '}'
        )
        ExpectedExit = 1
        Expected = @(@{ Line = 2; Text = 'new is not allowed; use automatic storage' })
    },
    @{
        Name = 'allowed-digit-separator-comment'
        Lines = @(
            'void UseSeparatorComment() {',
            '    int count = 1''000; // new delete malloc free goto throw using namespace',
            '    (void)count;',
            '}'
        )
        ExpectedExit = 0
        Expected = @()
    },
    @{
        Name = 'allowed-string-literal'
        Lines = @(
            'void UseLiteralText() {',
            '    const char* s = "new delete malloc calloc realloc free goto try catch throw dynamic_cast typeid reinterpret_cast using namespace";',
            '    (void)s;',
            '}'
        )
        ExpectedExit = 0
        Expected = @()
    },
    @{
        Name = 'allowed-comments'
        Lines = @(
            'void UseCommentText() {',
            '    // new delete malloc free goto try catch throw dynamic_cast typeid',
            '    /* new delete malloc realloc free',
            '       catch throw using namespace',
            '       #define HELPER(x) x */',
            '    int value = 0;',
            '    (void)value;',
            '}'
        )
        ExpectedExit = 0
        Expected = @()
    },
    @{
        Name = 'allowed-raw-string'
        Lines = @(
            'void UseRawText() {',
            '    const char* r = R"x(new delete throw using namespace #define HELPER(x) x)x";',
            '    (void)r;',
            '}'
        )
        ExpectedExit = 0
        Expected = @()
    },
    @{
        Name = 'allowed-delete-specifier'
        Lines = @(
            'class Widget {',
            'public:',
            '    Widget();',
            '    ~Widget();',
            '    Widget(const Widget&) = delete;',
            '    Widget& operator=(const Widget&) = delete;',
            '    Widget(Widget&&) = delete;',
            '    Widget& operator=(Widget&&) = delete;',
            '};'
        )
        ExpectedExit = 0
        Expected = @()
    },
    @{
        Name = 'allowed-macro-whitelist'
        Lines = @(
            '#define WIN32_LEAN_AND_MEAN',
            '#define NOMINMAX',
            '#define scs_telemetry_init scs_telemetry_init_sdk_declaration',
            '#define scs_telemetry_shutdown scs_telemetry_shutdown_sdk_declaration',
            '#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN',
            '#undef scs_telemetry_init',
            '#undef scs_telemetry_shutdown',
            '',
            'void UseNothing() { }'
        )
        ExpectedExit = 0
        Expected = @()
    },
    @{
        Name = 'allowed-boundary-cast'
        Lines = @(
            'LPARAM FindGameWindow(void* value) {',
            '    return reinterpret_cast<LPARAM>(value);',
            '}'
        )
        ExpectedExit = 0
        Expected = @()
    },
    @{
        Name = 'allowed-indented-boundary-cast'
        Lines = @(
            'namespace Surface {',
            '    LPARAM FindGameWindow(void* value) {',
            '        return reinterpret_cast<LPARAM>(value);',
            '    }',
            '}'
        )
        ExpectedExit = 0
        Expected = @()
    },
    @{
        Name = 'indented-domain-cast'
        Lines = @(
            '    void DomainFunction(void* p) {',
            '        int x = reinterpret_cast<int>(p);',
            '        (void)x;',
            '    }'
        )
        ExpectedExit = 1
        Expected = @(@{ Line = 2; Text = 'reinterpret_cast is only allowed inside the Win32/SCS boundary functions' })
    },
    @{
        Name = 'allowed-static-cast'
        Lines = @(
            'void UseStaticCast(void* p) {',
            '    static_cast<int*>(p);',
            '}'
        )
        ExpectedExit = 0
        Expected = @()
    },
    @{
        Name = 'allowed-include-directive'
        Lines = @(
            '#include <new>',
            '#include <memory>',
            '',
            'void UseNothing() { }'
        )
        ExpectedExit = 0
        Expected = @()
    },
    @{
        Name = 'allowed-pragma-directive'
        Lines = @(
            '#pragma comment(lib, "dwmapi.lib")',
            '#pragma warning(disable : 4996)',
            '',
            'void UseNothing() { }'
        )
        ExpectedExit = 0
        Expected = @()
    }
)

$commentCases = @(
    @{
        Name = 'comment-after-digit-separator'
        Lines = @(
            'void UseSeparatorComment() {',
            '    int count = 1''000; // keep the running count',
            '    (void)count;',
            '}'
        )
        ExpectedExit = 1
        ExpectedLine = 2
        ExpectedText = '// keep the running count'
    }
)

New-Item -ItemType Directory -Path $work -Force | Out-Null

$passed = 0
$failed = 0
$total = $cases.Count + $commentCases.Count
try {
    foreach ($case in $cases) {
        $ok = Test-Case -Name $case.Name -Lines $case.Lines -ExpectedExit $case.ExpectedExit -Expected $case.Expected
        if ($ok) { $passed++ } else { $failed++ }
    }
    foreach ($case in $commentCases) {
        $ok = Test-CommentCase -Name $case.Name -Lines $case.Lines -ExpectedExit $case.ExpectedExit -ExpectedLine $case.ExpectedLine -ExpectedText $case.ExpectedText
        if ($ok) { $passed++ } else { $failed++ }
    }
}
finally {
    Remove-Item -LiteralPath $work -Recurse -Force -ErrorAction SilentlyContinue
}

Write-Host "C++ rule gate harness: $passed passed, $failed failed, $total total"

if ($failed -gt 0) { exit 1 }
exit 0
