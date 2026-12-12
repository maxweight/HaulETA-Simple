# HaulETA Simple

[简体中文](README.md) | [English](README.en.md)

**面向 Euro Truck Simulator 2 与 American Truck Simulator 的轻量遥测叠层插件。**

**版本 0.2.0** · 见 [CHANGELOG.md](CHANGELOG.md)

本仓库（`maxweight/HaulETA-Simple`）是 [Sosan992/HaulETA-Simple](https://github.com/Sosan992/HaulETA-Simple) 的独立分支，已作大幅定制，不跟随上游发布。

HaulETA Simple 在一个紧凑的主面板中显示当前限速与作用在驾驶室上的 G 力。面板支持深色与浅色主题，允许将 G-meter 分离为独立卡片，并提供六种语言。

![HaulETA Simple 预览](docs/preview.png)

> 以 **LLM** 构建——插件的代码、设计、贴图流程与文档均与 LLM 协作完成。

---

## 功能

| | |
|---|---|
| **限速** | 以路牌样式的限速标牌显示来自 GPS 的当前限速。 |
| **G-meter** | 显示按 `VehicleBodyVelocity`、朝向与物理时间戳（含转弯向心加速度）计算出的驾驶室横向与纵向受力，可选 `Classic`（表盘）、`Compact` 或 `Detailed`（双向条）模式，单位为 `g` 或 `m/s²`。 |
| **主题** | *深色（碳纤维）*：碳纤维与拉丝金属。*浅色*：带柔和阴影的微点卡片，紫色点缀，G-meter 表面带紫色外框。 |
| **独立 G-meter** | 将 G-meter 作为独立卡片显示在屏幕任意位置；主面板收缩为限速栏。 |
| **显示 / 隐藏** | 显示或隐藏 G-meter；主面板自动适配。 |
| **单位** | 限速以 `km/h` 或 `mph` 显示；加速度以 `g` 或 `m/s²` 显示。 |
| **语言** | 英语（默认）、Magyar、Русский、Türkçe、Deutsch、Polski。 |
| **识别 TM Real Walk** | 配合 TM Real Walk 插件时，在车外步行期间面板隐藏，回到车内坐下后恢复。 |
| **流畅轻量** | 逐像素透明的抗锯齿绘制；动画仅在发生实际变化期间运行。 |

## 运行要求

- Windows 10 或 11，64 位
- Euro Truck Simulator 2 或 American Truck Simulator（64 位）

## 安装

1. 从本仓库下载 [`bin/HaulETA.dll`](bin/HaulETA.dll)（或按下文说明从源码构建）
2. 将 DLL 复制到游戏的插件目录，如：
   ```text
   ...\steamapps\common\Euro Truck Simulator 2\bin\win_x64\plugins\
   ```
   若 `plugins` 目录不存在，请自行创建。ATS 请使用 `American Truck Simulator\bin\win_x64\plugins\`。
3. 启动游戏。安装 SDK 插件后，以 OK 确认启动时的 SDK 提示

> 仅需这一个 DLL：全部贴图均以资源形式内嵌。`plugins` 目录中只保留一个 HaulETA DLL。

## 使用

主面板在开始行驶时出现，在游戏暂停或最小化时隐藏。

| 热键 | 操作 |
|---|---|
| **Ctrl+F11** | 移动模式：面板显示强调色边框，可用鼠标拖动。再次按下即锁定并保存位置。 |
| **Ctrl+F12** | 打开或关闭设置窗口。 |

### 设置窗口（Ctrl+F12）

由插件直接绘制的极简黄黑窗口。拖动标题栏移动；以 ×、**Done** 或 Esc 关闭。

![HaulETA Simple 设置](docs/settings.png)

- **窗口透明度**，适用于全部面板（0–80%）
- **背景** – 深色（碳纤维）或浅色
- **语言** – English、Magyar、Русский、Türkçe、Deutsch、Polski
- **单位** – Kilometres per hour · km/h，或 Miles per hour · mph
- **加速度单位** – `g` 或 `m/s²`
- **显示** – 显示或隐藏 G-meter
- **G-meter 显示** – `Classic`、`Compact` 或 `Detailed`
- **分离元素** – 将 G-meter 作为独立元素
- **预览** – 按所选主题、单位与显示模式实时预览主面板与 G-meter

全部面板均被限制在游戏窗口之内。设置保存在 `%LOCALAPPDATA%\HaulETA-Simple\settings.ini`：

```ini
; 主面板位置（以 Ctrl+F11 设置）
[simple]
x=1881
y=1333
saved=1
; 透明度，百分比，0-80
[transparency]
slider=4
; 主题：0 = 深色，1 = 浅色 / 语言：en、hu、ru、tr、de、pl / 单位：kmh 或 mph / 加速度单位：g 或 ms2
[appearance]
theme=0
language=en
units=kmh
acceleration_units=g
; separate：1 = 作为独立元素显示 / show：0 = 隐藏 / gmeter_display：classic、compact 或 detailed
[layout]
gmeter_separate=0
show_gmeter=1
gmeter_display=classic
```

注释应单独占一行——写在值所在行尾的注释会成为值的一部分。

## 工作原理

HaulETA Simple 是官方 **SCS Telemetry SDK** 的原生插件。插件仅读取遥测数据，从不修改卡车或游戏状态。

| 遥测通道 / 事件 | 用途 |
|---|---|
| `truck.navigation.speed.limit` | 限速标牌 |
| `truck.local.velocity.linear`、`truck.world.placement`、`frame_start` / `frame_end` | G-meter（按 `VehicleBodyVelocity`、朝向与物理时间戳计算 `VehicleBodyAcceleration`，以计入转弯向心加速度） |

面板以分层窗口的形式渲染，经 GDI 绘入 32 位位图（抗锯齿的有符号距离图形，并通过 `UpdateLayeredWindow` 实现逐像素 alpha）。

## 从源码构建

要求：安装 **Visual Studio** 并勾选 *使用 C++ 的桌面开发* 工作负载（CMake 与 Ninja 随附其中并自动解析）。SCS Telemetry SDK 头文件位于 `thirdparty\scs_sdk_include\`。

| 入口 | 作用 |
| --- | --- |
| `.\Build.ps1` | 配置 preset `default` 并构建插件 DLL（`build\cmake\HaulETA.dll`）。 |
| `.\Test.ps1` | 校验随仓库附带的 doctest 校验和，运行源码门禁，并通过 CTest 执行 `build\cmake\HaulETA.tests.exe`。 |
| `.\Render-Docs.ps1` | 构建 `build\cmake\Render-Docs.exe`，并重新生成 `docs\preview.png` 与 `docs\settings.png`。 |
| `.\Analyze.ps1` | 对全部插件与测试翻译单元运行 MSVC `/analyze` 静态分析。 |

```powershell
.\Build.ps1
.\Test.ps1
```

所有编译器与链接器输出均置于 `build\cmake\`。`Build.ps1` 将 `assets\` 中的贴图编译为 DLL 资源；若贴图或面板尺寸发生变化，请先用下列命令重新生成：

```powershell
.\Prepare-Textures.ps1
```

### 静态分析

静态分析与 `Build.ps1`、`Test.ps1`、`Render-Docs.ps1` 解耦，以保持本地迭代的速度。提交改动前应显式运行：

```powershell
.\Analyze.ps1
```

### 严格的编译器配置

全部目标均以 `/W4 /WX /permissive- /sdl /GR- /EHsc` 针对静态 C 运行时编译，并通过 `/external:W0` 与 `/external:I` 隔离 Windows SDK、STL 与随仓库附带的头文件。全部编译器标志、分析器标志、规则集路径与目标依赖均集中于 `CMakePresets.json`，并由 `CMakeLists.txt` 强制执行。

静态分析以 `rulesets\HaulETA.ruleset` 追加 `/analyze /analyze:plugin EspXEngine.dll /analyze:external-`，适用于插件与渲染器源码（单元测试使用 `rulesets\HaulETA.tests.ruleset`）。两个规则集均包含 `NativeRecommendedRules` 与 `CppCoreCheckRules`。

十三条 Core Check 规则被排除，原因在于其建议的修法在此处结构上不可用：

| 被排除的规则 | 类别 | 原因 |
| --- | --- | --- |
| `C26429`、`C26430`、`C26446`、`C26459`、`C26472`、`C26481`、`C26482`、`C26485`、`C26490`、`C26491` | GSL 惯用法 | 未随仓库附带 Guidelines Support Library；Win32/SCS 边界确立上述契约，被禁止的强制转换由词法检查执行。 |
| `C26440`、`C26447`、`C26455` | `noexcept` 采用 | 可标记为 `noexcept` 的函数与既有 `noexcept` 函数之间存在冲突，后者所调用的 STL 分配可能抛出异常。 |

因 doctest 的 `TEST_CASE` 宏展开，测试规则集额外排除 `C26426`（全局初始化器）。原生的缓冲区溢出与空指针检查（`C6001`、`C6385`、`C6386`）保持启用。

### 受限的 C++ 源码规则

`Check-CppRules.ps1` 是词法门禁，扫描项目 C++ 源码时会剥离注释与字面量，因此注释、字符串字面量与原始字符串字面量中的关键字永不匹配。该门禁拒绝 `new`、`delete`（`= delete` 除外）、`malloc`、`calloc`、`realloc`、`free`、`goto`、`using namespace`、`try`、`catch`、`throw`、`dynamic_cast` 与 `typeid`；仅允许七条预处理指令（`WIN32_LEAN_AND_MEAN`、`NOMINMAX`、两处 SCS 遥测声明改写及其 `#undef` 行，以及 `DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN`），并将 `reinterpret_cast` 限制在 Win32/SCS 边界函数 `FontInstalled`、`FindGameWindowCallback` 与 `FindGameWindow`，三者列于门禁内的 `$castAllowList`。发现项以 `<path>:<line>: <message>` 形式打印并以 1 退出。`Gate.Comments` 与 `Gate.CppRules` 两个 CMake 目标运行这两个检查器，且每个编译目标均依赖两者，因此一旦出现发现项，即在写出目标文件之前中止构建；`Test.ps1` 亦运行 `tests\CppRules.Tests.ps1`。两个检查器均递归遍历仓库，并跳过 `thirdparty\` 与 `build\`。

### 仓库布局

| 路径 | 内容 |
| --- | --- |
| `HaulETA.cpp` | SCS 遥测入口点与 Win32 叠层宿主 |
| `src\` | 插件模块 |
| `HaulETA.rc` | 贴图资源 |
| `CMakeLists.txt` | CMake 目标、分析目标与源码门禁依赖 |
| `CMakePresets.json` | 配置、构建与测试 preset，集中存放编译器与分析器标志 |
| `Enter-DevShell.ps1` | Visual Studio DevShell 初始化与共享构建辅助 |
| `Build.ps1` | 构建插件 DLL |
| `Test.ps1` | 构建插件，并通过 CTest 运行 doctest 套件 |
| `Render-Docs.ps1` | 构建渲染器，并重新生成文档截图 |
| `Analyze.ps1` | 对插件与测试目标运行静态分析 |
| `Check-Comments.ps1` | 项目 `.cpp`、`.h`、`.rc` 与 `.ps1` 文件的注释门禁 |
| `Check-CppRules.ps1` | 词法 C++ 规则门禁与宏白名单 |
| `Scan-CppSource.ps1` | 共享的注释与字面量扫描辅助 |
| `Prepare-Textures.ps1` | 从 `textures_src\` 重新生成贴图位图 |
| `tests\` | 按插件模块拆分的 doctest 套件、共享测试夹具与 `CppRules.Tests.ps1` |
| `tools\` | 离屏截图渲染器（`Render-Docs.cpp`） |
| `bin\` | 随仓库分发的已构建插件 DLL |
| `assets\` | 预生成尺寸的贴图位图 |
| `textures_src\` | 源贴图映射 |
| `thirdparty\` | 随仓库附带的依赖（SCS Telemetry SDK 头文件与 doctest） |
| `rulesets\` | MSVC 静态分析规则集 |
| `docs\` | 文档图片、ADR（`adr\`）与 agent 笔记（`agents\`） |

## 致谢与许可

- **以 LLM 构建**
- **SCS Telemetry SDK** © SCS Software – 见 `thirdparty\scs_sdk_include\SCS-SDK-LICENSE.txt`
- **贴图** – 来自 [ambientCG](https://ambientcg.com) 的免费 CC0 素材：Fabric004（碳纤维编织）与 Metal009（拉丝金属）
- **字体** – Bahnschrift / Segoe UI，随 Windows 安装，未随包附带

Euro Truck Simulator 2 与 American Truck Simulator 是 SCS Software 的商标。本项目为非官方爱好者项目，与 SCS Software 无隶属关系，亦未获其认可。

## 翻译

英语、俄语、土耳其语、德语与波兰语译文由 LLM 完成。欢迎母语者通过 issue 或拉取请求指正。
