# 在 Windows 上构建 AntEngine

[返回快速开始](../README.md#快速开始) · [创建或打开工程](../README.md#创建第一个项目) · [桤木溪教程](../Samples/AlderCreek/README.md)

所有命令都在最新 `master` 的仓库根目录用 PowerShell 执行。这里应当能看到 `AntEditor.cmd`、`CMakePresets.json`、`Samples` 和 `tools`。

## 开发环境

| 用途 | 需要安装 |
|---|---|
| 编辑器与原生工具 | Windows x64、支持 Direct3D 12 的显卡和驱动、Visual Studio 2026 的“使用 C++ 的桌面开发”、Windows SDK、C++ CMake 工具。使用 CMake 4.2 或更新版本。 |
| 带 C# 组件的工程 | .NET 10 SDK。运行只带框架依赖的游戏包时，目标机还要有 x64 .NET 10 运行时。 |
| 运行示例准备脚本 | 按示例要求安装 Python。桤木溪需要 Python 3.11 或更新版本。创建自己的空工程无需获取任何示例素材。 |

## 日常启动和编译

```powershell
.\AntEditor.cmd
```

第一次启动时，脚本使用 [CMake 预设](../CMakePresets.json) `windows-vs2026` 生成解决方案，按 `windows-vs2026-relwithdebinfo` 编译 `AntEditor`、`AntImport` 及其依赖。编译完成进入项目选择界面，通过 **New Project** 创建或 **Open Project** 打开工程。

脚本会复用编译好的程序。更新源码、切换分支或修改 C++、内置着色器后，先关闭编辑器和正在运行的游戏，再执行以下两步。第一条命令失败时先排查错误，避免继续运行旧程序。

```powershell
.\AntEditor.cmd --build-only
if ($LASTEXITCODE -ne 0) { throw 'AntEditor 构建失败' }
.\AntEditor.cmd
```

需要调试 C++ 时，执行 `.\AntEditor.cmd --generate-only` 只生成工程，再打开 `out\build\windows-vs2026\AntEngine.slnx`。选择 **RelWithDebInfo / x64**，使用 **AntEditor** 作为启动项目。不要手改生成的工程文件。

## 输出和打包

| 内容 | 当前路径 |
|---|---|
| 编辑器 | `out\build\windows-vs2026\programs\AntEditor\RelWithDebInfo\AntEditor.exe` |
| 导入器 | `out\build\windows-vs2026\programs\AntImport\RelWithDebInfo\AntImport.exe` |
| 打包工具、运行时 | `out\build\windows-vs2026\RuntimeTools\RelWithDebInfo\` 中的 `AntCook.exe`、`AntRuntime.exe` |

在编辑器中用 **Ctrl+S** 保存，用 **Play → Play in Viewport** 在视口中试玩。对于普通项目，需要独立目录时可用编辑器的打包命令。下面用仓库自带的 [Gallery](../Samples/Phase2Gallery/README.md) 演示。先建父目录，`Stage` 由打包器创建。再次打包时指定新的目标目录。

```powershell
New-Item -ItemType Directory -Force .\out\Gallery | Out-Null
.\AntEditor.cmd --project=Samples\Phase2Gallery\Gallery.antproject --stage=out\Gallery\Stage
if ($LASTEXITCODE -ne 0) { throw 'Gallery 打包失败' }
.\out\Gallery\Stage\AntRuntime.exe
```

使用自己的工程时替换描述文件和输出位置，路径有空格时用双引号包住整个参数。**桤木溪**有专用素材导入和打包脚本，按[桤木溪教程](../Samples/AlderCreek/README.md)操作。

## 常见问题

- **找不到编译器或生成器**　用 Visual Studio Installer 核对 C++ 工具集、SDK 和 CMake 组件。`AntEditor.cmd` 优先使用当前会话的 `ANT_CMAKE`，其次查找 Visual Studio 随附的 CMake，最后尝试 PATH 上的 `cmake.exe`。确需指定时，把 `$env:ANT_CMAKE` 设为本机 `cmake.exe` 的完整路径，仅在当前终端生效。
- **双击后窗口消失**　在仓库根目录运行 `.\AntEditor.cmd --build-only`，从控制台首条编译错误开始排查。打开工程要选 `.antproject`，不能只选项目目录。
- **打包提示目标目录无效**　检查父目录是否存在、是否可写，以及目标子目录是否已经被占用。保留原目录，另取新名称。
- **脚本找不到工具**　确认同一个源码目录的 `--build-only` 已成功，检查上表中的配置子目录。运行 Python 脚本时使用示例说明中的解释器和完整参数。
