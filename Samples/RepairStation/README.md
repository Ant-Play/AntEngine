# 检修站 · Repair Station

这个双区域示例用 C# 实现检修任务、检查点和存档。原生场景和资产随源码提供，打开前无需运行 `Setup.bat` 或重新制作模型。请按[构建指南](../../docs/build.md)准备编辑器，并安装 x64 .NET 10 SDK。

![入口气锁与游戏提示](preview.png)

## 打开与编辑

1. 双击仓库根目录的 **`AntEditor.cmd`**。在项目选择界面选择 **Open Project → Browse...**。
2. 选择 [Samples\RepairStation\RepairStation.antproject](RepairStation.antproject)，点击 **Open project**。启动场景是 `Arrival`，另一个区域是 `Turbine`。
3. 在 **Scene Hierarchy** 选择设备，在 **Inspector** 查看变换和组件。用 **Ctrl+S** 保存。任务逻辑见 [StationComponents.cs](Game/StationComponents.cs)，声音和界面提示见 [presentation.json](Game/presentation.json)。

## 打包与游玩

在仓库根目录打开 PowerShell。先建父目录，打包目标 `Stage` 应当尚不存在。下次打包请为新版本另取目录名，并相应调整启动路径。

```powershell
New-Item -ItemType Directory -Force .\out\RepairStation | Out-Null
.\AntEditor.cmd --project=Samples\RepairStation\RepairStation.antproject --stage=out\RepairStation\Stage
if ($LASTEXITCODE -ne 0) { throw '检修站打包失败' }
.\out\RepairStation\Stage\Game\Play.cmd
```

打包会编译工程的托管程序集并验证输出。将游戏移到另一台电脑时，请保留整个 `Stage` 并准备 x64 .NET 10 运行时。

用 **WASD** 移动，鼠标转向，按 **E** 或鼠标左键交互，**Esc** 暂停。先回收备用模块、恢复门锁，到涡轮机房签退。返程工作台可返回入口，补做侧室的可选任务。

启动脚本把进度和设置写到 `out\RepairStation\RepairStationUserData`，再次启动会尝试续玩。传入 `new` 可以从头开始。更多细节见[游戏组件](Game/README.md)和[模型来源](SourceArt/README.md)。
