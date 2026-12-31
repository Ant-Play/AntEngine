# Phase 2 Gallery · 预制体展台

这个小工程随源码提供，可用来熟悉层级、属性和预制体覆盖。无需运行 `Setup.bat`。

![展台上的青色和铜色箱子](preview.png)

## 在编辑器中查看

1. 按[快速开始](../../README.md#快速开始)准备工具，在仓库根目录双击 **`AntEditor.cmd`**。
2. 选择 **Open Project → Browse...**，选中 [Samples\Phase2Gallery\Gallery.antproject](Gallery.antproject)，点击 **Open project**。
3. 在 **Scene Hierarchy** 依次选择箱子，比较 **Inspector** 里的材质和预制体信息。三个实例共享同一预制体，其中一个将青色陶瓷材质覆盖为铜色，另一个在相机画面外。
4. 用 **Play → Play in Viewport** 试玩，再用 **Play → Stop** 返回编辑。保存场景用 **Ctrl+S**。

需要生成单独的运行目录时，按[构建指南中的 Gallery 打包示例](../../docs/build.md#输出和打包)操作。想了解场景是怎样构造的，可查看[创建命令](BuildGallery.json)。
