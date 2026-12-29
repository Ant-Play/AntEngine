# 桤木溪 · Alder Creek

桤木溪是 AntEngine 的**可选示例**。你可以在编辑器中修改街区，也可以直接打包游玩。只想做自己的游戏，请回到[引擎快速开始](../../README.md#快速开始)，跳过本页。

![蓝调时刻的 Orpheum 影院入口](../../docs/images/orpheum.png)

**第一次使用**　先完成[准备素材](#准备素材)。接下来按目标选择[导入并打开工程](#导入并打开工程)或[打包并运行游戏](#打包并运行游戏)。打包脚本已包含导入步骤。

## 准备素材

1. 从 [AntEngine 最新 master](https://github.com/Ant-Play/AntEngine/tree/master) 获取完整源码，按[构建指南](../../docs/build.md)准备 Windows x64、Direct3D 12、Visual Studio 2026 和 CMake 4.2 或更新版本。另需 **Python 3.11 或更新版本**和 **.NET 10 SDK**。首次完整构建建议在源码所在盘预留至少 50 GiB 可用空间。使用发布好的素材无需安装 Blender。
2. 在仓库根目录双击 **[Setup.bat](../../Setup.bat)**，或在该目录的 PowerShell 中执行以下命令。本页所有命令均从仓库根目录运行。

   ```powershell
   .\Setup.bat
   ```

3. 等待 `OK | 65 files verified.`。脚本根据 [Dependencies.json](Dependencies.json) 从 [GitHub Release](https://github.com/Ant-Play/AntEngine/releases/tag/alder-creek-assets-0.2.0) 获取约 3.62 GiB 素材，按文件大小和 SHA-256 校验后写到工程对应位置。无需 Git LFS 或逐一解压。Release 页面自动附带的源码压缩包对应标签快照，开发请使用最新 master。

## 导入并打开工程

下载后还要把素材转换为原生资源。**首次导入**先构建工具，等编译完成再运行导入脚本。

```powershell
.\AntEditor.cmd --build-only
if ($LASTEXITCODE -ne 0) { throw '编辑器工具构建失败' }
python -B .\Samples\AlderCreek\BuildTown.py --in-place --tools .\out\build\windows-vs2026 --work .\out\AlderCreek --through import
if ($LASTEXITCODE -ne 0) { throw '导入失败，请检查 out\AlderCreek\logs' }
.\AntEditor.cmd
```

如果本机使用 Python 启动器，可将上面命令中的 `python` 换成 `py -3`。`--through import` 会准备编辑器所需的资源，不生成游戏包。大型建筑和街道导入可能比较久，进度与诊断可在 `out\AlderCreek\logs` 查看。

在项目选择界面点击 **Open Project → Browse...**，选择 **[Samples\AlderCreek\AlderCreek.antproject](AlderCreek.antproject)**，点击 **Open project**。日常编辑直接从根目录双击 `AntEditor.cmd` 再打开同一文件。已经在同一份源码下成功打包过，也可以直接打开这个工程。

## 打包并运行游戏

完成素材安装后，双击 **[Samples\AlderCreek\BuildAlderCreek.cmd](BuildAlderCreek.cmd)**。它会调用根目录的 `AntEditor.cmd --build-only`，然后导入资源、烘焙并验证游戏包。无需提前手动导入。若在编辑器中改过场景，先保存并关闭相应程序，再重新打包。

也可以用 PowerShell 完成相同操作。

```powershell
.\Samples\AlderCreek\BuildAlderCreek.cmd
if ($LASTEXITCODE -ne 0) { throw '桤木溪打包失败' }
.\out\AlderCreek\Stage\Game\Play.cmd
```

看到 `Alder Creek is ready` 才表示本轮成功。游戏入口是 **`out\AlderCreek\Stage\Game\Play.cmd`**。启动脚本默认请求 1920 × 1080，帧率上限为 60 FPS。同目录的 `Play-1440p.cmd` 和 `Play-2160p.cmd` 分别请求 2560 × 1440 和 3840 × 2160。窗口模式下，实际客户区可能小于请求尺寸。

保留整个 `Stage` 目录结构。换一台电脑运行时还需要兼容的 x64 .NET 10 运行时。

存档、设置和日志保存在 `out\AlderCreek\AlderCreekUserData`，与打包目录分开。再次运行会尝试读档。从头开始可运行 `.\out\AlderCreek\Stage\Game\Play.cmd new`。

游戏启动异常时，按修改时间查看 `out\AlderCreek\AlderCreekUserData\Logs\Player-*` 中最新的目录。`launcher.txt` 记录退出码，`runtime.log` 中的 `resolution=` 是启动时请求的尺寸，`Window size=` 记录实际窗口客户区的变化。

打包日志在 `out\AlderCreek\logs`。再次打包时，如果新旧包内容不同，脚本会把上一次的整包移到 `out\AlderCreek\Revisions`，并将新包发布到 `Stage`。多次迭代前请检查磁盘余量。

## 在镇上走一圈

从斑马线走向 Orpheum 影院找 Tess 领票，再到对面的 Redbird 餐馆找 Nora 点咖啡。沿后巷走到装卸平台，可以尝试推动周转箱。

| 操作 | 默认按键 |
|---|---|
| 行走、环顾 | WASD、鼠标 |
| 开门、交谈、推动箱子 | E 或鼠标左键 |
| 查看或收起目标 | I |
| 切换午后与蓝调时刻 | F6 |
| 暂停、设置音量、改键 | Esc 打开菜单，Tab 切页，方向键选择，Enter 确认 |

![午后的 Redbird 餐馆](../../docs/images/redbird.png)

## 修改场景和素材

`Startup` 场景保留相机、玩家和街道。`CinemaQuarter`、`DinerInterior` 和 `CedarHeights` 会根据玩家与区域的距离加载和卸载。

| 内容 | 编辑位置 |
|---|---|
| 主街、影院、餐馆、住宅区 | [四个场景](Content/Scenes) 和 [分区配置](Config/regions.json) |
| 光照和渲染 | [Rendering.json](Config/Rendering.json) |
| 输入、菜单与提示 | [gameplay.json](Game/gameplay.json)、[presentation.json](Game/presentation.json) |
| 居民与活动 | [TownLife.cs](Game/TownLife.cs)、[Activities.cs](Game/Activities.cs)、[动作数据](Game/Motion) |
| 美术与植被 | [SourceArt](SourceArt)、[苗圃](SourceArt/Nursery)、[素材署名](Game/ArtCredits.txt) |

修改 `.blend` 原件后，构建时需提供本机 Blender 的路径。再次构建仍有改动的原件时也要传入该路径。素材制作使用 Blender 5.3。下面的命令先检查输入，然后导入并打包，假设编辑器工具已按上文构建完成。

```powershell
$blender = Read-Host '请输入 blender.exe 的完整路径，不加引号'
python -B .\Samples\AlderCreek\BuildTown.py --in-place --tools .\out\build\windows-vs2026 --work .\out\AlderCreek --blender "$blender"
```

## 下载与导入排错

- **网络中断**　重新运行 `.\Setup.bat`。已通过校验的文件会跳过。单个附件中断时，脚本会在本次运行内尝试从已接收的字节处继续。关闭后未完成的文件需要重新下载。
- **检查已有文件**　运行 `.\Setup.bat --verify`。它只校验，不下载，也不会替你完成原生资源导入。
- **提示本地文件有改动**　先检查列出的路径。安装程序会保留未识别的本地改动。需要恢复发布版时，先把要保留的改动移到其他位置。
- **离线安装**　把[素材 Release](https://github.com/Ant-Play/AntEngine/releases/tag/alder-creek-assets-0.2.0) 的 65 个附件按原文件名放入同一文件夹，不要解压 `.glb.gz`。按下面的命令选择该文件夹，成功后继续上面的导入或打包步骤。

```powershell
$assets = Read-Host '请输入包含 65 个附件的文件夹完整路径，不加引号'
.\Setup.bat --from-directory "$assets"
```
