# AntEngine 地形路线图

桤木溪首版已把常驻谷地 `district.horizon.foothills` 和随区域装卸的住宅坡地 `district.homes.terrain` 接入原生高度场碰撞，当前地貌继续由原 Blender 网格显示。长期让同一份地形数据驱动渲染、碰撞和编辑。P0 的本机结果见[野地通行与帧耗实测](alder-creek-terrain-performance.md)，P1–P4 为后续开发计划。

## 当前 AntEngine 接入点

- 常驻谷地覆盖 392 × 372 米。按 Blender X/Y 顺序分别有 137 × 132 个高度样本，住宅坡地为 67 × 89。提取器使用已发布 GLB 的实际顶点、变换及每格三角形分割，转换为引擎轴序后写入两份 `.antheight` 资源。路缘、台阶与挡墙仍有独立碰撞。[谷地源网格](G:/AntEngine/Samples/AlderCreek/SourceArt/Districts/Foothills.py:77) · [坡地源网格](G:/AntEngine/Samples/AlderCreek/SourceArt/Districts/Hillside.py:441) · [高度场提取](G:/AntEngine/Samples/AlderCreek/TownTerrain.py:140)
- `HeightfieldColliderComponent` 与盒体一同参加正常的 `Raycast`、胶囊扫掠和角色接地查询。资产可经关卡或 Prefab 绑定，区域退出后释放句柄。Cedar Heights 在角色到达坡脚前装入，谷地始终驻留。[原生碰撞组件](G:/AntEngine/engine/Runtime/Scene/Public/HeightfieldColliderComponent.h) · [射线查询](G:/AntEngine/engine/Runtime/GameFramework/Private/GameplayQueries.cpp:611) · [胶囊扫掠](G:/AntEngine/engine/Runtime/GameFramework/Private/GameplayQueries.cpp:670) · [区域撤回](G:/AntEngine/engine/Runtime/GameFramework/Private/GameInstanceRegions.cpp:217)
- 类型化资产从 `AssetType`、`AssetManager`、`AssetSerializer` 和 `RuntimePackage` 接入现有导入与打包链。无界面编辑沿用 `AntEditor --scene-commands` 的预览和版本前置条件，实际玩家通行沿用 `AntRuntime --walk-route`。材质和大地形优化可评估当前的虚拟纹理与虚拟几何数据。 [AssetType.h](G:/AntEngine/engine/Runtime/Asset/Public/AssetType.h:11) · [AssetManager.h](G:/AntEngine/engine/Runtime/Asset/Public/AssetManager.h:32) · [AssetSerializer.h](G:/AntEngine/engine/Runtime/Serialization/Public/AssetSerializer.h:11) · [RuntimePackage.h](G:/AntEngine/engine/Runtime/GameFramework/Public/RuntimePackage.h:69) · [命令行编辑与玩家路线](G:/AntEngine/docs/architecture/editor-command-line.md:128) · [VirtualAsset.h](G:/AntEngine/engine/Runtime/Asset/Public/VirtualAsset.h:26)

## UE 5.8.3 源码参考

