# AntEngine

AntEngine 是一款面向 Windows x64 的开源 3D 游戏引擎。你可以在 **AntEditor** 中创建项目、搭建场景、编辑组件和预制体，用 C# 编写游戏逻辑，再把项目打包为独立的 Windows 游戏。引擎使用 C++20 和 Direct3D 12。

[快速开始](#快速开始) · [创建第一个项目](#创建第一个项目) · [打开已有项目](#打开已有项目) · [用 Visual Studio 开发](#用-visual-studio-开发) · [示例项目](#示例项目) · [开发文档](#开发文档)

## 功能特点

- **关卡编辑**　在透视和正交视图里连续放置、对齐和测量。用文件夹、选择集和隔离视图管理对象，模拟刚体落地后保留选中的结果。
- **资源制作**　在独立视口检查模型、动画和纹理。用节点设置材质参数和贴图，预览后刷到多个物体上。在内容浏览器中搜索依赖关系、建立资源集合。
- **镜头制作**　直接操控关卡相机取景，用时间轴编排相机和物体动作，预览运动轨迹，导出 PNG 序列或无声 MP4。
- **实时渲染**　支持物理材质、动态漫反射全局光照、虚拟几何、虚拟纹理、虚拟阴影贴图、屏幕空间反射和时域抗锯齿。
- **游戏开发**　用 C# 驱动交互，结合角色移动、Jolt 刚体与关节、骨骼动画、脚部 IK、空间音频和可重绑定的输入制作玩法。
- **资源与发行**　从 Blender 和 glTF 导入模型、贴图与动画，按区域加载场景，生成可独立运行的游戏包。
- **开发工具**　通过 JSON 命令查询和修改场景，预览修改后再保存。支持输入回放、CPU 和 GPU 帧分析以及资源加载追踪。

## 快速开始

### 1. 准备开发环境

使用支持 Direct3D 12 的 Windows x64 电脑，安装 **Visual Studio 2026**，勾选“使用 C++ 的桌面开发”、Windows SDK 和 C++ CMake 工具。需要 CMake 4.2 或更高版本。使用 C# 项目时还需安装 .NET 10 SDK。

### 2. 获取源码并启动编辑器

[下载源码 ZIP](https://github.com/Ant-Play/AntEngine/archive/refs/heads/master.zip) 并完整解压到可写目录，双击根目录的 **`AntEditor.cmd`**。也可以在 PowerShell 中运行以下命令。

```powershell
git clone --branch master --single-branch https://github.com/Ant-Play/AntEngine.git
cd AntEngine
.\AntEditor.cmd
```

首次运行会生成 Visual Studio 工程，编译编辑器、资源工具和运行时，然后打开项目选择界面。以后双击同一个脚本即可启动已编译的编辑器。创建自己的项目无需运行 `Setup.bat` 或下载桤木溪素材。更新源码或排查编译问题时，参见[构建指南](docs/build.md)。

## 创建第一个项目

![AntEditor 项目浏览器，选择第三人称模板并预览训练场](docs/images/ant-editor-projects.png)

1. 在 **New project** 下选择模板。可以用方向键切换预览。
2. 在 **Project name** 填入工程名，例如 `MyProject`，点击 **Location** 右侧的文件夹图标选择上级目录。
3. 在 **Opening workspace** 选择 **Level**，点击 **Create project**。编辑器会创建 `MyProject\MyProject.antproject` 并打开初始关卡。想同时看到放置面板和资源浏览器，可以选 **Build**。

| 模板 | 打开后可以做什么 |
|---|---|
| **Blank** | 从相机、太阳和 HDR 天空开始。沿地面网格从 **Place Actors** 拖入形状、灯光或相机。 |
| **First Person** | 以第一人称探索山地训练场，走楼梯、跑斜坡、推动货箱。 |
| **Third Person** | 操控穿戴 Kestrel 机甲的角色，跟随镜头会在贴墙时自动收近。跨过两处障碍，穿过发光拱门完成一圈。 |

第一和第三人称模板附带 C# 源码。安装 [.NET 10 SDK](https://dotnet.microsoft.com/download/dotnet/10.0) 后，按 **F5** 在视口中试玩。首次查看 C# 组件或启动试玩时，编辑器会在后台编译脚本。看到 **Preparing C#** 时仍可浏览关卡。按 **Esc** 可取消本次试玩。脚本没有变化时可复用构建结果。用 **WASD** 移动，按住 **Shift** 冲刺，按 **空格** 跳跃，按住鼠标右键拖动转动视角。再按 **F5** 暂停或继续，暂停时按 **F10** 前进一步，按 **Esc** 返回编辑。

![AntEditor 的第三人称关卡。右栏显示场景大纲和当前选区的属性，底部可打开内容抽屉](docs/images/ant-editor-third-person.png)

### 搭建第一个关卡

1. 按 **Ctrl+N** 选择 **Basic**，新关卡会带有地面、相机和光照。想完全从头开始可以选择 **Empty**。
2. 打开工具栏左侧的 **Select → Place Actors**，把 **Stairs** 或 **Ramp** 拖到地面上。要连续放置，按住 **Shift** 单击工具，然后在视口中逐个单击落点。按 **R** 旋转，按 **Esc** 退出。选中物体按 **F** 聚焦，按住 **Alt** 拖动鼠标左键环绕观察。
3. 用 **W / E / R** 移动、旋转和缩放。在右侧 **Details → Transform** 中拖动数值，按住 **Ctrl** 点击可输入精确数值。在 **Outliner** 中按住 **Ctrl** 多选，用 **Arrange** 排列，按 **Ctrl+G** 分到文件夹。
4. 把 **Physics Cube** 放到地面上方，按 **Alt+S** 模拟。想留下落地后的摆放，按 **K** 勾选物体，再点 **Keep and stop**。按 **Esc** 直接停止会放弃模拟结果。
5. 按 **Ctrl+S** 输入关卡名 `Courtyard`，文件保存在 `Content/Scenes/Courtyard.antscene`。按 **Ctrl+O** 重新打开。在 Blank 项目里，点击右上角工程名 → **Set current as default**，下次启动就会打开这个关卡。

在带玩法的项目中另存关卡后，先打开 **Play → Player and Camera**，为新关卡选择玩家和相机，再按 **F5** 试玩。更多步骤见[关卡编辑指南](docs/architecture/level-editor-redesign.md)。

### 查找资源和调光

- **Ctrl+Space** 打开内容抽屉。把模型拖到视口，把材质拖到模型上。按 **Space** 检查选中的模型，双击材质可调整外观。右键资源 → **Reference Viewer** 查看引用关系。
- **Ctrl+K** 搜索命令、场景对象和资源。例如在第三人称工程输入 `mesh:Cargo`，按 **Enter** 聚焦货箱。用 **Ctrl+P** 单独查找资源，**Ctrl+Shift+F** 单独查找对象。
- **Ctrl+Shift+L** 打开灯光面板。用 **Environment** 调整日照、天空和曝光，或在 **Scene lights** 逐盏调光。按 **F8** 固定当前画面，改动后拖动分隔线对照。

### 制作镜头和打包游戏

选择关卡相机，按 **Ctrl+Shift+P** 取景，按 **Enter** 应用。保存关卡后按 **Ctrl+Shift+T** 打开时间轴，记录机位和物体变换。点击时间轴上的保存图标导出镜头。按 **Ctrl+Shift+F1** 查看 CPU 与 GPU 耗时。

准备交付时保存关卡，打开 **File → Package Project...**，选入口关卡，点击 **Package for Windows**。看到 **Build verified** 后，点击 **Copy game folder** 获取输出位置。把完整的 `Game` 文件夹复制到目标电脑，运行其中的 `AntRuntime.exe`。

[编辑器操作指南](docs/architecture/editor-production.md) · [常用操作与快捷键](docs/architecture/editor-controls.md)

## 打开已有项目

下次启动时，在 **My projects** 双击工程，或用 **Open project...** 选择已有的 `.antproject`。右侧的图钉可把工程固定到 **Pinned** 列表。在关卡编辑器中也可通过 **File → New Project...** 或 **File → Open Project...** 切换项目。命令行可直接打开指定项目。

```powershell
.\AntEditor.cmd --project "D:\Projects\MyProject\MyProject.antproject"
```

想先看一个小型示例，可以直接打开 `Samples\Phase2Gallery\Gallery.antproject`。桤木溪需要先按[示例教程](Samples/AlderCreek/README.md)安装并导入素材。

## 用 Visual Studio 开发

双击 `GenerateVS2026Solution.cmd`，打开 `out\build\windows-vs2026\AntEngine.slnx`。新生成的解决方案以 **AntEditor** 为启动项目，按 **F5** 调试编辑器。如果已有解决方案记住了其他启动项，右键 AntEditor 并选择“设为启动项目”。

更新引擎源码后，关闭编辑器，运行 `.\AntEditor.cmd --build-only` 增量编译，再运行 `.\AntEditor.cmd`。需要指定 CMake 版本时，可以在当前 PowerShell 窗口中将 `$env:ANT_CMAKE` 设为 `cmake.exe` 的完整路径。

## 示例项目

以下项目可按需体验。根目录的 `Setup.bat` 用于下载桤木溪的完整素材（约 3.62 GiB），仅在准备这个示例时需要运行。

| 项目 | 适合了解 |
|---|---|
| [桤木溪 · Alder Creek](Samples/AlderCreek/README.md) | 从可编辑场景到独立游戏的完整流程，包含跨区探索、居民动画、室内外光照和植被。 |
| [Repair Station](Samples/RepairStation/README.md) | 两个区域之间的任务、角色动作、空间音频和存档恢复。 |
| [Sorting Room](Samples/SortingRoom/README.md) | 先生成分拣室工程，再查看 C# 组件、碰撞、预制体和可保存的交互物件。 |
| [Blender Asset Lab](Samples/BlenderAssetLab/README.md) | 模型导出、导入、修改与重导入。 |
| [Phase 2 Gallery](Samples/Phase2Gallery/README.md) | 用小场景学习预制体、材质和编辑器操作。 |

## 开发文档

[构建与排错](docs/build.md) · [项目着色器](docs/architecture/project-shaders.md) · [编辑器制作指南](docs/architecture/editor-production.md) · [关卡编辑](docs/architecture/level-editor-redesign.md) · [材质与光照](docs/architecture/editor-studio.md) · [游戏模板](docs/architecture/editor-game-templates.md) · [资源导入](docs/architecture/content-import.md) · [编辑器命令](docs/architecture/editor-command-line.md) · [场景文档设计](docs/adr/0001-scene-document-transactions.md) · [开发路线](docs/architecture/long-term-engine-roadmap.md)

引擎代码使用 [MIT 许可](LICENSE)。第三方库和示例素材的来源见 [依赖说明](third_party/README.md) 与 [桤木溪素材署名](Samples/AlderCreek/Game/ArtCredits.txt)。
