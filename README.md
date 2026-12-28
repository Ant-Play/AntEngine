# AntEngine

AntEngine 是一款面向 **Windows x64** 的开源 3D 游戏引擎。引擎用 C++20 编写，使用 Direct3D 12 渲染，游戏逻辑可以用 C# 开发。仓库提供场景编辑器、资源导入工具、独立游戏运行时和可编辑的示例项目。

[快速开始](#快速开始) · [打开场景编辑器](#打开场景编辑器) · [示例项目](#示例项目) · [开发文档](#开发文档)

![AntEngine 实机画面，蓝调时刻的桤木溪主街](docs/images/alder-creek.png)

*桤木溪（Alder Creek）是随引擎提供的示例游戏。你可以走进餐馆点一杯咖啡，去影院领票，再沿山坡走到屋顶看小镇亮灯。*

## 功能特点

| | 可以做什么 |
|---|---|
| 实时渲染 | 同时使用动态漫反射全局光照、虚拟几何、虚拟纹理和虚拟阴影贴图。支持物理材质、屏幕空间反射和时域抗锯齿。 |
| 场景编辑 | 在多个场景之间切换，编辑物体层级、组件和预制体。支持撤销、恢复、查找引用、批量替换和植被画刷。 |
| 游戏开发 | 用 C# 编写交互，使用固定步角色移动、Jolt 刚体与关节、骨骼动画、脚部 IK、空间音频和可重绑定的输入。 |
| 内容制作 | 从 Blender 和 glTF 导入模型、贴图与动画。将场景分区加载，打包为可独立运行的 Windows 游戏。 |
| 自动化 | 用 JSON 命令查询和编辑场景，预览修改后再保存。可以记录和回放输入，按帧检查 CPU、GPU 和资源加载。 |

## 快速开始

### 1. 准备开发环境

- **系统与显卡**　Windows x64，支持 Direct3D 12 的显卡。
- **磁盘空间**　建议预留 **50 GiB**。一次完整的 Windows 构建实测约占 38.6 GiB，含源码、素材、编译缓存和游戏。
- **C++ 工具链**　Visual Studio 2026，安装“使用 C++ 的桌面开发”和 Windows SDK。
- **构建工具**　CMake 4.2 或更高版本、Python 3.11 或更高版本，以及 .NET 10 SDK。安装后确认终端能运行 `cmake`、`python` 或 `py`，以及 `dotnet`。

首次运行示例可以直接使用发布素材。只有修改模型并重新导出时才需要 Blender。

### 2. 获取源码和素材

从 GitHub 下载并解压 [源码 ZIP](https://github.com/Ant-Play/AntEngine/archive/refs/heads/master.zip)，或使用 Git 克隆仓库。

```powershell
git clone https://github.com/Ant-Play/AntEngine.git
cd AntEngine
```

在仓库根目录双击 **`Setup.bat`**。它会从 GitHub Releases 自动下载约 **3.62 GiB** 的完整示例素材，逐个校验并放到工程目录。无需 Git LFS，也无需手动下载或解压附件。中断后可以重新运行，已经校验通过的文件会跳过。

### 3. 编译并启动桤木溪

双击 **`BuildAlderCreek.cmd`**。脚本生成 Visual Studio 工程，编译引擎和工具，再导入素材并打包小镇。第一次构建需要编译着色器并处理两千多项资源，完成后会显示游戏的启动路径。

完成后，双击 **`out\AlderCreek\Stage\Game\Play.cmd`** 进入主街。用 **WASD** 移动，鼠标环顾，**E** 交互，**F6** 切换午后与蓝调时刻，**Esc** 打开设置。

[查看小镇导览、分辨率与存档说明 →](Samples/AlderCreek/README.md)

## 打开场景编辑器

完成上面的构建后，在仓库根目录打开 PowerShell，执行以下命令。

```powershell
& .\out\build\windows-vs2026\programs\AntEditor\RelWithDebInfo\AntEditor.exe --project .\Samples\AlderCreek\AlderCreek.antproject
```

试着移动一件街道家具，或者修改一盏灯的颜色。保存后重新运行 `BuildAlderCreek.cmd`，就能在独立游戏中查看改动。

只想调试引擎时，也可以直接双击 `GenerateVS2026Solution.cmd`，打开 `out\build\windows-vs2026\AntEngine.slnx`，选择 `AntSandbox` 并按 **F5** 运行基础渲染场景。

## 示例项目

| 项目 | 适合了解 |
|---|---|
| [桤木溪 · Alder Creek](Samples/AlderCreek/README.md) | 从可编辑场景到独立游戏的完整流程，包含跨区探索、居民动画、室内外光照和植被。 |
| [Repair Station](Samples/RepairStation/README.md) | 两个区域之间的任务、角色动作、空间音频和存档恢复。 |
| [Sorting Room](Samples/SortingRoom/README.md) | C# 组件、碰撞、预制体和可保存的交互物件。 |
| [Blender Asset Lab](Samples/BlenderAssetLab/README.md) | 模型导出、导入、修改与重导入。 |
| [Phase 2 Gallery](Samples/Phase2Gallery/README.md) | 用小场景学习预制体、材质和编辑器操作。 |

## 开发文档

[资源导入](docs/architecture/content-import.md) · [编辑器命令](docs/architecture/editor-command-line.md) · [场景文档设计](docs/adr/0001-scene-document-transactions.md) · [开发路线](docs/architecture/long-term-engine-roadmap.md)

引擎代码使用 [MIT 许可](LICENSE)。第三方库和示例素材的来源见 [依赖说明](third_party/README.md) 与 [桤木溪素材署名](Samples/AlderCreek/Game/ArtCredits.txt)。
