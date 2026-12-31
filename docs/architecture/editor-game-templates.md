# 游戏工程模板与关卡编辑器

AntEditor 的项目浏览器提供 Blank、First Person、Third Person 三个模板，进入项目后打开同一份可编辑启动关卡。操作步骤和界面截图见 [README](../../README.md#创建第一个项目)。命令行建项示例见 [编辑器命令](editor-command-line.md#start-a-project)。

## UE 5.9 的参考范围

对照的是本机 UE 5.9.0 源码 `3eff67728f3a`。下表路径从 UnrealEngine 目录算起。AntEngine 使用自己的场景格式、C# 组件、模型、动画、材质和渲染截图。

| 参考行为 | 主要源码位置 | AntEngine 的实现 |
|---|---|---|
| [项目浏览器](https://dev.epicgames.com/documentation/en-us/unreal-engine/creating-a-new-project-in-unreal-engine) | `Engine/Source/Editor/GameProjectGeneration/Private/SProjectDialog.cpp`、`SProjectBrowser.cpp`、`GameProjectUtils.cpp` | 新建、最近项目、打开文件共用一套入口。选择游戏模板后预览内容，确认工程名和目录。 |
| 空项目和初始关卡 | `Templates/TP_Blank/Config/DefaultEngine.ini` | Blank 放置一台相机、方向光和带 HDR 环境的天空光。编辑网格和基础形状不会作为模型自动放进关卡。 |
| [第三人称模板](https://dev.epicgames.com/documentation/en-us/unreal-engine/third-person-template-in-unreal-engine) | `Templates/TP_ThirdPerson/Source/TP_ThirdPerson/TP_ThirdPersonCharacter.cpp`、`Templates/TP_ThirdPerson/Config/DefaultEngine.ini` | 相机朝向决定行进方向，角色朝移动方向转身。跟随相机受障碍物约束。编辑、试玩、打包共用启动关卡。 |
| [关卡编辑器](https://dev.epicgames.com/documentation/en-us/unreal-engine/unreal-editor-interface) | `Engine/Source/Editor/LevelEditor/Private/SLevelEditor.cpp`、`LevelEditorToolBar.cpp` | 上方工具栏管理编辑与播放，中间视口，右侧层级和属性，底部资源与日志。可拖动面板，在 Window 菜单中恢复默认布局。 |

### 把另存的关卡设为启动关卡

1. 按 **Ctrl+Shift+S** 另存关卡。新文件会获得独立的场景和对象 ID，原场景的玩法绑定仍然有效。
2. 对于 First Person 或 Third Person，打开 **Play → Player and Camera**。在新场景选玩家和相机，两个角色要分开指定。可以保留原来的移动参数。镜头跟随距离为 0 时使用第一人称视角。
3. 保存控制参数。工程包含 HUD 配置时，**Save controls and HUD** 会为新关卡补一条标题和目标记录，保留旧关卡记录。按 **F5** 试玩后停止。
4. 点击工程名 → **Set current as default**。Blank 可在保存关卡后直接执行这一步。启动路径写入 `.antproject`，默认打包也使用它。明确指定关卡的打包命令仍优先使用命令行选项。

界面可编辑项目目录内的第 2 版玩法配置。旧项目的脚本、任务目标、过场、音频和自定义绑定需要按其项目结构单独维护。详见[关卡制作指南](level-editor-redesign.md)。

当前覆盖 Windows 桌面游戏。脚本使用 C#，首轮没有引入蓝图、平台选择、画质预设向导或其他行业的模板分类。

## 工程创建和文件归属

- [模板索引](../../engine/Editor/AntEditor/Public/EditorGameTemplate.h) 定义稳定的命令行键和名称。图形界面初始选中 Third Person。命令行省略 `--template` 时保持 Blank。
- [工程生成器](../../engine/Editor/AntEditor/Private/GameProjectTemplates.cpp) 创建独立的场景与对象标识，序列化前检查场景，写出配置时把相机和玩家绑定到本工程的对象。资源标识在模板中固定，方便材质依赖解析。工程之间没有共享的可写资源。
- [工程服务](../../engine/Runtime/Project/Private/ProjectContext.cpp) 在目标目录旁准备文件，目标目录必须不存在或为空。已有空目录按顶层项发布，以工程描述文件作为最后一步。创建失败时清理由本次操作准备的文件。
- [模板素材](../../Templates/Games/) 在构建时复制到编辑器旁。模型、骨骼、动画和材质由[几何生成脚本](../../tools/generate_starter_meshes.py) 制作。[表面生成脚本](../../tools/generate_starter_surfaces.py) 使用 NumPy 生成混凝土、金属、防滑地面和预滤波 HDR 环境。两个预览图是 1920 × 1080 的二进制 PPM。建项不调用网络、Blender 或 Python。
- 最近列表保存在编辑器程序旁的 `Saved/RecentProjects.txt`，最多 12 条。移除条目只修改列表。无窗口命令与后台渲染测试不写入个人历史。

## 桌面渲染与灯光

UE 5.9 本机的 `Templates/TP_ThirdPerson/Config/DefaultEngine.ini` 在项目层选择动态 GI、反射、网格距离场和虚拟阴影。可对照 Epic 的 [Lumen 文档](https://dev.epicgames.com/documentation/en-us/unreal-engine/lumen-global-illumination-and-reflections-in-unreal-engine) 和 [虚拟阴影文档](https://dev.epicgames.com/documentation/en-us/unreal-engine/virtual-shadow-maps-in-unreal-engine)。

AntEngine 的三个新工程在 `Config/Rendering.json` 选择 `"Profile": "Desktop"`。[渲染设置解析器](../../engine/Runtime/Renderer/Private/ProjectRenderSettings.cpp) 先加载这个配置，再应用工程的显式覆盖项。预设启用探针漫反射 GI、二次反弹、屏幕空间漫反射和反射、虚拟阴影、环境光遮蔽、接触阴影、时域抗锯齿与摄影机后处理。编辑器读取工程配置，打包流程把同一文件发布到 `Game/rendering.json`。

- **Scene** 读取关卡中太阳的方向、颜色、强度和天空光参数，适合编辑灯光。**Dusk** 用固定光线方向和天空色调预览傍晚。按 **F6** 切换，或点击视口左上方的太阳图标选择。菜单可单独预览各效果，点击 **Reset** 恢复项目设置。**Ctrl+Shift+L** 打开[光照面板](editor-studio.md)，可以保存命名预设。
- 资源分页取决于素材。模板的桥体、近景岩石和地板模型使用 `VirtualGeometry` 标签，混凝土贴图使用 `VirtualTexture` 标签。空工程没有可见模型时，探针、阴影页和几何页可以为零。视口眼睛菜单中的 **Stats** 和 `--frame-report` 会报告每帧实际工作量。
- 可行走区域、障碍、护栏、近景岩石和高架桥使用三维模型，远山和云层烘焙在 2,048 × 1,024 的 HDR 环境中。第三人称角色有 16 个骨骼节点、独立的硬质护甲和四段动画。移动时的髋、膝和踝角由生成器在制作动画时求解。
- 用户已有工程保留原来配置。要试用桌面画质，在已有渲染配置中加入 `"Profile": "Desktop"`，保留 `"Version": 1`。旧文件中单独写明的开关优先于配置中的默认值。旧工程要在打包时携带该文件，应在 `.antcook` 中登记从 `Config/Rendering.json` 到 `Game/rendering.json` 的映射。重新打开工程后生效。选用配置不会替换模型、材质、灯光或地图。

## 修改自己的游戏

| 工程文件 | 可以修改的内容 |
|---|---|
| `Content/Scenes/Startup.antscene` | 在编辑器中移动平台、灯光、玩家及终点。可碰撞平台的模型和碰撞盒隶属于同一对象。 |
| `Content/Starter/` | 基础模型、训练场材质、第三人称角色及其 Idle、Walk、Run、Jump 动画。 |
| `Game/gameplay.json` | 角色行走与冲刺速度、跳跃初速、胶囊尺寸、相机距离、肩部偏移及转身速度。 |
| `Game/Starter.cs` | 角色根据移动距离及接地状态切换动画，终点触发器记圈、发送 LapCompleted 事件并显示提示。 |
| `Game/presentation.json` | 独立游戏的操作提示和准星。场景可省略环境声，音效列表为空且所有场景均未配置环境声时，运行时无需创建音频设备。 |
| `Config/Rendering.json` | 日光、天空、阴影和曝光。 |
| `<工程名>.antcook` | 参与构建的脚本和要发布的配置文件。 |

第一和第三人称使用 60 Hz 固定步长。跳跃在按下时只触发一次，冲刺需要持续按住。角色离地前后有短暂的输入宽限。第三人称用球形探测限制镜头距离，遇障碍立即收近，离开后逐步恢复。旧工程需要显式配置新动作。包含新动作的录制使用版本 2，旧版本录制仍可回放。

## 回归检查

- `AntEditorTests` 覆盖项目命名、最近列表、界面选项、打开和重新创建保护、添加组件与撤销、播放快捷键。
- `AntGameplayTests` 覆盖按键边沿、持续输入、焦点释放、旧版和新版录制。
- [AntGameTemplates](../../tests/Integration/VerifyGameTemplates.py) 在独立目录创建工程，检查两种人称的脚本编译、暂停、单步、恢复、停止后场景和磁盘状态。打包后跑完两跳路线，校验终点、贴墙相机、侧向转身和 30 / 60 / 120 Hz 的回放一致性。
- `AntGameTemplateRendering` 在独立目录建项，后台加载编辑器并打包两种人称。测试按实际 D3D12 帧的光照统计、渲染通道和资源页数判断效果是否执行，再用关闭多项效果的配置做反向检查。
- `AntEditorProjectBrowserSmoke` 和 `AntEditorProjectActivationSmoke` 以隐藏的 D3D12 窗口分别检查启动与进入关卡。