源码核对使用本机 UE 5.8.3 的 `release` 检出 `396c9f059903aed5fec78ecd3d437a40c6415368`。Epic 的技术指南说明了组件共边采样和子区块 LOD，碰撞指南说明了每组件可独立设置简单与复杂碰撞精度。[本机版本](D:/Epic/ue5/UE_5.8/UnrealEngine/Engine/Build/Build.version:2) · [Epic 地形技术指南](https://dev.epicgames.com/documentation/unreal-engine/landscape-technical-guide-in-unreal-engine?lang=en-US) · [Epic 地形碰撞指南](https://dev.epicgames.com/documentation/unreal-engine/landscape-collision-guide-in-unreal-engine?lang=en-US)

| 机制 | 源码中的行为 |
| --- | --- |
| Landscape → Proxy → Component → Subsection | `ALandscape`、`ALandscapeStreamingProxy` 都继承 `ALandscapeProxy`，后者继承 `APartitionActor`。`ULandscapeComponent` 记录地形网格起点、组件与子区块尺寸，要求 `SubsectionSizeQuads + 1` 为 2 的幂。导入按 `GetSectionBase()` 加子区块坐标读取全局样本，子区块和组件在各自纹理位置重复写入共边高度。UE 以 16 位中值 `32768` 为零，纹理的 R/G 存高度高低字节。 [Landscape.h](D:/Epic/ue5/UE_5.8/UnrealEngine/Engine/Source/Runtime/Landscape/Classes/Landscape.h:276) · [LandscapeProxy.h](D:/Epic/ue5/UE_5.8/UnrealEngine/Engine/Source/Runtime/Landscape/Classes/LandscapeProxy.h:450) · [LandscapeStreamingProxy.h](D:/Epic/ue5/UE_5.8/UnrealEngine/Engine/Source/Runtime/Landscape/Classes/LandscapeStreamingProxy.h:20) · [LandscapeComponent.h](D:/Epic/ue5/UE_5.8/UnrealEngine/Engine/Source/Runtime/Landscape/Classes/LandscapeComponent.h:445) · [Import 写入高度](D:/Epic/ue5/UE_5.8/UnrealEngine/Engine/Source/Runtime/Landscape/Private/LandscapeEdit.cpp:3548) · [GetLocalHeight](D:/Epic/ue5/UE_5.8/UnrealEngine/Engine/Source/Runtime/Landscape/Public/LandscapeDataAccess.h:27) |
| 高度 mip 与 LOD 接缝 | `GenerateHeightmapMips` 按子区块生成高度 mip，可按受影响矩形更新。渲染端同一条边取双方 LOD 的较粗值，靠近边界时过渡到该值，再用当前和下一 mip 的采样渐变顶点位置和法线。可用 LOD 同时受高度贴图驻留 mip 的限制。 [GenerateHeightmapMips](D:/Epic/ue5/UE_5.8/UnrealEngine/Engine/Source/Runtime/Landscape/Private/LandscapeEdit.cpp:2300) · [CalcLOD](D:/Epic/ue5/UE_5.8/UnrealEngine/Engine/Shaders/Private/LandscapeVertexFactory.ush:98) · [顶点渐变](D:/Epic/ue5/UE_5.8/UnrealEngine/Engine/Shaders/Private/LandscapeVertexFactory.ush:655) · [驻留 mip](D:/Epic/ue5/UE_5.8/UnrealEngine/Engine/Source/Runtime/Landscape/Private/LandscapeRender.cpp:1575) |
| 烘焙、Chaos 查询和物理材质 | `UpdateCollisionHeightData` 接收常规和可选简化碰撞 mip，`UpdateCollisionLayerData` 更新碰撞层。烘焙生成一个常规、可选一个简化的 Chaos 高度场，运行期 `CreateCollisionObject` 读取烘焙数据。物理材质可由渲染物理材质索引或主导权重层确定，也可使用默认材质。可见性洞用 `uint8` 最大值编码，Chaos 在碰撞查询中跳过对应格子。`FHeightField` 提供射线、胶囊扫掠和重叠。 [更新高度](D:/Epic/ue5/UE_5.8/UnrealEngine/Engine/Source/Runtime/Landscape/Private/LandscapeEdit.cpp:1515) · [更新碰撞层](D:/Epic/ue5/UE_5.8/UnrealEngine/Engine/Source/Runtime/Landscape/Private/LandscapeEdit.cpp:1910) · [材质与洞](D:/Epic/ue5/UE_5.8/UnrealEngine/Engine/Source/Runtime/Landscape/Private/LandscapeCollision.cpp:1268) · [烘焙序列化](D:/Epic/ue5/UE_5.8/UnrealEngine/Engine/Source/Runtime/Landscape/Private/LandscapeCollision.cpp:1332) · [加载](D:/Epic/ue5/UE_5.8/UnrealEngine/Engine/Source/Runtime/Landscape/Private/LandscapeCollision.cpp:997) · [射线过滤](D:/Epic/ue5/UE_5.8/UnrealEngine/Engine/Source/Runtime/Experimental/Chaos/Private/Chaos/HeightField.cpp:83) · [Raycast](D:/Epic/ue5/UE_5.8/UnrealEngine/Engine/Source/Runtime/Experimental/Chaos/Private/Chaos/HeightField.cpp:1590) · [胶囊重叠](D:/Epic/ue5/UE_5.8/UnrealEngine/Engine/Source/Runtime/Experimental/Chaos/Private/Chaos/HeightField.cpp:2122) · [胶囊扫掠](D:/Epic/ue5/UE_5.8/UnrealEngine/Engine/Source/Runtime/Experimental/Chaos/Private/Chaos/HeightField.cpp:2190) |
| 分区与驻留 | `FLandscapeConfigHelper` 依据区块坐标和 `LandscapeGuid` 创建或查找 `ALandscapeStreamingProxy`，按每格组件数配置代理分组。运行期 World Partition 依据流送源计算 Cell 的加载、激活与卸载。代理分组、Cell 激活和高度 mip 驻留是三个不同粒度。 [LandscapeConfigHelper.cpp](D:/Epic/ue5/UE_5.8/UnrealEngine/Engine/Source/Runtime/Landscape/Private/LandscapeConfigHelper.cpp:53) · [ChangeGridSize](D:/Epic/ue5/UE_5.8/UnrealEngine/Engine/Source/Runtime/Landscape/Private/LandscapeConfigHelper.cpp:96) · [WorldPartitionStreamingPolicy.cpp](D:/Epic/ue5/UE_5.8/UnrealEngine/Engine/Source/Runtime/Engine/Private/WorldPartition/WorldPartitionStreamingPolicy.cpp:424) · [Cell 状态更新](D:/Epic/ue5/UE_5.8/UnrealEngine/Engine/Source/Runtime/Engine/Private/WorldPartition/WorldPartitionStreamingPolicy.cpp:627) |
| 非破坏编辑与可选渲染 | 编辑层有持久层和程序层，笔刷声明对高度、权重或可见性的影响。合并可按区域选择性更新高度和权重，写回高度图时重建重复边界。地形可向 Runtime Virtual Texture 绘制固定网格，也可从组件异步构建独立 Nanite 表示并生成边裙。 [LandscapeEditLayer.h](D:/Epic/ue5/UE_5.8/UnrealEngine/Engine/Source/Runtime/Landscape/Classes/LandscapeEditLayer.h:382) · [笔刷接口](D:/Epic/ue5/UE_5.8/UnrealEngine/Engine/Source/Runtime/Landscape/Public/LandscapeBlueprintBrushBase.h:140) · [重建重复边界](D:/Epic/ue5/UE_5.8/UnrealEngine/Engine/Source/Runtime/Landscape/Private/LandscapeEditLayers.cpp:4571) · [选择性高度合并](D:/Epic/ue5/UE_5.8/UnrealEngine/Engine/Source/Runtime/Landscape/Private/LandscapeEditLayers.cpp:7058) · [选择性权重合并](D:/Epic/ue5/UE_5.8/UnrealEngine/Engine/Source/Runtime/Landscape/Private/LandscapeEditLayers.cpp:7117) · [RVT 提交](D:/Epic/ue5/UE_5.8/UnrealEngine/Engine/Source/Runtime/Landscape/Private/LandscapeRender.cpp:2501) · [Nanite 构建](D:/Epic/ue5/UE_5.8/UnrealEngine/Engine/Source/Runtime/Landscape/Private/LandscapeNaniteComponent.cpp:230) · [Nanite 边裙](D:/Epic/ue5/UE_5.8/UnrealEngine/Engine/Source/Runtime/Landscape/Private/LandscapeNaniteComponent.cpp:331) |

## AntEngine 分期与验收

### P0 · 类型化高度数据与 Alder Creek 碰撞

首版 `.antheight` 记录行主序 `uint16` 样本、顶点宽高、XY 原点和步距、Z 基值与量化步长、逐格对角线和洞标志。解码会验证尺寸乘法、样本数、有限值和有效范围。无界面可从规则源网格重复产出同一资产。原生碰撞组件加载包内高度场，射线和胶囊与已有阻挡形状统一参加最近命中判定。格内按原对角线做三角形查询，用命中面法线驱动坡度判断。桤木溪在有限地形四边设置了边界阻挡。

**验收**　连续两次导入与 Cook 的地形负载哈希相同。逐顶点和固定格内探针与源三角面比较，最大 Z 误差不超过半个量化步长加 `1e-5 m` 的数值容差。检查对角线、边界、负高、斜坡、掠过及范围外无命中。阶段产物须从暂存包正常加载并跑通原坡地上行、下行和坡地与原道路交接的路线，报告命中来源、接地、穿透和抖动。按变更前的固定机位核对原网格画面。

### P1 · 分块数据、烘焙和专用地形渲染

在 P0 坐标约定上将一份地形资产分为区块组件，区域组织组件的发布，每个组件可含若干渲染子区块。以全局整数网格采样为权威，生成每块 `N+1` 顶点边界副本和法线采样外圈，沿共享边用相同输入和规则生成各级高度与法线。矩形源图的尾端区块携带有效范围。每块独立做剔除、绘制和碰撞宽相。先用共享规则网格和接缝索引实现专用渲染，限定相邻级差为一，再引入随相机和 mip 驻留变化的平滑过渡。碰撞分辨率由包清单决定，绘制 LOD 切换时保持稳定。版本化的烘焙身份覆盖源哈希、块坐标、量化、网格拓扑和派生格式，运行期加载已烘焙块。

**验收**　在至少 4 × 4 区块上覆盖平坡、尖脊和四块交点，各级共享样本逐字节一致。固定视图遍历相邻 LOD 组合与过渡帧，接缝像素中背景漏出数为零，越过区块边界的胶囊路径连续接地。记录 LOD、绘制块数、内存占用和 CPU/GPU 帧耗，与相同覆盖范围的原网格比较后固定可复测预算。

### P2 · 区域驻留、物理材质和洞

在 P1 分块和现有区域发布上按玩家及相机位置管理请求、解码、激活与撤回。每块用稳定地形 ID 和块坐标定位，近端碰撞优先，远处渲染可用粗 mip，玩家进入前完成必要的碰撞发布。按同一修订发布碰撞和可见性，离开后按滞回距离回收资源，撤回时处理正在排队和仍被查询的旧版本。碰撞烘焙增加物理材质表与独立格洞掩码，支持高度、法线、命中格和材质查询。先固定单一碰撞分辨率，远距查询切实需要更大覆盖时再评估简化碰撞。洞边的简化规则必须保持近区可通行性。

**验收**　16 × 16 区块夹具完成 100 次跨界往返和重载。固定路线每次全部到达，合法地形接缝无落空，未驻留返回显式状态，注入取消或损坏块后无无效句柄或错误代碰撞发布，停稳后的驻留内存回到预算内且循环无持续增长。对统一夹具验证射线、胶囊扫掠和重叠的洞内、洞边与实地命中，物理材质 ID 与 Cook 前的预期相同。

### P3 · 非破坏高度与权重编辑

沿用 `EditorSceneDocument` 事务，从保存的基础高度开始，按稳定顺序合并带独立 ID 的稀疏编辑层。先提供抬高、压平和材质权重绘制，再扩展平滑、程序印章和样条。高度、权重和可见性采用明确的混合与舍入规则。每次笔刷只重新生成影响矩形、相邻边界、各级 mip 与发生变化的碰撞。预览、提交、撤销和重做都调用同一个确定性 CPU 合成入口，异步作业携带来源修订。新增无界面命令以资产 ID 和整数格坐标定位，支持预览、带版本前置条件的提交、区域导出和查询。JSON 返回修订、影响矩形、区块、负载哈希、命中结果和失败原因，供 CI 与 AI 调用。

**验收**　对跨四块边界的同一笔刷批次，编辑器操作和无界面重放生成等价负载。撤销、重做和重新打开后的高度、权重及洞掩码哈希分别与目标状态一致。陈旧修订返回冲突，提交过程中失败时整批回滚。保存和重 Cook 后暂存包查询及路线与预览一致。导出再导入保留端序、样本方向和量化，增量烘焙输出与全量重算逐块一致。

### P4 · 按测量引入材质页和虚拟几何

在基础材质层、地形渲染和分块驻留稳定后，按场景收益接入虚拟纹理页。需要地表绘制结果供其他表面采样时，再单独评估类似 RVT 的实时写页。虚拟几何作为同一权威地形的可选派生产物，先证明与规则网格同样的覆盖、洞边和阴影表现。以头两个阶段测得的瓶颈决定两项的次序，碰撞和无界面作者能力可以先独立交付。

**验收**　同一烘焙、固定相机路线和分辨率下，记录开启前后的 GPU 帧耗 P95、驻留峰值、页缺失、边界像素与视觉误差。只有通过通常路线与压力路线的成本、画质门槛才默认启用。
