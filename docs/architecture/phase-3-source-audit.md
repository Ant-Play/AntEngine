# 从 M16 到实际制作的源码核对

2026-12-01。AntEngine 本地 `master` 为 `ab4fbfc49d86eaa0ad8061f68b6ad2be729ba6af`。参考库 `D:\Epic\ue5\UE_5.8\UnrealEngine` 的 HEAD 为 `396c9f059903aed5fec78ecd3d437a40c6415368`，精确标签 `5.8.3-release`，`Build.version` 为 5.8.3。下文 UE 链接指向该签出的具体函数。Ant 链接指向当前工程。Phase 2 路线图按含本地修订的工作副本阅读。[下一阶段制作计划](phase-3-production-roadmap.md)

## 哪些承诺已经兑现

| 层次 | 核对结果 |
| --- | --- |
| 原编号 | 总设计列出 M0–M8，Phase 2 增补 M9.0、M9–M16。主分支历史中有对应实现与收尾。M10 在 `88a21ef` 合入，M11–M16 在 `ab4fbfc` 合入。B → A → C 是长期方向，原路线图没有给 M16 之后排号。[总设计](../../docs/superpowers/specs/2026-05-13-antengine-architecture-design.md#L17) · [Phase 2 出口](../../docs/architecture/phase-2-roadmap.md#L1074) |
| 已交付的纵向路径 | AntEditor 创建场景和预制体、改材质、保存重开，AntCook 求依赖闭包并发布，AntRuntime 从外置目录载入并呈现。在上一轮记录中，Gallery 有 7 个 Actor、9 个资产、3 份脚本实例，RTX 5070 呈现 24 帧。Debug 的 68 项及优化版的 71 项通过，优化版 1 项完整内存探针按配置跳过。[M16 验收](../../docs/architecture/phase-2-closure.md#L5) |
| 原稿中延期的功能 | 总设计的 M8 写过 C# 组件原型，M8 收尾文档明确把真实宿主延期。M16 的 `IScriptBackend` 和打包字节码已工作，指令集有四项根变换操作。资料库里没有可以拿给玩法作者使用的 C# 组件工作流。[语言方向](../../docs/superpowers/specs/2026-05-13-antengine-architecture-design.md#L622) · [调整后的 M8 范围](../../docs/architecture/milestone-8-reflection-serialization-script-prototype.md#L647) · [现有指令集](../../engine/Runtime/Script/Public/ScriptProgram.h#L38) |
| 现有验证尚未覆盖的入口 | Phase 2 出口写了创建和打开工程。Gallery 测试先由 CMake 写出 `.antproject`，AntEditor 从它创建场景。`ProjectContext` 公开的是 `Open`。核对 GUI、编辑器命令与 Cook 入口后，普通用户从空目录新建工程这一项仍应补验。[测试预置工程](../../tests/Integration/VerifyPhase2Gallery.cmake#L23) · [公开工程入口](../../engine/Runtime/Project/Public/ProjectContext.h#L17) · [UE 工程生成入口](<D:/Epic/ue5/UE_5.8/UnrealEngine/Engine/Source/Editor/GameProjectGeneration/Private/GameProjectUtils.cpp:842>) |
| 运行时边界 | 发行包已验证相对路径、哈希、源工程改名后加载和无编辑器 DLL 导入。严格按路线图的导入器隔离要求，游戏仍构造 `AssetImporter`，以已验证的包内字节复用原生格式解码。静态链接进 EXE 的代码不会出现在 DLL 导入清单中。将 DCC 导入工具与轻量运行时解码器分开是后续工作。[原边界要求](../../docs/architecture/phase-2-roadmap.md#L1016) · [GameInstance 选择加载器](../../engine/Runtime/GameFramework/Private/GameInstance.cpp#L90) · [运行时注册实现](../../engine/Runtime/Serialization/Private/SceneAssetServices.cpp#L281) |

## 这次重新做的三组实验

使用 M16 保留的 RelWithDebInfo 编辑基准和 GPU 回读程序，以及从主目录构建的静态 CRT Release AntCook。机器为 Core Ultra 7 265K、RTX 5070、驱动 581.29。输入、输出和临时目录都在 G 盘。全量 CTest 的数字来自上一轮验收。本次重新运行的是以下实验。

### 编辑一份真实场景

每档启动三个独立进程。每个进程使用同一套文档入口执行打开、放置、删除、撤销、保存和重开。每个实例有两个组件。下表单位为毫秒，取三个进程的中位数。1,000 档的每次重开均校验 1,001 个实例和 100 处覆盖。[计时与校验入口](../../tests/Editor/PrefabAuthoringScale.cpp#L257)

| 初始实例数 | 打开 | 放置一个 | 删除一个 | 撤销删除 | 保存 | 重开 |
| ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| 10 | 6.48 | 3.37 | 2.90 | 3.75 | 24.89 | 6.68 |
| 100 | 60.11 | 28.77 | 26.47 | 35.62 | 59.47 | 56.67 |
| 1,000 | 780.83 | 407.38 | 394.30 | 491.63 | 595.44 | 760.06 |

现有历史会保存字节差异。一次正常编辑生成历史前，`Apply` 先复制 `*m_Snapshot`，跑整文档校验，再编码整份文档。部分属性已有就地更新快路，结构编辑仍可进入整世界发布。UE 的 `FTransaction::SaveObject` 会按持久对象引用查找当前事务里已有的记录，首次修改才保存对象。Ant 可以把事务粒度缩到受影响对象、附着边、预制体覆盖及资源引用，并在保存和迁移边界保留完整校验。[Ant 编辑路径](../../engine/Editor/AntEditor/Private/SceneDocumentTransactions.cpp#L262) · [现有历史差异](../../engine/Editor/AntEditor/Private/SceneDocumentTransactions.cpp#L222) · [UE 按对象登记事务](<D:/Epic/ue5/UE_5.8/UnrealEngine/Engine/Source/Editor/UnrealEd/Private/EditorTransaction.cpp:701>) · [UE 重放事务](<D:/Epic/ue5/UE_5.8/UnrealEngine/Engine/Source/Editor/UnrealEd/Private/EditorTransaction.cpp:814>)

### 改一项材质再 Cook

从同一个 Gallery 副本，用同一 Release 工具向三个全新目录发布。第一次耗时 71.58 ms，保持输入相同再打包耗时 52.89 ms，仅修改铜材质基色后耗时 52.74 ms。前两份清单哈希相同，第三份的九个资产里只有 `Metal.antmat` 的载荷哈希变化。三次都生成 13 个文件。每种条件各一次，操作系统文件缓存保持自然状态。证据说明输出稳定、依赖闭包小，九个小资产的耗时不能外推到真实内容库。源码中的 Cook 仍按访问到的资产读源文件并写入新 stage，没有为相同构建输入查找持久派生结果的步骤。[Cook 遍历与读源](../../programs/AntCook/src/Main.cpp#L354) · [写入 stage](../../programs/AntCook/src/Main.cpp#L312) · [本机逐次计时和哈希](<G:/AntEngine/out/phase3-research-20261201/audit-6_9k2k3t/results.json>)

### 移动一个镜头外的物体

用 AntEditor 的 `set-transform` 和 `save` 把第三个箱子的世界 X 从 17 改到 1700。复核两份场景的语义树，唯一差异是这个平移分量。摄像机、太阳、台面和镜头内的两个箱子完全相同。用同一份 AntCook 打包，再用同一个 GPU 回读程序绘制并比对 640 × 360 的 RGB 像素。基线连跑两次差异为零。远移后有 **3,023 个像素**变化，其中 2,545 个像素至少一个通道相差 24/255，最大差 54/255。两份输出均报告 3 个可见图元、4 个投影体、15,543 个青色像素和 8,458 个铜色像素，都会通过现有 Gallery 判定。

| 镜头外箱子 X = 17 | 镜头外箱子 X = 1700 |
| --- | --- |
| ![台面上有两个箱子的投影](../../Samples/Phase2Gallery/preview.png) | ![远移后近处台面上的投影消失](evidence/phase-3-shadow-x1700.png) |

`SceneDrawSubmission` 将所有图元的世界包围盒求并集，再用并集半径确定方向光正交投影和每个阴影纹素覆盖的世界尺寸。远处物体把整张阴影图拉大，近处接收面的有效精度下降。UE 分别判断阴影视图和投影体资格。Ant 的首个修复应从可见接收区和光照方向确定保守的投射范围，同时保留确实能向镜头内投影的镜头外遮挡物。直接沿用主相机可见列表会丢掉后一类阴影。[Ant 投影体枚举](../../engine/Runtime/Renderer/Private/SceneDrawSubmission.cpp#L62) · [投影半径与纹素尺度](../../engine/Runtime/Renderer/Private/SceneDrawSubmission.cpp#L74) · [现有颜色判定](../../tests/Integration/GalleryReadback.cpp#L90) · [UE 阴影主体判定](<D:/Epic/ue5/UE_5.8/UnrealEngine/Engine/Source/Runtime/Renderer/Private/ShadowSetup.cpp:2021>) · [本机像素差报告](<G:/AntEngine/out/phase3-research-20261201/audit-6_9k2k3t/shadow/comparison.json>)

## 两套引擎的关键边界

| 制作场景 | Ant 当前实际路径 | UE 5.8.3 的做法与对 Ant 的启发 |
| --- | --- | --- |
| 布景、选取、试玩 | 视口已有移动、旋转、缩放。先选中对象和轴，再用鼠标水平位移驱动数值，抬起时提交。Play 为当前已保存场景新建会话并启动 Cook 子进程。[视口拖动](../../engine/Editor/AntEditor/Private/ImGui/EditorViewportPanel.cpp#L280) · [Play 子进程](../../programs/AntEditor/src/AntEditorScenePlayback.h#L63) | `SetActiveTarget` 将变换代理与事务提供者相连。PIE 可以从编辑世界复制出单独的试玩世界。Ant 宜共用拾取、工具预览、一次提交和隔离试玩会话，正式 Stage 继续承担发行验收。[变换工具与事务](<D:/Epic/ue5/UE_5.8/UnrealEngine/Engine/Source/Runtime/InteractiveToolsFramework/Private/BaseGizmos/CombinedTransformGizmo.cpp:1328>) · [PIE 世界复制](<D:/Epic/ue5/UE_5.8/UnrealEngine/Engine/Source/Editor/UnrealEd/Private/PlayLevel.cpp:2313>) |
| 预制体与反射 | Prefab 格式明确限制为一个 Actor 及其组件，带模板对象映射和属性覆盖。组装由多个独立 Actor 构成的关卡片段，以及模板结构变化后的复杂覆盖迁移，属于下一层能力。[当前模板边界](../../engine/Runtime/Serialization/Private/PrefabDocument.cpp#L303) · [实例校验](../../engine/Editor/AntEditor/Private/PrefabCommands.cpp#L79) | UE 的组件实例数据有分阶段回放，关卡实例有另一个加载入口。Ant 可以先按稳定子对象 ID 重放组件覆盖，再根据样片需求单独设计小场景组合。[组件实例数据回放](<D:/Epic/ue5/UE_5.8/UnrealEngine/Engine/Source/Runtime/Engine/Private/ComponentInstanceDataCache.cpp:751>) · [关卡实例加载](<D:/Epic/ue5/UE_5.8/UnrealEngine/Engine/Source/Runtime/Engine/Private/LevelInstance/LevelInstanceSubsystem.cpp:210>) |
| 外部资产和重导入 | 默认导入器读 `.antmesh`、文本 RGBA8 的 `.anttex`。静态网格存位置、一个 UV、法线和一个索引数组。人工制作的 Gallery 资产避开了多材质槽、DCC 导出、切线和纹理降采样的问题。[默认格式](../../engine/Runtime/Asset/Private/AssetImporter.cpp#L180) · [纹理解码](../../engine/Runtime/Asset/Private/AssetImporter.cpp#L97) · [网格数据结构](../../engine/Runtime/Asset/Public/StaticMeshAsset.h#L26) | Interchange 将源格式翻译、通用处理策略和产物创建拆开，Registry 单独处理目录变化。Ant 可先接一种交换格式，独立保存导入设置、稳定子资产映射和来源。[glTF 翻译器](<D:/Epic/ue5/UE_5.8/UnrealEngine/Engine/Plugins/Interchange/Runtime/Source/Import/Private/Gltf/InterchangeGltfTranslator.cpp:500>) · [资产处理管线](<D:/Epic/ue5/UE_5.8/UnrealEngine/Engine/Plugins/Interchange/Runtime/Source/Pipelines/Private/InterchangeGenericAssetsPipeline.cpp:1238>) · [目录变更入口](<D:/Epic/ue5/UE_5.8/UnrealEngine/Engine/Source/Runtime/AssetRegistry/Private/AssetRegistry.cpp:8359>) |
| 派生数据、异步载入 | `LoadRegistry` 为清单中每个条目读文件、验版本并保留字节。`LoadAssets` 随即逐项加载并保存句柄。当前同一个闭包内的所有资源都参与启动。[读入包载荷](../../engine/Runtime/GameFramework/Private/GameInstance.cpp#L57) · [加载全清单](../../engine/Runtime/GameFramework/Private/GameInstance.cpp#L133) · [文件完整性检查](../../engine/Runtime/GameFramework/Private/RuntimePackage.cpp#L297) | DDC 的构建定义能引用输入哈希，发布阶段有单独的提交。流送句柄保存优先级、完成和取消回调，底层 I/O 接受分块请求。Ant 可分别拥有构建缓存、按需验证和主线程发布，保留显式的整包校验模式。[按输入定义构建](<D:/Epic/ue5/UE_5.8/UnrealEngine/Engine/Source/Developer/DerivedDataCache/Public/DerivedDataBuildDefinition.h:59>) · [提交包](<D:/Epic/ue5/UE_5.8/UnrealEngine/Engine/Source/Runtime/Core/Public/Serialization/PackageWriter.h:145>) · [资源请求](<D:/Epic/ue5/UE_5.8/UnrealEngine/Engine/Source/Runtime/Engine/Private/StreamableManager.cpp:1966>) · [分块 I/O](<D:/Epic/ue5/UE_5.8/UnrealEngine/Engine/Source/Runtime/Core/Public/IO/IoDispatcher.h:237>) |
| 玩家、碰撞、模拟和脚本寿命 | Win32 有键鼠消息，游戏帧把 `deltaSeconds` 交给 World。GeometryCore 已有空间索引。发行程序还缺项目可配置的动作映射、可控制角色和由世界持有的碰撞查询。脚本绑定在启动时记录组件指针，随后逐帧读取诊断。动态删除组件前须改为可失效句柄和注销机制。这是静态设计风险，现有 Gallery 没有运行中删除脚本的场景。[平台消息](../../engine/Runtime/Application/Private/Windows/WindowsApplication.cpp#L621) · [游戏帧入口](../../programs/AntRuntime/src/Main.cpp#L143) · [现有空间树](../../engine/Runtime/GeometryCore/Public/Spatial/DynamicAABBTree.h#L14) · [绑定建立](../../engine/Runtime/GameFramework/Private/GameInstance.cpp#L280) · [每帧读取绑定](../../engine/Runtime/GameFramework/Private/GameInstance.cpp#L289) | Enhanced Input 把物理输入映射成动作。World 按阶段推进，场景查询提供 Sweep，角色移动另行定义地面和移动策略。Ant 的第一步可以只是一个动作上下文、受控角色、胶囊扫掠和可回放固定步长。[输入映射](<D:/Epic/ue5/UE_5.8/UnrealEngine/Engine/Plugins/EnhancedInput/Source/EnhancedInput/Private/InputMappingContext.cpp:158>) · [World Tick 阶段](<D:/Epic/ue5/UE_5.8/UnrealEngine/Engine/Source/Runtime/Engine/Private/LevelTick.cpp:1750>) · [世界 Sweep](<D:/Epic/ue5/UE_5.8/UnrealEngine/Engine/Source/Runtime/Engine/Private/Collision/WorldCollision.cpp:162>) · [角色落地判断](<D:/Epic/ue5/UE_5.8/UnrealEngine/Engine/Source/Runtime/Engine/Private/Components/CharacterMovementComponent.cpp:7209>) |
| 渲染规模和帧诊断 | 10k 测试覆盖 NullRHI 下的增量同步、两视图剔除和可见对象解析。实际帧还要组装绘制包、声明图资源、编译和执行 RenderGraph、提交 GPU。打开帧报告时 `DumpJson` 还会取得一次编译结果。CPU 子流程的 p95 无法给出游戏的 GPU 帧时。[10k 计时边界](../../tests/Renderer/SceneScale.cpp#L237) · [实际帧](../../engine/Runtime/Renderer/Private/FirstLightRenderer.cpp#L554) · [帧报告](../../engine/Runtime/Renderer/Private/FirstLightRenderer.cpp#L714) · [图编译](../../engine/Runtime/RenderCore/Private/RenderGraphBuilder.cpp#L492) | UE 分开度量 RDG 编译、屏障处理、静态绘制命令缓存和 GPU 工作区间。Ant 应先得到 CPU/GPU 同帧时间线，再以实际内容决定实例合批、裁剪或缓存的优先级。[RDG 编译](<D:/Epic/ue5/UE_5.8/UnrealEngine/Engine/Source/Runtime/RenderCore/Private/RenderGraphBuilder.cpp:1327>) · [屏障编译](<D:/Epic/ue5/UE_5.8/UnrealEngine/Engine/Source/Runtime/RenderCore/Private/RenderGraphBuilder.cpp:3783>) · [静态绘制命令](<D:/Epic/ue5/UE_5.8/UnrealEngine/Engine/Source/Runtime/Renderer/Private/PrimitiveSceneInfo.cpp:583>) · [GPU 事件](<D:/Epic/ue5/UE_5.8/UnrealEngine/Engine/Source/Runtime/RHI/Private/GpuProfilerTrace.cpp:62>) |
| 材质、纹理与显示输出 | 有 GGX、法线/ORM、半球环境镜面和真实阴影。内建 shader 仍按 SM5.0 表编译，D3D12 纹理仅一层 mip，前向光源取一个方向光，色调映射与 sRGB 输出在材质像素阶段完成。[内建变体表](../../engine/Runtime/RenderCore/Private/ShaderArtifact.cpp#L79) · [纹理创建](../../engine/Runtime/RHI/Backends/D3D12RHI/Private/D3D12Texture.cpp#L547) · [前向光源选择](../../engine/Runtime/Renderer/Private/SceneRenderer.cpp#L400) · [像素输出](../../engine/Shaders/Private/BasePass.ash#L245) | UE 按能力走编译后端，把场景色作为独立色调映射 pass 的输入。Ant 宜先补 mip、线性 HDR 中间缓冲、曝光和可测的输出，再按内容增加局部光和环境贴图。[D3D 编译后端选择](<D:/Epic/ue5/UE_5.8/UnrealEngine/Engine/Source/Developer/Windows/ShaderFormatD3D/Private/D3DShaderCompiler.cpp:1521>) · [色调映射输入](<D:/Epic/ue5/UE_5.8/UnrealEngine/Engine/Source/Runtime/Renderer/Private/PostProcess/PostProcessTonemap.cpp:611>) |
| 人和 AI 共用的编辑接口 | JSON v1 有命令序号、反射属性、对象 ID、事务与退出码。命令分发和字段要求写在代码分支中。批次中已经保存的文件会保留，开放事务遇错才回滚。调用方仍缺统一的能力发现、预演和跨进程版本冲突回执。[当前命令协议](../../programs/AntEditor/src/AntEditorSceneCommands.cpp#L409) · [既有失败语义](editor-command-line.md) | UE 的事务、选取和操作对象有各自边界。Ant 可从同一命令定义生成帮助、机器 schema、参数校验和结构化错误，GUI 和 CLI 调同一服务。保留 v1 的既有批次语义，新协议明确原子操作的边界。[事务记录](<D:/Epic/ue5/UE_5.8/UnrealEngine/Engine/Source/Editor/UnrealEd/Private/EditorTransaction.cpp:701>) · [工具消费事务](<D:/Epic/ue5/UE_5.8/UnrealEngine/Engine/Source/Runtime/InteractiveToolsFramework/Private/BaseGizmos/CombinedTransformGizmo.cpp:1328>) |
| 一款可以交给别人玩的游戏 | 现阶段有静态网格、GameInstance、脚本事件和开发用 ImGui。当前运行时构建里尚无骨骼动画、游戏 HUD/音频与项目存档的完整制作链。[运行时模块](../../CMakeLists.txt#L41) · [脚本后端](../../engine/Runtime/Script/Public/ScriptBackend.h#L7) | UE 分离姿态求值、音频设备回调、玩家屏幕 UI 与异步存档。Ant 可用一名角色、一个声音事件、一页 HUD 和一次跨进程读档验收各自边界。[姿态更新](<D:/Epic/ue5/UE_5.8/UnrealEngine/Engine/Source/Runtime/Engine/Private/Components/SkeletalMeshComponent.cpp:1938>) · [混音回调](<D:/Epic/ue5/UE_5.8/UnrealEngine/Engine/Source/Runtime/AudioMixer/Private/AudioMixerDevice.cpp:1666>) · [玩家屏幕](<D:/Epic/ue5/UE_5.8/UnrealEngine/Engine/Source/Runtime/UMG/Private/UserWidget.cpp:1380>) · [存档入口](<D:/Epic/ue5/UE_5.8/UnrealEngine/Engine/Source/Runtime/Engine/Private/GameplayStatics.cpp:2403>) |

## 复测方式

1. 在 `RelWithDebInfo` 下构建 `AntPrefabAuthoringScale`，分别运行 `--instances 10`、`100`、`1000`，用 `--scratch` 指定项目盘的实验目录。每档三次独立进程，逐项取中位数。
2. 复制 Gallery，用同一 Release AntCook 向两个新 stage 发布。只在副本中将 `Metal.antmat` 基色红分量从 0.93869 改为 0.73869，发布第三份，按资产逻辑路径比较清单、文件完整性和载荷哈希。
3. 从原 Gallery 再取一份副本，按根组件平移查到 X=17 的实例，让 `AntEditor --scene-commands` 把它移至 `[1700,0,0.45]` 并保存。用 `AntGalleryReadback <stage> <output.ppm>` 捕获两份原场景和一份改动场景。比较 RGB 像素并单独核对视图计数。画面证据来自原生读取，PNG 为无损编码。

本轮逐项核对了上表的实现与实测入口。跨机器分发、完整帧预算、实际作者完成一关所需的时间，都需要在新的制作样片上建立基线。[后续预算与样片验收](phase-3-production-roadmap.md)
