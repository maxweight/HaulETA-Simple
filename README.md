# HaulETA Simple

[简体中文](README.md) | [English](README.en.md)

**面向 Euro Truck Simulator 2 与 American Truck Simulator 的轻量遥测叠层插件。**

**版本 0.2.0** · 见 [CHANGELOG.md](CHANGELOG.md)

本仓库（`maxweight/HaulETA-Simple`）是 [Sosan992/HaulETA-Simple](https://github.com/Sosan992/HaulETA-Simple) 的独立分支，已作大幅定制，不跟随上游发布。

HaulETA Simple 在一个紧凑的主面板中显示当前限速与车辆所受的加速度。面板支持深色与浅色主题，并允许将 G-meter 分离为独立卡片，并提供六种语言。

![HaulETA Simple 预览](docs/preview.png)

![HaulETA Simple 的 G-meter 显示模式](docs/gmeter.png)

由左至右为 `Classic`、`Compact` 与 `Detailed` 三种显示模式；上行为深色主题，下行为浅色主题；`Detailed` 的纵向条上显示油门与制动踏板游标。

> 由 **LLM** 构建。插件的代码、设计、贴图流程与文档均与 LLM 协作完成。

---

## 功能

|                       |                                                                                                                      |
| --------------------- | -------------------------------------------------------------------------------------------------------------------- |
| **限速**              | 以限速标牌样式显示当前限速，单位可选 `km/h` 或 `mph`。                                                               |
| **G-meter**           | 显示车辆所受的加速度，囊括向心加速度和前后加速度，拥有多种视觉风格，单位可选 `g` 或 `m/s²`，可从主面板中分离，可隐藏 |
| **主题**              | *深色（碳纤维）*：碳纤维与拉丝金属。*浅色*：带柔和阴影的微点卡片，紫色点缀，G-meter 表面带紫色外框。                 |
| **语言**              | 英语（默认）、Magyar、Русский、Türkçe、Deutsch、Polski。                                                             |
| **识别 TM Real Walk** | 配合 TM Real Walk 插件时，在车外步行期间面板隐藏，回到车内坐下后恢复。                                               |
| **流畅轻量**          | 逐像素透明的抗锯齿绘制；动画仅在发生实际变化期间运行。                                                               |

## 运行要求

- Windows 10 或 11，64 位
- Euro Truck Simulator 2 或 American Truck Simulator（64 位）

## 安装

从 release 下载，或从源码构建 DLL。

将 DLL 复制到游戏的插件目录，如 `...\steamapps\common\Euro Truck Simulator 2\bin\win_x64\plugins\`，若 `plugins` 目录不存在，请自行创建。

### 源码构建

要求：安装 **Visual Studio** 并勾选 *使用 C++ 的桌面开发* 工作负载（CMake 与 Ninja 随附其中并自动解析）。SCS Telemetry SDK 头文件位于 `thirdparty\scs_sdk_include\`。

| 入口                | 作用                                                                                               |
| ------------------- | -------------------------------------------------------------------------------------------------- |
| `.\Build.ps1`       | 配置 preset `default` 并构建插件 DLL（`build\cmake\HaulETA.dll`）。                                |
| `.\Test.ps1`        | 校验随仓库附带的 doctest 校验和，运行源码门禁，并通过 CTest 执行 `build\cmake\HaulETA.tests.exe`。 |
| `\Render-Docs.ps1` | 构建 `build\cmake\Render-Docs.exe`，并重新生成 `docs\preview.png`、`docs\settings.png` 与 `docs\gmeter.png`。 |
| `.\Analyze.ps1`     | 对全部插件与测试翻译单元运行 MSVC `/analyze` 静态分析。                                            |

```powershell
.\Build.ps1
.\Test.ps1
```

所有编译器与链接器输出均置于 `build\cmake\`。`Build.ps1` 将 `assets\` 中的贴图编译为 DLL 资源；若贴图或面板尺寸发生变化，请先用下列命令重新生成：

```powershell
.\Prepare-Textures.ps1
```

## 使用

主面板在开始行驶时出现，在游戏暂停或最小化时隐藏。

| 热键         | 操作                                                                   |
| ------------ | ---------------------------------------------------------------------- |
| **Ctrl+F11** | 移动模式：面板显示强调色边框，可用鼠标拖动。再次按下即锁定并保存位置。 |
| **Ctrl+F12** | 打开或关闭设置菜单。                                                   |

### 设置菜单（Ctrl+F12）

由插件直接绘制的极简黄黑窗口。拖动标题栏移动；以 ×、**Done** 或 Esc 关闭。

![HaulETA Simple 设置](docs/settings.png)

- **窗口透明度**（Window transparency），适用于全部面板（0–80%）
- **背景**（Background）– 深色（碳纤维）或浅色
- **语言**（Language）– English、Magyar、Русский、Türkçe、Deutsch、Polski
- **单位**（Units）– Kilometres per hour · km/h，或 Miles per hour · mph
- **加速度单位**（Acceleration units）– `g` 或 `m/s²`
- **显示**（Show）– 显示或隐藏 G-meter
- **G-meter 显示**（G-meter display）– `Classic`、`Compact` 或 `Detailed`
- **分离元素**（Separate elements）– 将 G-meter 作为独立元素
- **预览**（Preview）– 按所选主题、单位与显示模式实时预览主面板与 G-meter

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

由于写在值所在行尾的注释会成为值的一部分，注释应单独占一行。

## 工作原理

HaulETA Simple 是官方 **SCS Telemetry SDK** 的原生插件。插件仅读取遥测数据，从不修改卡车或游戏状态。

| 遥测通道 / 事件                                                                     | 用途                                                                                                      |
| ----------------------------------------------------------------------------------- | --------------------------------------------------------------------------------------------------------- |
| `truck.navigation.speed.limit`                                                      | 限速标牌                                                                                                  |
| `truck.local.velocity.linear`、`truck.world.placement`、`frame_start` / `frame_end` | G-meter（按 `VehicleBodyVelocity`、朝向与物理时间戳计算 `VehicleBodyAcceleration`，以计入转弯向心加速度） |

面板以分层窗口的形式渲染，经 GDI 绘入 32 位位图（抗锯齿的有符号距离图形，并通过 `UpdateLayeredWindow` 实现逐像素 alpha）。

## 致谢与许可

- **以 LLM 构建**
- **SCS Telemetry SDK** © SCS Software – 见 `thirdparty\scs_sdk_include\SCS-SDK-LICENSE.txt`
- **贴图** – 来自 [ambientCG](https://ambientcg.com) 的免费 CC0 素材：Fabric004（碳纤维编织）与 Metal009（拉丝金属）
- **字体** – Bahnschrift / Segoe UI，随 Windows 安装，未随包附带

Euro Truck Simulator 2 与 American Truck Simulator 是 SCS Software 的商标。本项目为非官方爱好者项目，与 SCS Software 无隶属关系，亦未获其认可。

## 翻译

英语、俄语、土耳其语、德语与波兰语译文由 LLM 完成。欢迎母语者通过 issue 或拉取请求指正。
