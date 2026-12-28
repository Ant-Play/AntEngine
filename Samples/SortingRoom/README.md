# 包裹分拣室

这是从 AntEditor 空模板制作的 M27 样例。青色 A 台和橙色 B 台各有独立的投递目标和容量。准星指向操作台时按 E，项目 C# 会生成一只带网格、碰撞和脚本的包裹预制体，并保存数量、质量和最近一件包裹的持久引用。背后的红色回收台能回收 A 台最近的包裹。

![分拣室读档后的 D3D12 实机颜色帧与同尺寸游戏 HUD](preview.png)

## 生成可编辑工程

在仓库根目录运行。以下路径对应本机的优化构建。为新工程指定空的工作位置，原生建工程服务会保护已有工程。生成器使用编辑器的正式命令创建场景、预制体、项目组件和强类型引用。

```powershell
$tree = 'G:/AntEngine/out/m27/optimized'
$work = 'G:/AntEngine/out/m27/my-sorting-room'
python -B Samples/SortingRoom/BuildRoom.py --editor "$tree/programs/AntEditor/AntEditor.exe" --work $work
& "$tree/programs/AntEditor/AntEditor.exe" --project "$work/Project/SortingRoom.antproject"
```

在 Inspector 选 `Sorter A` 的 `Sorter` 项目组件，把容量从 3 改为 5，将投递目标指向 `Destination B`。保存、打包，以原存档续玩。工程脚本位于 [SortingComponents.cs](Game/SortingComponents.cs)。两个分拣台、堆放点和回收台用本工程的 C# 与场景组件装配，基础箱体和两段音效来自仓库原有样例。

```powershell
& "$tree/RuntimeTools/AntCook.exe" "--project=$work/Project/SortingRoom.antproject" "--stage=$work/Stage" "--cache=$work/Cache"
& "$work/Stage/AntRuntime.exe" "--save=$work/player.json"
```

每次 Cook 选择一个新 stage，重复构建可以使用同一个缓存。玩家程序接受 `--resume`。跨机器分发时，AntCook 的 `--dotnet-root` 可随包部署所需私有运行时。

## 可重放的设计变更

下列命令从空工程分拣、保存、预演并提交改动，再用新包恢复旧存档。验证同时核对两个分拣台的目标、容量、计数、包裹稳定 ID 与创建/销毁事件，生成 D3D12 帧、计时和 `summary.json`。

```powershell
python -B tests/Integration/VerifyM27SortingRoom.py --editor "$tree/programs/AntEditor/AntEditor.exe" --cook "$tree/RuntimeTools/AntCook.exe" --evidence G:/AntEngine/out/m27/sorting-check --rhi d3d12
```

可在机器接口里通过 `managed-types` 查询 `sorting.sorter`，通过 `inspect-managed` 检查分拣台，再通过 `set-managed-field` 修改 `destination` 与 `capacity`。生成目录下的 `authoring.json` 记录了这次创建的对象和组件 ID。[编辑命令](../../docs/architecture/editor-command-line.md)
