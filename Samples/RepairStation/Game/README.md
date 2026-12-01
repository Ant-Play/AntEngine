# Repair Station 游戏组件

`StationComponents.cs` 定义零件、门、检查点和出口。项目组件继承 `Ant.Managed.GameComponent`，以公开的 `JsonElement` 构造函数读取场景参数。在 `Game/gameplay.json` 的 `components` 中给 Actor 的稳定 ID 绑定完整的 C# 类型名和 `args`。每个区域分别声明玩家、相机和世界轴对齐的碰撞盒。

- 场景 ID 使用 Scene Asset ID。玩家、相机、组件归属和碰撞体归属使用 Actor 的 `SceneObjectId`。
- 玩家 Actor 的根位于脚底。世界使用米，+X 为默认前向，+Y 为右，+Z 为上。碰撞盒的 `center` 是相对于 Actor 根的世界轴偏移，`halfExtents` 是半边长。
- `block` 阻挡胶囊移动和交互射线。`trigger` 发送胶囊进入和离开通知。`interact` 可被相机瞄准和交互。同一个 Actor 可以拥有多种碰撞盒。
- `assembly` 指向游戏模块。发行包应将该 DLL、同名 `.runtimeconfig.json`、同名 `.deps.json` 和 `gameplay.json` 声明在运行时清单中。`saveSlot` 是各项目独立的用户目录名。

组件的固定步长是 60 Hz。每一步采样 `MoveForward`、`MoveRight`、`LookX`、`LookY`、`InteractPressed`。先移动玩家，再推进组件 Tick，随后发送触发和交互通知、更新相机并处理待销毁对象。使用 `GameCall.FindActor` 将稳定 ID 解析为当前区域的句柄。持有旧句柄的代码可以调用 `IsAlive` 检查，运行时在区域替换后拒绝旧句柄。游戏调用上下文的有效期仅覆盖对应的组件回调。

## 区域预取与可选检修

`Checkpoint` 的 `args.prefetch` 接受目标区域的 Asset ID。进入触发器或按 E 交互时，运行时开始后台预取，当前区域继续模拟。随后进入目标区域时，切换请求接管已有预取。设置 `cancelPrefetchOnLeave` 可在离开检查点时取消其预取。

`ServicePanel` 需要交互碰撞盒。设置 `args.stateKey` 为稳定的项目状态键，或者使用默认的 `serviced/<Actor ID>`。可在 `requiresState` 列表中配置前置状态，也可通过 `requires` 加上零件 ID 前置条件。面板用 `prompt`、`blockedPrompt` 和 `successPrompt` 提示当前状态，成功时发送一次 `PanelServiced`，事件值来自 `notice`。读取检查点后会恢复面板状态。

最终 `Exit` 的 `endingRequires` 可列出可选检修状态。完成主线时，游戏保存 `ending/fullyServiced`，发送一次 `LevelCompleted`，并追加对应结局事件 `EndingFullyServiced` 或 `EndingMainRoute`。用 `fullyServicedNotice` 和 `mainRouteNotice` 配置这两种事件的提示信息。

## 构建和运行

在 Windows 安装 .NET 10 SDK。下列命令从仓库根生成框架依赖式项目程序集。

```powershell
dotnet publish Samples/RepairStation/Game/RepairStation.Game.csproj -c Release --artifacts-path out/phase3-dotnet/production -o out/phase3-dotnet/game
```

发行机需要相同体系结构的 .NET 10 Runtime。原生宿主按包目录下的 `dotnet`、`DOTNET_ROOT_X64`、`DOTNET_ROOT` 和 Windows Program Files 下的 `dotnet` 查找 `hostfxr.dll`。`AntRuntimeResult` 记录实际宿主路径和 CLR 版本。更换 C# 代码后重启运行时进程。

