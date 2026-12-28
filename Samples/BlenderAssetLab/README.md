# Blender 美术资产测试工程

用 Blender 打开 [PressureRegulator.blend](SourceArt/PressureRegulator.blend) 可以直接修改 RG-04 工业调压阀。阀体、紧固件、手轮、压力表是四个可编辑的网格，模型包含法兰内孔、阀杆螺纹、刻度、指针和铭牌。四个部件共 41,571 个三角形，使用七种材质，铸件底色和法线两张 1024 × 1024 PNG 已打包进原件。模型和贴图为本仓库原创，使用仓库许可证。

![AntEngine D3D12 运行时读取的调压阀画面](preview.png)

## 制作与打包

从 AntEngine 仓库根目录执行。以下是开发机上实测的 Blender 和 Ant 原生工具位置。脚本把项目、GLB、缓存、本次运行的日志和包放入指定的 G 盘工作目录，首次导入会建一个可在 AntEditor 中正常打开的项目。

```powershell
$blender = 'G:/Blender/blender.exe'
$tools = 'G:/AntEngine/out/phase3-m17-m26/optimized'
$work = 'G:/AntEngine/out/blender-asset-lab/my-project'
python -B Samples/BlenderAssetLab/BuildLab.py --blender $blender --tools $tools --work $work --capture
```

命令打印项目、发行目录和导入回执的路径。用编辑器打开 `$work/Project/BlenderAssetLab.antproject`，或运行发行目录里的 `AntRuntime.exe`。首次组装会把四个网格做成可整件放置、移动和复制的 `asset://Game/Scenes/PressureRegulator.antprefab`，检视场景复用 Gallery 的地台网格和检修站的环境图。之后用相同工作目录重跑会更新调压阀资产，保留编辑过的场景和预制体，并生成一个新的发行目录。`--capture` 要求 D3D12 验证层，输出原生运行时的 960 × 720 RGB 帧。

在 Blender 中编辑 `Export` 集合，保存后重跑相同命令。四个网格与材质带有持久的 `antId` 自定义属性。导出保留 glTF 的 `extras`，使节点改名仍有稳定的来源标识。新建独立物件时给它自己的标识。`Studio` 集合保存了 Cycles 的参考相机、灯和地面，可以在 Blender 内直接渲染。Ant 场景另有自己的灯光，两种图像用于观察外形、材质和渲染差异。[Blender glTF 自定义属性](https://docs.blender.org/manual/en/latest/addons/scene_gltf2.html)

## 用在自己的工程

[ExportToAnt.py](../../programs/AntImport/Blender/ExportToAnt.py) 是通用的批处理入口。它在 Blender 后台导出当前文件，调用 AntImport 发布到已有工程的内容目录，并返回包含 Blender 版本、源文件和 GLB 哈希、原生资产 ID 以及错误信息的 JSON。导出器按源材质设置工作，参见[引擎当前的格式支持](../../docs/architecture/content-import.md)。对程序纹理，可先在 Blender 烘焙成 PNG 并打包到原件中。

```powershell
$exporter = (Resolve-Path 'programs/AntImport/Blender/ExportToAnt.py').Path
$source = (Resolve-Path 'Samples/BlenderAssetLab/SourceArt/PressureRegulator.blend').Path
& $blender --background --factory-startup --disable-autoexec $source --python-exit-code 1 --python $exporter -- --collection Export --output "$work/exports/PressureRegulator.glb" --importer "$tools/programs/AntImport/AntImport.exe" --destination "$work/Project/Content/Regulator" --asset-prefix asset://Game/Regulator --report "$work/import.json"
```

长期使用同一个 GLB 路径、Ant 目标目录和 `asset-prefix`。这个前缀必须与原生导入组在 Content 下的路径一致。可用 `--map` 传入原生导入器的重名映射。静态网格需要 Blender 求值修改器时可传 `--apply-modifiers`。省略 `--collection` 会按 Blender 当前场景导出，灯光和相机由 Ant 工程制作。带骨骼内容仍受原生 glTF 导入器的骨骼、动画和材质能力表约束。

## 回归验证

```powershell
python -B Samples/BlenderAssetLab/VerifyReimport.py --blender $blender --tools $tools --work G:/AntEngine/out/blender-asset-lab
```

验证工具在新的子目录建立工程，在 Blender 副本中把手轮从红色改成蓝色，确认 13 个导入资产的 ID 和场景文件保持一致、仅一个原生材质载荷变化，并对比 D3D12 帧。随后故意写入无效来源标识，逐文件核对导入组仍能使用。恢复原件后再次比对原生资产、画面和暖 Cook。回执 `verification.json` 连同两张 PNG、每份发行目录及进程日志保存在同一工作目录。在 Blender 5.3.0 上实测，修改手轮造成 20,846 个像素变化，恢复后与初始 RGB 帧逐像素相同。

另一个几何检查直接在 Blender 中求值四个网格，按项目的米制坐标和坐标轴转换，与 Ant 原生网格中被三角形引用的顶点做双向最近点比较。它同时逐部件、逐材质比对三角形数，允许 UV 接缝处分裂顶点。此件原件实测最大位置误差为 0 米，门槛为 0.00001 米。这个测量描述静态几何传输精度。Cycles 和 Ant 渲染器的光照、阴影与抗锯齿应另行比较。

同一原件也已通过相同入口导入《检修站》的本机副本，作为一件预制体摆在入口通道。修改前后的包分别有 37 和 51 个原生资产，使用相同的运行时、游戏程序集和 12 步静止输入。游戏状态一致，D3D12 画面中有 77,977 个像素因加入陈设而变化。
