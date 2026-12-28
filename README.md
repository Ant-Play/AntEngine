# AntEngine

AntEngine 是一款面向 Windows x64 的开源 3D 游戏引擎。你可以在 **AntEditor** 中创建项目、搭建场景、编辑组件和预制体，用 C# 编写游戏逻辑，再把项目打包为独立的 Windows 游戏。引擎使用 C++20 和 Direct3D 12。

[快速开始](#快速开始) · [创建第一个项目](#创建第一个项目) · [用 Visual Studio 开发](#用-visual-studio-开发) · [示例项目](#示例项目) · [开发文档](#开发文档)

## 功能特点

- **场景编辑**　多个场景可以同时打开。通过层级面板、视口和属性面板编辑对象，支持撤销、恢复、预制体覆盖和批量替换引用。
- **实时渲染**　支持物理材质、动态漫反射全局光照、虚拟几何、虚拟纹理、虚拟阴影贴图、屏幕空间反射和时域抗锯齿。
- **游戏开发**　用 C# 驱动交互，结合角色移动、Jolt 刚体与关节、骨骼动画、脚部 IK、空间音频和可重绑定的输入制作玩法。
- **资源与发行**　从 Blender 和 glTF 导入模型、贴图与动画，按区域加载场景，生成可独立运行的游戏包。
- **开发工具**　通过 JSON 命令查询和修改场景，预览修改后再保存。支持输入回放、CPU 和 GPU 帧分析以及资源加载追踪。

## 快速开始

### 1. 准备开发环境

使用支持 Direct3D 12 的 Windows x64 电脑，安装 **Visual Studio 2026**，勾选“使用 C++ 的桌面开发”、Windows SDK 和 C++ CMake 工具。需要 CMake 4.2 或更高版本。使用 C# 项目时还需安装 .NET 10 SDK。

### 2. 获取源码并启动编辑器

[下载源码 ZIP](https://github.com/Ant-Play/AntEngine/archive/refs/heads/master.zip) 并解压，双击根目录的 **`AntEditor.cmd`**。也可以在 PowerShell 中运行以下命令。

```powershell
git clone https://github.com/Ant-Play/AntEngine.git
cd AntEngine
.\AntEditor.cmd
```

首次运行会生成 Visual Studio 工程，编译编辑器、资源工具和运行时，然后打开项目选择界面。以后双击同一个脚本即可启动已编译的编辑器。创建自己的项目无需先下载任何示例素材。

## 创建第一个项目

![AntEditor 的项目选择界面，提供新建项目和打开项目两个入口](docs/images/ant-editor-projects.png)

1. 选择 **New Project**，输入项目名，例如 `MyProject`。
2. 在 **Parent folder** 旁点击 **Browse...**，选择项目的上级目录，再点击 **Create project**。编辑器会创建 `MyProject\MyProject.antproject`，并打开带有一台相机的初始场景。
3. 在右侧 **Scene Hierarchy** 点击 **Create actor**。选中对象后，在左侧 **Inspector** 编辑属性和组件，按 **Ctrl+S** 保存场景。

重新进入项目时，选择 **Open Project**，浏览或粘贴 `.antproject` 文件路径。也可以在命令行直接打开指定项目。

```powershell
.\AntEditor.cmd --project "D:\Projects\MyProject\MyProject.antproject"
```

## 用 Visual Studio 开发

双击 `GenerateVS2026Solution.cmd`，打开 `out\build\windows-vs2026\AntEngine.slnx`。新生成的解决方案以 **AntEditor** 为启动项目，按 **F5** 调试编辑器。如果已有解决方案记住了其他启动项，右键 AntEditor 并选择“设为启动项目”。

更新引擎源码后，关闭编辑器，运行 `.\AntEditor.cmd --build-only` 增量编译，再运行 `.\AntEditor.cmd`。需要指定 CMake 版本时，可以在当前 PowerShell 窗口中将 `$env:ANT_CMAKE` 设为 `cmake.exe` 的完整路径。

## 示例项目

以下项目可按需体验。根目录的 `Setup.bat` 用于下载桤木溪的完整素材（约 3.62 GiB），仅在准备这个示例时需要运行。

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