- `WASD` 移动，鼠标观察，`E` 或鼠标左键交互。
- `Esc` 暂停或继续，暂停时 `F10` 单步，`+` 和 `-` 调节音量。
- `--resume` 恢复已写入的检查点。`--save=<path>` 可选择其他存档路径。默认位置是 `%LOCALAPPDATA%\AntEngine\RepairStation\save.json`。
- `--record=<path>` 在退出时写入固定步输入。用 `--replay=<path> --render-hz=30` 回放，可将 30 改为 60 或 144。`--pace-render` 让渲染循环按指定频率实时推进。

存档 v2 记录区域 ID、玩家 ID、脚底位置、朝向和项目状态键。v1 的 `flags` 迁入 v2 状态，以对应区域配置补齐玩家 ID 和初始朝向。读取后必须再次到达检查点才会写入新版本。

项目可在 `gameplay.json` 的顶层 `input` 中替换任一动作的默认绑定。例如 `"input":{"forward":["I","Up"],"interact":["F","MouseLeft"],"pause":["P"]}`。支持 `forward`、`backward`、`left`、`right`、`lookLeft`、`lookRight`、`interact`、`pause`、`singleStep`、`volumeUp` 和 `volumeDown`。键盘绑定可用字母、数字、F1–F24 和 `Up` 等命名键，互动也可绑定 `MouseLeft`、`MouseRight` 或 `MouseMiddle`。配置遗漏的动作保留默认值，重复分配给不同动作会得到诊断。改键时可同时调整项目编写的互动提示。此版本的按键表面向键鼠，暂未提供手柄设备映射。

关闭运行时后，调整过的音量以版本化 `settings.json` 保存在用户存档目录中，重启可继续使用。回放可读取当前音量。回放和编辑器临时试玩的设置改动仅在会话内生效。

## 帧与加载采样

向 AntRuntime 传入 `--resolution=1920x1080 --timings=metrics.json` 记录启动、各区域和完整运行的采样回执。记录从读取发行包清单前开始，首帧墙钟时间截止到第一次 Present 返回。每次区域发布保留对应流送总量和请求观察到发布的间隔。稳定帧分布排除全局前 120 个呈现帧，固定大小的直方图将 p50/p95 按 0.05 ms 桶上界报告。另记录提交前 CPU 路径、DXGI 内存预算和高水位、进程峰值及最长帧间距。鼠标观察延迟从收到输入计算至相关 Present 返回，回放可用模拟旋转到 Present 的样本。两项均未测量显示器出光。

相邻的 `metrics.json.cpu.trace.json` 和 `metrics.json.gpu.trace.json` 可分别导入 Perfetto。最多记录前 600 个呈现帧。CPU 使用进程单调时钟，GPU 使用 D3D12 图形队列时间戳。用区域、帧号和 fence 匹配两个文件。汇总采样仍覆盖整次运行，采集关闭时不启用 GPU 查询或写入跟踪文件。

## 回归夹具

发行包的独立回归脚本是 `tests/Integration/VerifyRepairStationGameplay.ps1`。它保存三个渲染频率的完整结果，并从新的进程恢复 v1 和 v2 存档。可选的私有探针模块覆盖触发器销毁、组件注销、切换区域后的陈旧句柄和托管异常。

```powershell
dotnet publish Samples/RepairStation/Game/RepairStation.Game.csproj -c Release -p:AntGameplayValidation=true --artifacts-path out/phase3-dotnet/probe-build -o out/phase3-dotnet/probe
pwsh -File tests/Integration/VerifyRepairStationGameplay.ps1 -Stage <stage> -Evidence <evidence> -ProbePublishDirectory out/phase3-dotnet/probe
```

运行回归时加 `-PaceRender` 按实际渲染节奏跑三种频率，加 `-CapturePresentation` 检查 HUD 图像和音频回执，或用 `-CaptureTimings` 生成 1080p 的双区计时证据。通过 `-ExplorationReplay <path>` 增加探索路线和完整检修结局的存档恢复。加 `-SoakMinutes 30` 在探针版安装副本中持续替换区域。探针组件仅进入测试程序集。
