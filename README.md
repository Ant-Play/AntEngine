# AntEngine

AntEngine 是面向 Windows x64 的开源 3D 游戏引擎，使用 C++20 和 Direct3D 12，支持用 C# 编写游戏逻辑。**从根目录的 `AntEditor.cmd` 开始。创建自己的工程无需运行 `Setup.bat`，也无需下载桤木溪素材。**

[快速开始](#快速开始) · [创建第一个项目](#创建第一个项目) · [打开已有项目](#打开已有项目) · [示例项目](#示例项目) · [构建与排错](docs/build.md)

## 快速开始

1. 准备支持 Direct3D 12 的 Windows x64 电脑。安装 Visual Studio 2026，选择“使用 C++ 的桌面开发”、Windows SDK 和 C++ CMake 工具。需要 CMake 4.2 或更新版本。开发含 C# 的游戏还需 .NET 10 SDK。
2. [下载最新 master 源码 ZIP](https://github.com/Ant-Play/AntEngine/archive/refs/heads/master.zip)，完整解压到可写目录。也可以用 Git 获取源码。

   ```powershell
   git clone --branch master --single-branch https://github.com/Ant-Play/AntEngine.git
   cd AntEngine
   ```

3. 双击仓库根目录的 **`AntEditor.cmd`**。也可以在包含该文件的目录打开 PowerShell，运行以下命令。

   ```powershell
   .\AntEditor.cmd
   ```

首次启动会生成 Visual Studio 解决方案，编译编辑器、导入工具、打包工具和运行时。等项目选择界面出现后，再选择创建或打开。平时继续使用同一个脚本。更新源码后的重新构建见[构建指南](docs/build.md)。

![AntEditor 项目选择界面，左侧入口用于新建项目，右侧入口用于打开已有项目](docs/images/ant-editor-projects.png)

## 创建第一个项目

1. 选择 **New Project**，在 **Project name** 输入 `MyProject`。
2. 在 **Parent folder** 旁点击 **Browse...**，选择存放项目的上级目录。编辑器会新建同名子目录，请选择未被占用的项目名。
3. 点击 **Create project**。编辑器打开带有相机的启动场景。记住刚生成的 `MyProject\MyProject.antproject`，下次由它进入工程。
4. 在 **Scene Hierarchy** 点击 **Create actor**，选中对象，在 **Inspector** 修改属性。按 **Ctrl+S** 保存。重新打开项目就能检查修改是否保留。

准备导入自己的模型或贴图时，从 **Asset Browser → Import...** 进入。参见[资源格式和重导入](docs/architecture/content-import.md)。

## 打开已有项目

从根目录启动 `AntEditor.cmd`，选择 **Open Project**。在 **Project file** 旁点击 **Browse...** 或粘贴已有的 `.antproject` 文件路径，点击 **Open project**。进入工程后，**File → Open...** 用于打开场景文件。

想先试用仓库自带的小场景，可以直接选择 `Samples\Phase2Gallery\Gallery.antproject`。如果选择桤木溪，先完成它的素材安装和导入。

## 示例项目

| 示例 | 从哪里开始 |
|---|---|
| [桤木溪 · Alder Creek](Samples/AlderCreek/README.md) | 可选的大型步行探索示例。仅这个示例需要根目录的 `Setup.bat`。下载、导入、打开、打包和运行统一见左侧教程。 |
| [Phase 2 Gallery](Samples/Phase2Gallery/README.md) | 直接打开，检查同一预制体的不同材质。 |
| [Repair Station](Samples/RepairStation/README.md) | 直接打开，体验双区域任务、C# 交互与存档。 |
| [Sorting Room](Samples/SortingRoom/README.md) | 先生成分拣室工程，再打开并编辑投递规则。 |
| [Blender Asset Lab](Samples/BlenderAssetLab/README.md) | 用 Blender 原件生成工程，练习导入与重导入。 |

## 开发文档

- [构建指南](docs/build.md)涵盖工具链、增量编译、调试和项目打包。
- [编辑器命令参考](docs/architecture/editor-command-line.md)介绍如何用 JSON 查询场景、预览和保存修改。
- [项目着色器](docs/architecture/project-shaders.md)介绍项目自己的渲染程序和资源绑定。

引擎代码使用 [MIT 许可](LICENSE)。参见[第三方依赖](third_party/README.md)和[桤木溪素材署名](Samples/AlderCreek/Game/ArtCredits.txt)。
