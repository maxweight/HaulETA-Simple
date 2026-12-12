# C++17 编码标准

## 编译器与静态分析基线

项目的全部 C++ 目标（`HaulETA.cpp`、`src\` 模块、`tests\` 翻译单元与 `tools\Render-Docs.cpp`）均针对静态 C 运行时编译，参数为：

- `/std:c++17 /W4 /WX /permissive- /sdl /GR- /EHsc`
- `/external:W0`，并以 `/external:I` 隔离 `thirdparty\`

静态分析目标（`Analyze.Plugin` 与 `Analyze.Tests`）另行采用：

- `/analyze /analyze:plugin EspXEngine.dll /analyze:external-`
- `/analyze:ruleset` 指向规则集：非测试翻译单元用 `rulesets\HaulETA.ruleset`，测试翻译单元用 `rulesets\HaulETA.tests.ruleset`

全部编译器与分析器警告均按错误处理。RTTI 已禁用（`/GR-`）。编译器标志、分析器标志与规则集路径集中于 `CMakePresets.json`。

## 语言子集规则

| 禁止的构造 | 应改用 |
|---|---|
| `new`、`delete`（`= delete` 除外）、`malloc`、`calloc`、`realloc`、`free` | 自动存储期、`std::vector`、`std::string`、`std::optional` |
| `goto` | 循环、提前返回、`break`、`continue` |
| `using namespace` | 显式限定命名空间，或单符号 `using` 声明 |
| `try`、`catch`、`throw` | `std::optional`、`bool`，或显式的状态码与错误码返回 |
| `dynamic_cast`、`typeid` | `static_cast`、带标签的联合，或静态分派 |
| 边界允许清单之外的 `reinterpret_cast` | `static_cast` 或具类型的接口 |
| 白名单之外的 `#define`、`#undef` | `constexpr`、`inline` 函数、模板 |
| 源码注释（`//`、`/* ... */`） | 自解释的标识符与类型 |

词法扫描器忽略字符串字面量与原始字符串字面量中的关键词。

## 预处理器白名单

项目 C++ 源码中仅允许下列七条经空白规范化的指令：

```text
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#define scs_telemetry_init scs_telemetry_init_sdk_declaration
#define scs_telemetry_shutdown scs_telemetry_shutdown_sdk_declaration
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#undef scs_telemetry_init
#undef scs_telemetry_shutdown
```

任何新增的不可避免指令均应加入 `Check-CppRules.ps1` 中的 `$macroWhitelist`。

## Win32/SCS 边界允许清单

`reinterpret_cast` 仅允许出现在 `Check-CppRules.ps1` 中 `$castAllowList` 所列的函数内，用于 Win32 `LPARAM` 指针编组：

- `FontInstalled`
- `FindGameWindowCallback`
- `FindGameWindow`

## 执行与验证

- `thirdparty\` 不受注释与词法门禁约束；`build\` 作为生成产物排除在外。
- `Check-Comments.ps1` 与 `Check-CppRules.ps1` 打印 `<path>:<line>: <finding>`，出现任一违规时以 `1` 退出。
- `Check-Docs.ps1` 校验配对文档的一致性记录，输出 `<path>: <message>`，通过时不输出任何内容，出现任一不一致时以 `1` 退出。
- 改动配对文档任一侧后，应以 `.\Check-Docs.ps1 -Write` 重新记录；未重记录的改动会被该门禁与 CI 拒绝。
- `Gate.Comments` 与 `Gate.CppRules` 两个 CMake 目标在任何编译目标构建之前运行这两个门禁，出现违规即中止。
- `Test.ps1` 额外执行 `tests\CppRules.Tests.ps1`。
- `Test.ps1` 额外执行 `tests\Docs.Tests.ps1`。
- 静态分析经 `Analyze.ps1` 单独运行，非测试单元用 `rulesets\HaulETA.ruleset`，测试用 `rulesets\HaulETA.tests.ruleset`。因 `Build.ps1`、`Test.ps1` 与 `Render-Docs.ps1` 均不运行分析器，贡献者交接改动前应执行 `Analyze.ps1`。

<!-- BCP 14 一致性条款 -->
本文档中的关键词 "MUST"、"MUST NOT"、"REQUIRED"、"SHALL"、"SHALL NOT"、"SHOULD"、"SHOULD NOT"、"RECOMMENDED"、"NOT RECOMMENDED"、"MAY" 与 "OPTIONAL"，仅当以全大写形式出现时，应按 BCP 14 [RFC2119] [RFC8174] 所述解释。

## 模块接缝与测试质量规则

### 1. 模块接缝与可见性
- 仅被一个实现文件调用的辅助类型、子状态机与内部函数，应保留为该实现的私有内容，不得在公开头文件中暴露。
- 公开头文件不得仅为测试夹具而导出内部常量、布局几何、命中测试边界或底层原语；测试应与生产调用方跨越同一公开接缝。

### 2. 行为断言与实现解耦
- 测试应断言可观察的行为与不变量（状态迁移、方向、符号、单调性、收敛性或相对比例）。
- 测试不得重复内部公式、硬编码内部魔法数或私有坐标，亦不得将断言耦合到内部注册顺序或日志行下标。

### 3. 断言有效性与可证伪的夹具
- 断言不得以被测函数同时计算期望值与实际值（如 `f(x) == f(y)`），不得断言编译期常量恒等式，不宜以裸 `!=` 检查代替对结果状态或属性的断言。
- 必需的前置条件（如期望的通道注册）缺失，或设置写入失败时，测试替身与夹具应立即失败，不得静默跳过而使负路径断言空过。

### 4. 测试去重
- 每个行为契约宜有一个代表性测试用例；测试不得通过变换无关输入或削弱前置条件来重复等价场景。
