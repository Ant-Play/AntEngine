# 检修站

这是 AntEngine 的双区域可玩工程。玩家从入口气锁前往涡轮机房，回收备用模块、恢复门锁、经过检查点，最后在机组交接点签退。五台侧室设备组成一条有顺序的深入检修路线。两种完成状态都会记录到项目存档中。

![入口气锁，来自发行程序的交换链和同帧 HUD](preview.png)

便携包中的 `Game/Play.cmd` 使用包外的 `RepairStationUserData` 存储进度和设置，再次启动会继续上次检查点。在项目盘上解压即可让这些文件也在该盘。`Game/Play.cmd new` 开始新的游戏。涡轮机房的返程工作台可以带玩家回到入口，补做遗漏的控制台工序。

**运行发行包**。从发布目录启动 `AntRuntime.exe`。WASD 移动，鼠标转向，E 与准星指向的物件交互，Esc 暂停或继续，+ / − 调节音量。检查点自动保存，使用 `AntRuntime.exe --resume` 继续上一次记录。可通过 `--save=<文件>` 选择用户可写的存档位置。

**编辑工程**。用 `AntEditor.exe --project=<RepairStation.antproject>` 打开。关卡由原生网格、分段材质、骨骼动画、局部灯和持久 Actor ID 组成。玩法规则在 `Game/StationComponents.cs` 中，作者可使用位置、碰撞和事件定义调整关卡，无须更改引擎。声音与中文目标提示由 `Game/presentation.json` 驱动。

**重建内容**。在源码仓库先构建 AntEditor、AntImport 与 AntCook。原始 glTF/GLB、PNG 和生成工具随项目提供。使用同一个构建输出目录完成导入、重建和打开校验。

```powershell
python Samples/RepairStation/Tools/AssembleStation.py --project-root Samples/RepairStation --tools G:/AntEngine/out/phase3-m17-m26/optimized
python Samples/RepairStation/Tools/BakeGameData.py
```

**打包**。AntCook 自动用本机 .NET 10 SDK 编译项目程序集，在项目的派生数据目录复用已验证的产物。默认发行形式使用 Win64 .NET 10 Runtime。发布时传入 `--dotnet-root` 可以包含兼容的私有运行时及其许可证。Stage 必须使用一个新目录。更改源资产时，`derivedBuilds` 给出重建数，`assetFilesPublished` 记录新目录的资产文件数。

```powershell
AntCook.exe --project=Samples/RepairStation/RepairStation.antproject --stage=G:/RepairStationBuild '--dotnet-root=C:/Program Files/dotnet'
G:/RepairStationBuild/AntRuntime.exe --validate-only
```

**采集真实帧**。以下命令在完成第五帧提交后、Present 之前读回 D3D12 交换链并另存中文 HUD。使用独立输出路径运行，采集时的额外等待与日常帧预算分开计量。加入 `--timings=timings.json` 会得到首帧、按区域的 CPU/GPU 分布及独立时钟域的 Perfetto 轨迹。

```powershell
AntRuntime.exe --rhi=d3d12 --frames=5 --resolution=1280x720 --frame-capture=scene.ppm --hud-capture=hud.bmp
```

[验收数据](../../docs/architecture/phase-3-closure.md) · [内容制作说明](SourceArt/README.md) · [C# 游戏组件](Game/README.md)
