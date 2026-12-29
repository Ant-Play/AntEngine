# 检修站美术源文件

正常使用请按[检修站教程](../README.md)从根目录的 `AntEditor.cmd` 打开工程。仓库已经包含可编辑的场景和原生资产。

- [StationKit.gltf](StationKit.gltf) 包含十二个设备模型，使用 `extras.antId` 维持重导入时的对象身份。保留与它配套的外部二进制数据和纹理。
- [Technician.glb](Technician.glb) 是 T-07 机器人，附带十一关节蒙皮和 `Idle`、`Service Walk` 动画。
- [StationEnvironment.png](StationEnvironment.png) 是 512 × 256 的线性全景环境贴图，导入时使用线性颜色。

[BakeSourceArt.py](../Tools/BakeSourceArt.py) 生成原始模型和纹理，[AssembleStation.py](../Tools/AssembleStation.py) 负责导入和组装场景。这些维护工具会写入源资产或场景，需要重建时先在独立副本上工作。具体格式限制见[资源导入参考](../../../docs/architecture/content-import.md)。
