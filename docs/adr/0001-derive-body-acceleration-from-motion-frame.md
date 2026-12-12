# 由 MotionFrame 窗口推导 VehicleBodyAcceleration

SCS Telemetry SDK 的 `truck.local.acceleration.linear` 通道在转弯时不包含向心加速度项，因而低估驾驶室内感受到的横向力。HaulETA Simple 改为订阅 `truck.local.velocity.linear`、`truck.world.placement` 朝向与 `frame_start` / `frame_end` 物理时间戳，在 `Telemetry` 内以 `MotionFrame` 条目的滑动窗口计算 `VehicleBodyAcceleration`。该做法可捕获完整的转弯受力，代价是游戏暂停、重置或丢帧时须重置帧历史。

窗口的目标跨度为 `Physics timestamp` 的 40 ms（40,000 微秒）。对严格相邻的 `MotionFrame` 对作有限差分时，将以相邻帧之间与渲染耦合的时间间隔作为除数，对速度与朝向的变化量作相除计算，因而单精度量化、悬挂微振动与围绕渲染帧的物理步振荡均会放大进读数。将差分基准放宽到跨若干物理步平均的窗口，可在保留向心项的同时衰减上述子帧伪影，并使单帧尖峰不会混叠进以低于游戏帧率的节奏轮询快照的调用方。

推导时将窗口锚定在保留的 `MotionFrame` 上，即：取早于当前帧至少 40 ms 的帧；累积跨度仍短于 40 ms 时，取最早的保留帧。降级的预热锚点使读数能在启动、解除暂停或重置之后的第二个完整 `MotionFrame` 上出现，因而 G-meter 在游戏恢复后没有断流延迟。产出一次读数之后，严格早于所选锚点的保留帧即被剪除。不含速度或朝向的不完整帧不为该帧产出读数，但保留而非丢弃先前有效的窗口帧，因而单个通道掉失不会重启窗口。
