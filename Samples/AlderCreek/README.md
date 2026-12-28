# 桤木溪 · Alder Creek

桤木溪是一款用 [AntEngine](../../README.md) 制作的第一人称步行探索游戏。沿着主街，可以在影院领票、去餐馆找 Nora 点咖啡，也可以绕到后巷的装卸区试试升降台。小镇的建筑、人物、交互脚本和 Blender 工程都可以修改。

![蓝调时刻的 Orpheum 影院入口](../../docs/images/orpheum.png)

## 第一次运行

先按 [引擎快速开始](../../README.md#快速开始) 安装开发工具并获取源码。在仓库根目录依次双击 `Setup.bat` 和 `BuildAlderCreek.cmd`，等待素材下载和游戏构建完成。

打开 `out\AlderCreek\Stage\Game`，根据显示器分辨率选择启动脚本。

| 脚本 | 输出分辨率 |
|---|---|
| `Play.cmd` | 1920 × 1080 |
| `Play-1440p.cmd` | 2560 × 1440 |
| `Play-2160p.cmd` | 3840 × 2160 |

默认限制为 60 Hz。重新启动时会尝试读取存档。存档、按键设置和日志在 `out\AlderCreek\AlderCreekUserData`。想从头开始时，可以从仓库根目录运行 `.\out\AlderCreek\Stage\Game\Play.cmd new`。

## 在镇上走一圈

| 操作 | 默认按键 |
|---|---|
| 移动与环顾 | WASD 和鼠标 |
| 打开门、和居民交谈、推动箱子 | E 或鼠标左键 |
| 查看或收起当前目标 | I |
| 切换午后和蓝调时刻 | F6 |
| 暂停、设置音量和改键 | Esc 打开菜单，Tab 切页，方向键选择，Enter 确认 |

从斑马线出发，先到 Orpheum 影院找 Tess。回到街对面的 Redbird 餐馆，推门进去找 Nora。走到后门外的谷仓，可以把周转箱推下平台。沿住宅区的坡道上山，在屋顶观景台留言并存档。

![午后的 Redbird 餐馆，窗外是主街和对面的影院](../../docs/images/redbird.png)

## 修改工程

[打开编辑器](../../README.md#打开场景编辑器)后载入 [AlderCreek.antproject](AlderCreek.antproject)。保存修改，再运行 `BuildAlderCreek.cmd` 更新游戏。

| 想改什么 | 从这里开始 |
|---|---|
| 主街、影院、餐馆与住宅区 | [Content/Scenes](Content/Scenes) 中的四个场景，分区配置在 [regions.json](Config/regions.json) |
| 光照和渲染选项 | [Rendering.json](Config/Rendering.json) |
| 操作、菜单与交互提示 | [gameplay.json](Game/gameplay.json) 和 [presentation.json](Game/presentation.json) |
| 居民的日程与交互 | [TownLife.cs](Game/TownLife.cs)、[Activities.cs](Game/Activities.cs) 和 [Game/Motion](Game/Motion) |
| 行道树、花箱和林缘 | [苗圃](SourceArt/Nursery) 中的 Blender 原件与编辑器的 Foliage brush |

### 重新导出模型

首次构建使用经过校验的导出归档。修改 `.blend` 后，在仓库根目录运行以下命令，将示例中的路径换成本机 Blender 可执行文件的路径。制作时使用 Blender 5.3。

```powershell
$env:DOTNET_ADD_GLOBAL_TOOLS_TO_PATH = '0'
python -B Samples/AlderCreek/BuildTown.py --in-place --tools out/build/windows-vs2026 --work out/AlderCreek --blender "C:/Program Files/Blender Foundation/Blender 5.3/blender.exe"
```

脚本按 [发布清单](SourceArt/Published/manifest.json) 判断哪些原件有变化。原件和大体积纹理由 [Setup.bat](../../Setup.bat) 下载，本地修改需要自行备份。重新运行安装程序时，如果文件与已安装版本不同，程序会保留修改并列出冲突路径。

### 校验素材

在仓库根目录执行 `.\Setup.bat --verify` 可以离线检查 65 个素材文件。若下载中断，重新运行 `.\Setup.bat` 即可继续。离线机器可以在另一台机器上准备好 [同版本的附件](https://github.com/Ant-Play/AntEngine/releases/tag/alder-creek-assets-0.2.0)，保持原文件名并集中放在一个文件夹，执行 `.\Setup.bat --from-directory "D:\AlderCreekAssets"`。

[素材署名](Game/ArtCredits.txt) · [开发记录](DevelopmentNotes.md) · [渲染与性能测量](../../docs/architecture/m36-42-progress.md)
