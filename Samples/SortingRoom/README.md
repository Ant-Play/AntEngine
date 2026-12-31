# 包裹分拣室

在编辑器里查看一个带 C# 组件、预制体和持久引用的小项目。该示例使用仓库内的资源，无需运行 `Setup.bat`。

![分拣室中的操作台与游戏提示](preview.png)

## 准备并打开工程

安装[引擎构建环境](../../docs/build.md)、Python 3.11 或更新版本和 .NET 10 SDK。仓库中提供的是生成脚本和游戏逻辑，第一次要先组装工程。在仓库根目录打开 PowerShell，使用一个新的工作目录。

```powershell
.\AntEditor.cmd --build-only
if ($LASTEXITCODE -ne 0) { throw '编辑器构建失败' }
$editor = '.\out\build\windows-vs2026\programs\AntEditor\RelWithDebInfo\AntEditor.exe'
python -B .\Samples\SortingRoom\BuildRoom.py --editor "$editor" --work .\out\SortingRoom
if ($LASTEXITCODE -ne 0) { throw '分拣室工程生成失败' }
.\AntEditor.cmd
```

在项目选择界面选择 **Open Project → Browse...**，打开 `out\SortingRoom\Project\SortingRoom.antproject`。之后直接用根目录的 `AntEditor.cmd` 打开生成的工程。需要重新生成时换一个空工作目录，避免覆盖编辑成果。

## 编辑与试玩

在 **Scene Hierarchy** 选中 `Sorter A`，在 **Inspector** 查看 `Sorter` 组件。例如，把容量从 3 改为 5，将投递目标指向 `Destination B`，然后按 **Ctrl+S** 保存。[SortingComponents.cs](Game/SortingComponents.cs) 是生成时复制到工程中的脚本，修改已生成工程时请编辑其 `Game` 目录。

在仓库根目录打包，第一次使用下面的路径。再次打包时将两处 `Stage` 一起换成新的目录名。

```powershell
.\AntEditor.cmd --project=out\SortingRoom\Project\SortingRoom.antproject --stage=out\SortingRoom\Stage
if ($LASTEXITCODE -ne 0) { throw '分拣室打包失败' }
.\out\SortingRoom\Stage\AntRuntime.exe --save=out\SortingRoom\player.json
```

准星指向青色或橙色操作台时按 **E** 生成包裹。红色回收台可回收 A 台最近的包裹。下次使用同一存档路径并添加 `--resume` 即可续玩。
