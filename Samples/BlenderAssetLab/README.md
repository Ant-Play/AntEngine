# Blender 美术资产实验室

用仓库自带的 [PressureRegulator.blend](SourceArt/PressureRegulator.blend) 练习从 Blender 导出、导入原生资产和重导入。调压阀包含阀体、紧固件、手轮和压力表。无需运行 `Setup.bat`。

![调压阀在 AntEngine 中的画面](preview.png)

## 生成并打开工程

按[构建指南](../../docs/build.md)准备 Windows 工具链，安装 Python 3.11 或更新版本和 Blender。示例使用 Blender 5.3。这里的工程由 [BuildLab.py](BuildLab.py) 生成。请在仓库根目录的 PowerShell 中运行，提示时输入本机 `blender.exe` 的完整路径。

```powershell
.\AntEditor.cmd --build-only
if ($LASTEXITCODE -ne 0) { throw '编辑器工具构建失败' }
$blender = Read-Host '请输入 blender.exe 的完整路径，不加引号'
python -B .\Samples\BlenderAssetLab\BuildLab.py --blender "$blender" --tools .\out\build\windows-vs2026 --work .\out\BlenderAssetLab
if ($LASTEXITCODE -ne 0) { throw '调压阀导入失败' }
.\AntEditor.cmd
```

在项目选择界面点击 **Open Project → Browse...**，选择 `out\BlenderAssetLab\Project\BlenderAssetLab.antproject`，再点击 **Open project**。在检视场景中查看模型、材质和预制体。

脚本同时输出 JSON。字段 `Project` 是工程文件，`Stage` 是本次游戏包，`BlenderReceipt` 是导出记录。需要查看独立运行结果时，在 `Stage` 指向的目录启动 `AntRuntime.exe`。

## 修改后重新导入

在 Blender 中编辑 `Export` 集合并保存。保留部件和材质已有的 `antId`，新增独立对象应使用新的标识。在编辑器中保存并关闭工程，使用同一个 `--work` 再运行上面的 Python 命令，之后由根目录的 `AntEditor.cmd` 重新打开工程。脚本会更新导入组并生成新的运行目录，已创建的检视场景和预制体可继续编辑。

处理自己的模型时，先在项目选择界面用 **New Project** 创建工程。可通过 **Asset Browser → Import...** 导入导出的 glTF 或 GLB。自动化管线参见 [Blender 导出脚本](../../programs/AntImport/Blender/ExportToAnt.py)和[格式与身份规则](../../docs/architecture/content-import.md)。
