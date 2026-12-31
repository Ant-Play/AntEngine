# AntEditor 的光照、材质和资源引用

从 **New project → Third Person** 新建项目，可以跟着下面的步骤检查训练场里的货箱、机甲和金属表面。无需安装展示场景。初次使用可先看[安装与建项](../../README.md#快速开始)。

## 给关卡做一套黄昏光照

![在关卡视口中比较黄昏预设](../images/ant-editor-lighting.png)

1. 点击工具栏 **Lighting**，或按 **Ctrl+Shift+L**。右侧两块面板切换为光照和环境，视口保持原有尺寸。点关闭按钮返回场景大纲与属性。
2. 从上方列表选择 **Dusk**。**F6** 循环切换可用的预设。新项目的 **Scene** 读取关卡中太阳和天空光的设置。想单独改变这套预设的太阳和天空，打开 **Override sun & sky**。
3. 在圆盘上拖太阳。中心表示天顶，外圈表示地平线。也可拖动 **Azimuth** 和 **Elevation** 调整角度。按住 **Ctrl** 点击数字可直接输入。环境面板中的 **Rotation** 控制环境贴图方向，与太阳方向单独调整。
4. 调整曝光、局部灯光强度和自发光强度。按住 **Compare** 可查看当前项目的默认效果，松开后返回预览。想放弃预览，用预设旁的复位按钮。
5. 点击保存图标，输入新名称。更新同名预设时勾选 **Replace this preset**。勾选 **Use as project default** 会改变重新打开项目和默认打包时的效果。覆盖已经是默认项的预设，也会改变启动效果。

**保存范围**　光照预设包含日光、天空、环境、曝光、局部光和自发光倍率。相机效果、环境光遮蔽、漫反射全局光照、虚拟阴影、抗锯齿和屏幕空间反射属于项目设置。只有勾选 **Also apply camera and quality to all presets** 才会随预设写入这些设置。配置保存在 `Config/Rendering.json`。**Ctrl+S** 在关卡中保存场景，不会顺带保存临时光照。

使用自建关卡时，先放置 **Sun** 和 **Sky Light**。预设可以覆盖已有灯光，无法替代场景中缺失的光源。旧项目要在游戏包里读取这些设置，需要在打包配置中把渲染文件映射到 `Game/rendering.json`。

## 单独检查关卡中的灯光

在 **Scene lights** 页按灯光名称或类型筛选。先用 **S** 单独查看一盏灯，再用 **M** 临时静音。两者都只改变预览。可以直接拖动行内的强度数字，或选中灯光后在下方调节颜色和范围。只读或隐藏的对象需先解锁并显示。

**Apply to level** 一次提交全部调过的灯光参数，**Ctrl+Z** 可整组回退。点 **Reset** 可清空临时设置。此页使用关卡的太阳和天空，切回 **Environment** 可再次检查项目预设。用 **F8** 固定画面后可在同一视口内拖动分隔线做对照。

## 创建与预览材质

双击可编辑基础材质，点击 **Graph** 进入节点编辑。右键材质选择 **Paint on meshes** 可以把它刷到场景物体上。具体操作见[编辑和刷涂材质](editor-production.md#编辑和刷涂材质)。

![材质球、灯光和贴图槽](../images/ant-editor-material.png)

- **制作新材质**　按 **Ctrl+Space**，选中目标目录，点击 **New** 输入材质名。编辑器会创建 `.antmat` 和对应的 `.antmeta`。已有材质也可以右键选择 **Create material instance...**，从父材质继承参数。
- **检查模型**　在内容抽屉中选中 `Kestrel`，按 **Space**。左键旋转，中键平移，滚轮缩放，**F** 重新取景。带骨骼的模型可以切换动画片段、调节播放速度或拖动时间轴查看动作。双击网格会直接在关卡中放置对象。
- **修改表面**　双击材质。预览视口有独立主光和地面，便于在关卡切换日景与黄昏后仍使用同一套检查条件。调整基础色、金属度、粗糙度或法线强度。展开 **Specular, clear coat & emission** 调整高光、清漆和自发光。
- **对照材质**　预览区可切换几何体，也能使用关卡中已选择的网格。按 **L** 查看材质在关卡中的实际使用位置，改动时按住 **B** 暂时切回磁盘版本。
- **替换贴图**　点贴图行右侧的箭头，搜索并选择纹理，或选 **None** 清空此槽。点击贴图行本身可检查原图。三个槽分别用于基础色、法线和打包的遮蔽／粗糙度／金属度。材质实例可用 **Inherit appearance** 恢复当前面板所支持参数的父级值。
- **判断影响范围**　未保存的材质调整仅在预览里可见。**Ctrl+Z** 和 **Ctrl+Y** 在本次预览中撤销与重做。**Revert** 回到上次保存的版本。**Ctrl+S** 或 **Save** 会影响所有使用该材质的对象。若只想改一部分物体，请创建实例并给它们指定该实例。导入器管理的只读材质需要从源文件更新。
- **检查纹理**　双击纹理，切换 RGBA 通道和 mip 层级，移动指针读取源像素。按 **1** 以原始像素比例检查，**Ctrl+单击** 固定样本。大图按可见区域加载细节，曝光调整不影响采样数值。按 **Esc** 返回关卡，**Browse** 回到资源所在目录。离开未保存的材质时可保存、放弃或取消。

## 追踪引用

![Bronze 的引用来源和依赖贴图](../images/ant-editor-references.png)

在内容浏览器右键 `Bronze` → **Reference Viewer**，或在选中资源后按 **Ctrl+Alt+R**。左侧是引用这个材质的资源，右侧是它依赖的纹理。点击节点改变中心资源。**Alt+←** 返回，**Alt+→** 前进，**Depth** 从直接引用扩展到四层。滚轮或下方按钮可翻页，输入名称可筛选列表。

**Edit → View saved level dependencies...** 从已保存的当前关卡开始。图中显示已登记的资源关系。保存编辑或重新扫描项目后再检查引用。未保存的改动、运行时拼出的路径和脚本动态加载的资源可能没有记录。持久 ID 丢失时，原路径上的其他资源不会被当作替代。多层视图按最短跳数汇总，悬停可看上一级来源。

## 截图与封面

项目浏览器会优先显示手动封面，没有手动封面时读取最近缓存的视口图。**F9** 导出视口 PNG 到工程的 `Saved/Screenshots`。**Ctrl+F9** 把当前取景写入 `Saved/Editor/ProjectCover.png`，替换本机最近项目列表中的预览图。截图不包含工具栏、属性面板和选中描边。书签和打开机位的设置见[关卡编辑](level-editor-redesign.md#机位和模拟)。

## 实现范围与对照

| 本机 UE 5.9 参考位置 | AntEditor 已覆盖的行为 | 当前边界 |
|---|---|---|
| `SLevelEditor::RestoreContentArea` | 关卡视口、大纲和属性常驻，按需显示内容与放置区域 | 命名工作区能恢复标准停靠比例、常用资源和视口设置。独立窗口和多屏坐标仍需手动调整 |
| `SSceneOutliner`、`SDetailsViewBase` | 多层目录、过滤、锁定、批量对齐与同类组件的公共属性编辑 | 重复组件存在歧义时不会强行配对 |
| `PostProcessSelectionOutline` | 选中轮廓独立于表面材质，主选和附加选区分色 | 目前三维选择与外轮廓针对网格，框选使用对象原点 |
| `FLevelEditorActionCallbacks::OnKeepSimulationChanges` | **K** 暂停、筛选并一次性保留模拟摆放 | 只保留原有关卡中可编辑动态刚体的变换 |
| `SAssetView`、`SReferenceViewer` | 模型和纹理查看、材质实例、资源依赖浏览 | 引用图按当前项目的资源注册表建立。可编辑 Actor 与相机关键帧。骨骼逐关节动画仍由外部工具制作。材质图支持参数求值与贴图绑定 |
| 项目默认地图和游戏模式 | 选择启动场景、绑定玩家与相机、调整镜头与移动 | 玩法来自项目自己的 C# 与配置。Blank 不附带玩家控制器。界面可编辑工程内的第 2 版玩法配置 |

### 回归入口

在启用测试的 Windows 构建目录运行 CTest。图形检查需要 D3D12 和可用的调试层，托管模板检查需要 .NET 10 SDK。下列示例使用已经编译测试程序的 RelWithDebInfo 构建目录。

```powershell
$env:DOTNET_ADD_GLOBAL_TOOLS_TO_PATH = "0"
ctest -C RelWithDebInfo --output-on-failure -R "^(AntEditorTests|AntEditorWorkspaceSession|AntEditorWorkspaceRendering|AntEditorGallery|AntEditorGameVariant)$"
```

- [工作区交互](../../tests/Editor/EditorWorkspaceSession.cpp) 通过独立 ImGui 上下文执行面板、输入、切换、撤销、重开和模拟。可用 `AntEditorWorkspaceSession.exe --cycles=4 --fps=30 --output=NewSession`，输出目录须为新目录。每轮 600 帧，时间统计是 CPU 工作耗时，不包含节拍等待和 GPU。
- [工作区渲染](../../tests/Integration/VerifyEditorWorkspace.py) 读回隐藏窗口画面，检查选区、灯光、摄像机与资源查看器切换。
- [独立展厅和玩法变体](../../tests/Integration/VerifyEditorGallery.py) 通过[编辑器接口](../../tests/Editor/EditorGallery.cpp)从头生成工程。展厅检查打包前后同分辨率图像。第三人称变体检查另存、独立绑定、编译、暂停、单步与独立运行时的移动。
