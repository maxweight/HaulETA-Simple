# HaulETA Simple

## 语言

**Telemetry**：
插件面向实时驾驶读数的唯一入口。订阅游戏通道，并将其发布为一份快照。
_避免使用_：数据层、遥测流。

**TelemetrySnapshot**：
某一时刻取到的一组一致的驾驶读数，囊括驾驶活动、生效的踏板输入与 SI 读数。其中游戏未上报的数值读数缺失，而非为零。
_避免使用_：遥测帧、采样、载荷。

**VehicleBodyVelocity**：
车辆在车身坐标系下的速度，单位 m/s。
_避免使用_：车身速度、卡车速度、速度。

**VehicleBodyAcceleration**：
车辆在车身坐标系下的加速度，单位 m/s²，计入 `truck.local.acceleration.linear` 未包含的向心项。
_避免使用_：g 力、加速度值、派生值、加速度通道。

**MotionFrame**：
一个物理帧的读数，囊括 `VehicleBodyVelocity`、以 SDK 单位范围内的欧拉角表示的朝向，以及该帧的物理时间戳。其中游戏未上报的读数缺失，而非为零。
_避免使用_：采样、数据包。

**Physics timestamp**：
以微秒时间戳表示的游戏物理时钟，即 `scs_telemetry_frame_start_t::paused_simulation_time`，随每个 `MotionFrame` 携带；仿真暂停期间停止推进。
_避免使用_：物理时间、仿真时间、渲染时间、挂钟时间。

**Main panel**：
插件的主面板，携带限速；除非 G-meter 被分离或隐藏，否则亦携带 G-meter。
_避免使用_：仪表盘、HUD、控件。

**Speed column**：
`Main panel` 的左侧部分，携带限速标牌及其单位。
_避免使用_：速度区域、左面板、速度控件。

**G-meter column**：
`Main panel` 中紧邻 `Speed column` 的部分，携带 G-meter；G-meter 被分离时，定义见术语 `G-meter card`。
_避免使用_：G-meter 区域、右面板、表盘列。

**G-meter card**：
G-meter 与 `Main panel` 分离时携带该表的独立叠层。
_避免使用_：控件、弹窗、侧面板。

**Panel layer**：
面板合成所用四个视觉层之一：`background` 为主题编织或微点底纹，`base` 为限速标牌、G-meter 表盘与单位标签，`dynamic` 为指针、拖尾、读数与踏板游标，`surface` 为面板遮罩、阴影与边缘。
_避免使用_：绘制遍、缓存层级、脏集。

**Panel region**：
合成器绘制面板的一个位置，囊括限速标牌、G-meter 表盘、单位标签、各显示模式的标题、读数与峰值，以及两条读数带及其分隔线。以布局值命名，以面板坐标表达，并由绘制代码与测试按名寻址。
_避免使用_：区域、地带、命中框、布局常量。

**Settings menu**：
以 Ctrl+F12 打开的窗口，玩家在此设置透明度、语言、单位与 G-meter 控制项。
_避免使用_：选项对话框、首选项、配置窗口。

**Menu field**：
`Settings menu` 中的一项设置，携带标签、一组选项与当前选中项。
_避免使用_：下拉框、组合框、选择器。
