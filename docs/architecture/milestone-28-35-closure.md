# M28–M35 · 桤木溪与实时渲染

桤木溪是 AntEngine 的可编辑、可游玩的美式小镇。玩家能从 Orpheum 影院穿过主街进入 Redbird 餐馆，从送货巷登上 Cedar Heights 的屋顶，再沿另一侧人行道返回广场。午后和蓝调时刻共用同一组模型、材质、角色和区域。[可编辑工程](../../Samples/AlderCreek/AlderCreek.antproject) · [游览、制作和复测命令](../../Samples/AlderCreek/README.md)

当前玩家包为主街写实样板版。绿车、面包店和餐馆使用新表面与陈列，运行时启用局部阴影、时域抗锯齿、屏幕反射和改进的漫反射 GI。[玩家 ZIP](../../out/m28-m35/town/AlderCreek-Win64-06007a248a9e.zip) · [同机位对照](../../out/silver/accepted/2a0e68590ba4/index.html) · [实机测量和限制](alder-creek-silver.md)

前一版为九月集市版，更新了城镇、山坡、室内陈设、三位镇民和虚拟渲染路径。[便携 ZIP](../../out/m28-m35/town/AlderCreek-Win64-acf242a7b3e9.zip) · [九月集市实拍与测量](alder-creek-harvest.md) · [上一版车辆与高密度场景](alder-creek-coachwork.md) · [街区初次扩建](alder-creek-main-street.md) · [渲染技术对照](alder-creek-rendering-effects.md)

下面的里程碑测量对应 12 月 2 日的发行版本，包含当时的帧耗、页池和输入测量。[原版 ZIP](../../out/m28-m35/town/AlderCreek-Win64-9580013c222d.zip) · [原版测量结果](../../Samples/AlderCreek/Acceptance/RTX5070.json) · [原版本机总回执](../../out/m28-m35/verification.json)

![发行游戏中的影院、餐馆和三位镇民](../../Samples/AlderCreek/preview.png)

## 八个里程碑的落点

| 里程碑 | 可以在工程里做什么 | 本机验收方式 |
| --- | --- | --- |
| M28 · Blender 和材质 | 在 Blender 修改、重导有稳定 ID 的建筑、蒙皮和材质。glTF 的 MASK、双面、切线符号和色彩空间进入 Ant。材质实例可预演、覆盖、撤销与保存。 | 用 Printworks 的铁网实测正反面、缩小后的 mip 和阴影，再镜像模型核对切线。编辑器重新打开后继续使用原资产引用。[制作验收](../../Samples/AlderCreek/VerifyAuthoring.py) |
| M29 · 可编程渲染 | 项目能编译有反射绑定的图形和计算管线。渲染图按子资源和缓冲区范围追踪依赖，D3D12 用 fence 管理描述符、上传页与临时堆。 | 直方图、mip 生成、项目光栅 pass 做 GPU 回读。相同的三张临时纹理用独立资源、堆内放置、堆内别名运行，逐像素哈希一致。异质小镇另测录制缓存与不同内存策略。[项目 Shader 编译器](../../engine/Tools/ProjectShaderCompiler) · [堆测试](../../tests/RHI/D3D12TransientHeapTests.cpp) |
| M30 · 动态漫反射 GI | 世界空间探针从软件 BVH 追踪普通网格、移动门和角色，计算一次漫反射反弹。相机转走后，画外红板仍能给背光白墙染色。 | 同一场景在 Blender Cycles 输出 32 位线性 EXR，在 D3D12 输出线性诊断图，核对红板、绿板、关灯、挡板移开和挡板关闭。每个更新的探针发射 96 条主射线，小镇每帧预算 32 个探针。[参考工况](../../Samples/AlderCreek/SourceArt/Reference/README.md) |
| M31 · 调度、缓存和分区 | 分区可并存、单独激活、取消和卸载。存档保存分区和跨区引用。资产、项目 Shader 和 C# 有各自的派生缓存。AntCook 能生成、应用增量补丁。 | 从两个方向和屋顶冷进区，验证回收与取消。分别改贴图、公共 Shader 和托管代码，应用补丁后与完整新包逐文件核对，另测损坏数据和并发构建。[流送测试](../../tests/Integration/VerifyStreamingCook.py) · [托管与 Shader 补丁](../../tests/Integration/VerifyM31ManagedPatch.py) |
| M32 · 虚拟纹理 VT | 作者可标记纹理。Cook 生成带边界瓦片与常驻粗 mip，运行时读取 GPU 反馈，按容量上传或淘汰物理页。 | 在固定镜头和紧页池下观察缺页、粗级采样、折返后细节恢复，和全驻留参考比像素。基础着色与镂空投影都走实际页表。[GPU 证明](../../tests/Renderer/VirtualRenderingProof.cpp) |
| M33 · 虚拟阴影 VSM | 方向光使用有预算的深度页，复用静止阴影。移动门或改变投影资源会撤下过期映射。更新暂未轮到的区域使用本帧粗阴影。 | 同一投影物比较开关、移动前后、画外投影、跨页和紧页池。小镇设置 96 个物理页、每帧最多重绘 12 页。[方向光实现](../../engine/Runtime/Renderer/Private/VirtualShadowMap.cpp) |
| M34 · 虚拟几何 VG | 作者可标记高模静态网格。Cook 产生保留簇边界的多级几何和误差，GPU 选择细节并间接绘制，细页缺失时仍可画粗层级。 | 原生测试逐边比较不同层级的边界，并对真实 GPU 绘制做高模、缺页和紧缓存对照。三位居民使用带权重的蒙皮网格。[建簇](../../engine/Runtime/Asset/Private/VirtualGeometryCook.cpp) · [边界验证](../../tests/Asset/VirtualAssetTests.cpp) |
| M35 · 可玩的桤木溪 | 四个场景组成街区、两处可进入的室内、后巷与住宅坡道。Nora 端盘、June 举相机、Tess 迎客，三人各有待机、步态和职业动作。WASD 行走，鼠标转向，E 交互，F6 切换光照。 | 普通角色控制器走 59 个路线点、开三扇门、与三人交谈，在屋顶签访客簿，退出后用新进程续档。另用固定相机比较同包四项全开、分别关闭、傍晚、全驻留和页池受压的画面。[巡检](../../Samples/AlderCreek/VerifyTown.py) · [编辑后重烘焙](../../Samples/AlderCreek/VerifyTownEdits.py) |

UE 5.8 的本地源码提供了几个具体参照。RDG 先编译 pass 与资源依赖，VT 收集并合并页请求，VSM 为普通网格保留单独的投影路径，Nanite 将几何选择和绘制放进 GPU 流程。Ant 在自己的 RHI 上实现这些机制，并保留同一资产的全驻留对照。Ant 当前的 GI 使用世界空间探针、软件相交和一次漫反射，VSM 覆盖方向光，VG 覆盖作者标记的静态网格。UE Lumen 的屏幕探针、多级辐射缓存及镜面追踪有更大的实现范围。[RDG 图编译](<D:/Epic/ue5/UE_5.8/UnrealEngine/Engine/Source/Runtime/RenderCore/Private/RenderGraphBuilder.cpp#L1327>) · [VT 请求收集](<D:/Epic/ue5/UE_5.8/UnrealEngine/Engine/Source/Runtime/Renderer/Private/VT/VirtualTextureSystem.cpp#L1492>) · [方向光阴影的普通网格路径](<D:/Epic/ue5/UE_5.8/UnrealEngine/Engine/Source/Runtime/Renderer/Private/VirtualShadowMaps/VirtualShadowMapArray.cpp#L4389>) · [Nanite 绘制入口](<D:/Epic/ue5/UE_5.8/UnrealEngine/Engine/Source/Runtime/Renderer/Private/Nanite/NaniteCullRaster.cpp#L6688>) · [Lumen 探针更新](<D:/Epic/ue5/UE_5.8/UnrealEngine/Engine/Source/Runtime/Renderer/Private/Lumen/LumenScreenProbeGather.cpp#L2590>)

## 美术和发行内容

12 组源资产共 230 个网格节点、1,503,998 个源三角形。发行清单共 598 项，其中场景 4、材质 303、网格 230、纹理 61。清单中的网格类型名为 `StaticMesh`，三位居民的网格还保存骨架、权重和动画，并由蒙皮绘制路径消费。这个三角形总数描述 Blender 源内容，逐帧实际绘制量随相机、驻留级别、分区和阴影 pass 变化。原始 Blender 文件、来源许可、稳定身份清单和可校验的压缩 GLB 随样例保存。[美术库存](../../Samples/AlderCreek/SourceArt/AssetInventory.json) · [发布清单](../../Samples/AlderCreek/SourceArt/Published/manifest.json)

三位成年镇民各有 53 骨骨架、服装、道具、职业动作和 Cycles 参考图。人体拓扑、形变、皮肤和部分服装底版来自 MakeHuman 的 CC0 资产，形体组合、服装改造、道具及动作在本工程完成。公开来源的壁灯和字体另有署名。街树、山林和花箱采用静态网格，路线图将风动、成片植被编辑及流送列在 M42。[人物来源与参考图](../../Samples/AlderCreek/SourceArt/People/README.md) · [建筑来源](../../Samples/AlderCreek/SourceArt/Architecture/Sources.json)

Blender 5.3 中，影院倒角的重复导出出现了微小 UV 和切线差异。工程保留经过原生导入验证的 GLB 字节，以源文件和导出器哈希选择对应版本。作者可以继续改 `.blend`，在看过本轮导入后发布新版本。干净目录中逐项核对了 594 个导入资产的 UUID、路径、载荷和元数据，以及四个手工组织的场景。

## 画面和控制的含义

16 个固定镜头涵盖街面、影院浮雕和门厅、餐馆、丝网门、坡顶，以及三位居民的待机和职业动作。每个机位有八组 1920×1080 原始 D3D12 像素。角色镜头同时校验游戏派发的动作与当前镜头对象。截图保留实际天空、发肤、服装和静态植被的观感。当前角色使用通用表面材质，近景能看出头发几何与皮肤明暗的简化。

在这 16 个机位上，四项全开的画面与全驻留参考相比，8 位 RGB 均方根误差的中位数为 0.504，最大为 1.514（镜头 `alley`）。分别关闭 GI、VT、VSM、VG 均能测出像素变化，对应 GPU 工况也停止。压小页池后，误差最大的镜头是 `alley`，RMS 为 6.993。编辑器从可编辑工程输出了 821×436 的实际视口。在第 1,500 帧观测到 6 个纹理页、126 个几何页驻留。另一份源工程经 AntEditor 修改店招材质和 Nora 的实例参数，撤销、重做、保存后重新 Cook，只有 Startup 和 DinerInterior 两个场景变化。两处修改前后的画面 RMS 分别为 20.74 和 62.71。[逐镜头像素](../../out/m28-m35/qualification/78053fee3d18/visual/image-differences.json) · [源视口](../../out/m28-m35/qualification/78053fee3d18/editor-settled/editor.png) · [场景修改与重烘焙](../../out/m28-m35/qualification/78053fee3d18/edits/town-edit-f15f400bd8/verification.json)

独立铁网工况在近景的正面、双面背面各测得 20.7188% 覆盖率，单面背面为 0。缩小投影后覆盖率为 8.21995%。35,043 个有效切线采样的符号全部一致。离屏红、绿反弹的主通道与同机 Cycles 相差 3.34%。关灯和挡板遮住时均回到黑色。[Cycles 与原生像素](../../out/m28-m35/evidence/cycles-native.json)

固定镜头使用图形验证层和后缓冲回读。帧时间来自单独的发行进程，关闭验证层、截图和逐帧 JSON 报告。物理路线走普通输入、碰撞和交互射线。性能路线使用相同街区内的相机轨迹、真实异步调入与 GPU 时间戳。窗口输入测试向本次启动的游戏窗口发消息，记录输入派发、脚步改变及首次成功返回 Present 的帧。显示器扫描和外设硬件延迟属于另外的测量范围。

## 切区时实际修复了什么

第一版完整街区在 GPU 录制第 5 帧耗尽常量上传页。现在相同的视图、蒙皮和光照常量在一次录制内可以复用。常量与传输分别计量，每种上传区上限为 16 MiB。最终四项全开的一组 1,674 帧实拍中，常量区峰值为 355,840 B，传输区峰值为 11,626,532 B。

此前同一条 4,879 帧路线出现过 666.62 ms 的呈现间隔。第 112 帧一个区域就绪后，静态 GI 重新上传 95.67 MB，动态几何另有 22.47 MB。CPU 在 GI 准备阶段用去 441.91 ms，GPU 该帧为 8.28 ms。这次重做将静态几何分块，保留已就绪块和 GPU 区间，新块由后台任务准备。进入场景的墙尚在上传时以边界保守遮挡射线，撤销载入或完成后按对应区域更新探针历史。实际 GPU 实验中，挡板后方红通道由 159 降到 0，旁边未变化区域的绿通道维持 161，取消后和原始帧逐字节一致。[切区前逐帧数据](../../out/m28-m35/final/timed-route/performance/timings.json) · [静态 GI 回归](../../tests/Renderer/DynamicLightingProof.cpp)

角色进入、离开时复用仍在场内的实例 BVH。蒙皮 GI 默认使用 2.5 cm 的代理，每三个渲染帧采样一次，普通角色绘制仍使用完整蒙皮。诊断参数 `--gi-dynamic=reference` 可对照完整几何与每帧姿态。June 和 Nora 使用不同资产 ID 的两张相同贴图，核对已验证的载荷和 GPU 格式后可以共享底层纹理，两项合计 111,848,104 B。可写编辑资产依据当次源对象与修订号更新。网格在解码时检查不可变顶点和局部包围盒，上传阶段直接生成最终的刚体或蒙皮顶点布局。[蒙皮 GI](../../engine/Runtime/Renderer/Private/DiffuseGIDynamicTrace.inl) · [网格资源](../../engine/Runtime/Renderer/Private/StaticMeshRenderResource.cpp)

## 玩家窗口为何使用 60 Hz

选择启动器默认设置时，在同一份候选程序、同一块显卡和 1920×1080 客户区下，交替跑两轮冷启动、缩放、恢复和站稳后的 W/S 输入，每种设置测 32 次实际脚步反馈。下表的间隔和 CPU 数值列出各轮 p95，输入数值从 Win32 消息派发计到出现位置变化的 Present 返回。

| 真实模拟时钟 | 呈现间隔 p95 | CPU 到提交 p95 | 输入中位数 | 输入 p95 |
| --- | ---: | ---: | ---: | ---: |
| 普通窗口 VSync | 31.45 / 31.50 ms | 13.35 / 13.20 ms | 29.92 ms | 31.85 ms |
| 高精度 60 Hz 节拍 | 17.35 / 17.30 ms | 6.85 / 6.75 ms | 16.98 ms | 34.12 ms |

小镇启动器默认选择高精度 60 Hz，其呈现间隔更均匀，输入中位数较低。这个样本中的输入 p95 比 VSync 高 2.27 ms，可用 `Play.cmd vsync` 切换。两种方式的模拟均使用真实时间差。`--render-hz=60 --pace-render` 仍用于需要固定模拟时间的巡检。[真实时钟 A/B](../../out/m28-m35/qualification/18107a94088c/cadence-comparison.json)

单独测试了 DXGI 可等待交换链。队列延迟设为 1 后，普通 VSync 的主要等待被前移，CPU 到提交 p95 变为 7.00–7.05 ms，但实际呈现间隔 p95 为 33.50–33.70 ms。延迟设为 2 的呈现间隔为 33.60–34.05 ms。这两种选项供其他显示环境复测，引擎的通用 VSync 默认配置沿用原值。[三种 VSync 配置](../../out/m28-m35/qualification/6f60d2e20157/vsync-comparison.json)

在最终包上重测默认时钟，从启动到第一个有真实 W 位移的 Present 返回为 4.774 秒，该次输入从派发到呈现用了 16.90 ms。窗口缩小、恢复后仍能行走。D3D12 标准包、D3D12 便携包和 NullRHI 均走完 59 个路线点和 5,145 个固定步。三扇门、三次交谈和屋顶访客簿均触发。新进程读档后的脚底世界坐标为 (45.0113, 39.9998, 5.4410) 米。[标准包路线](../../out/m28-m35/qualification/78053fee3d18/player/walk/receipt.json) · [便携包路线](../../out/m28-m35/qualification/78053fee3d18/portable-player/walk/receipt.json)

## 构建、发行和工程身份

本机为 Windows 10 x64 19045.6466、Core Ultra 7 265K、GeForce RTX 5070，D3D12 驱动版本为 `32.0.15.8129`。构建使用 Visual Studio 2026 和 CMake/Ninja。当前工作区基于 `master@380a7c1f` 与已完成的 M27 改动。936 个构建和样例输入的 SHA-256 汇总为 `279e5aec2e0a8b78623f33f91750b729ba48212ffa6aecabc0e9c28f84dbca8c`。[输入清单](../../out/m28-m35/evidence/source.json)

Debug 完整 CTest 84/84 通过，RelWithDebInfo 为 89 项通过、0 项失败。优化配置中完整分配跟踪关闭，`AntMemoryTrackerNoAllocProbe` 按配置跳过，该项在 Debug 通过。Core 内部另有一个跨卷原子替换用例，工程和临时目录都在 G 盘，按前置条件跳过。两套测试覆盖实际编辑器、D3D12、NullRHI、C#、Cook、检修站与 M27 分拣室。检修站回放 2,025 个固定步并到达 `fullyServiced`。[Debug 原始结果](../../out/m28-m35/logs/paging-final-full-Debug-tests.xml) · [优化版原始结果](../../out/m28-m35/logs/paging-final-full-Optimized-tests.xml)

| 发行目录 | 内容 | 文件数 | 总容量 | 清单 SHA-256 |
| --- | --- | ---: | ---: | --- |
| [PortableStage](../../out/m28-m35/town/PortableStage) | 游玩和搬运，自带 .NET 10.0.12 和第三方声明 | 872 | 1,499,807,642 B | `9580013c222d7933badbf775ad3ea9c33b76719c90be537a8d77b47565f3b391` |
| [Stage](../../out/m28-m35/town/Stage) | 使用本机 .NET，保留 30 项虚拟资产的分页数据 | 680 | 1,419,293,297 B | `78053fee3d18f31b332bbbc5c24d6f44115440e162f34de0070d7fb7ee7b32d0` |
| [ReferenceStage](../../out/m28-m35/town/ReferenceStage) | 相同资产 ID、完整刚体几何和纹理 | 620 | 1,281,451,404 B | `2b9a7967716e8d8e24bba6b3af54a63ec457ff66ed1c2222b9b1ba49a162ce91` |

三份包的 AntRuntime.exe 具有相同的 SHA-256，值为 `254192a921f9df51bed2fadf39a47d8210cafcaa3d4389cb5082b30b4f13a2fc`。从独立空目录还原源资产和场景后重新 Cook，标准包 680 个文件逐字节一致。便携包增加 192 个运行库文件，678 个共同文件完全相同，两个索引文件指向新增运行库。将系统 .NET 环境变量指向不存在的目录后，托管脚本从包内运行库完成了 59 个路线点。可搬走的 ZIP 为 348,105,800 B，SHA-256 为 `1b66e498b73012e74f915db5a42a79552f3f371de012080730509e3c5900409a`。从归档解出的 872 个文件全部核过字节，从解压副本实际运行 `Game/Play.cmd` 验证了新档和续档，F6 先切到蓝调时刻，再切回午后。[发行身份](../../out/m28-m35/evidence/package-identity.json) · [源资产身份](../../out/m28-m35/evidence/clean-project.json) · [下载便携 ZIP](../../out/m28-m35/town/AlderCreek-Win64-9580013c222d.zip) · [解压后启动和输入](../../out/m28-m35/qualification/78053fee3d18/launcher/verification.json)

对于内容有变化的包，发布程序保留上一版。用同一干净工程再次发布相同的标准包时，程序逐文件核对并复用原目录，玩家程序的文件身份、修改时间与历史目录数量均保持原值。[相同版本再次发布](../../out/m28-m35/qualification/78053fee3d18/identical-republish.json)

## 最终版 1080p 帧时间

单进程以固定路线游览，GI、VT、VSM、VG 同时启用，区域异步调入，GPU 使用实际时间戳。前 120 帧另算，统计覆盖余下 4,759 帧，合计呈现 4,879 帧。DXGI 查询覆盖所有呈现帧，进程本地显存使用峰值为 818.42 MiB，当时的本地预算为 11,625,562,112 B。[完整帧记录](../../out/m28-m35/qualification/78053fee3d18/timed-route/performance/timings.json)

| 时间 | 中位数 | p95 | p99 | 预热后最大值 |
| --- | ---: | ---: | ---: | ---: |
| CPU 到提交 | 3.90 ms | **6.80 ms** | 8.15 ms | 82.89 ms |
| GPU 整帧 | 6.55 ms | **9.25 ms** | 10.40 ms | 11.42 ms |
| 相邻 Present 返回 | 16.70 ms | **17.45 ms** | 17.65 ms | 83.10 ms |

这条路线的 p95 达到预定的 CPU 8 ms、GPU 12 ms 目标。预热后有 5 帧超过 33.33 ms，其中 4 帧超过 50 ms，超过 100 ms 的为 0。在相同的 598 份资产、14 个游戏数据文件和相机输入下，预热后的最长呈现间隔从 666.62 ms 变为 83.10 ms。首轮冷进区第 42 帧为 129.00 ms。预热后最慢的是第 3,562 帧，其中场景同步 30.08 ms、移动 GI 准备 42.06 ms。Cedar Heights 首次发布的 74 个网格共 39,982,056 B。相同上传量下，网格阶段从 45.07 ms 降到 35.59 ms。[工作负载与逐帧对照](../../out/m28-m35/qualification/78053fee3d18/transition-comparison.json)

同一条 360 帧影院到餐馆短路线，另起进程采集录制细节。开启状态缓存时，采样帧的表面管线绑定数由 152 降为 27，开启和关闭缓存的整段 CPU p95 分别为 6.45 和 6.25 ms。相同蒙皮精度下，移动 GI 的 refit p95 为串行 4.42 ms、并行 2.02 ms，逐字节校验模式在 160 个采样帧上用到了并行路径。无节拍时这条短路线的 CPU 到提交 p95 为 11.20 ms，fence 等待 p95 为 5.50 ms，GPU 为 8.90 ms。临时堆独立工况中，内存别名使首帧底层内存从 9 MiB 降为 6 MiB，三种分配方式像素哈希相同。[录制与分配](../../out/m28-m35/qualification/78053fee3d18/recording/results.json) · [无节拍](../../out/m28-m35/qualification/78053fee3d18/uncapped/normal/timings.json) · [逐字节 refit 验证](../../out/m28-m35/qualification/78053fee3d18/refit-validation/normal/timings.json)

## 反复加载和卸载

有一版能走完整镇、剪影也能正常绘制，但在广场和坡顶之间快速折返 16 次，4,000 帧都没有一页细几何驻留。GPU 一直在反馈，广场同时出现 252 个回退几何簇。原因是纹理页的读取优先级高于几何页，纹理页池饱和后，已读取但暂时无法上传的纹理占满了共用的 96 个请求位置。把镜头停在影院浮雕 480 帧也能看到这处问题。[首败原始记录](../../out/m28-m35/qualification/a87f4e1de283/streaming-gpu/soak.json) · [首败固定镜头](../../out/m28-m35/qualification/a87f4e1de283/detail-convergence/comparison.json)

修复后 sRGB 纹理、线性纹理、几何三个物理池轮流获得读取和上传机会。单独活动的池可以借满 96 个位置。其他池开始请求时可以收回暂未上传的已读数据，正在传输的数据和近期使用的物理页受到保护。独立启动玩家，用同一份失败路线按原顺序重放前 500 帧，三个池在第 4 帧均出现真实驻留。该次运行的几何驻留峰值为 265 页，两种纹理各达 192 页，共用队列峰值仍为 96，单帧纹理和几何上传合计最高 2,093,356 B，低于 2 MiB 上限。原生固定镜头还覆盖了 sRGB 单独借满队列后加入其他两池的情况，记录到 21 次归还，几何从 8 个回退簇收敛为完整 512 个三角形并连续保持 8 帧。[同路线逐池证据](../../out/m28-m35/qualification/78053fee3d18/page-pressure-pilot/verification.json) · [原生 D3D12 回归](../../out/m28-m35/logs/paging-first-Optimized-tests.xml)

独立干净目录中的同一标准包，NullRHI 以 20 Hz 往返 48 次，共 12,000 帧、604.65 秒。三个区域均激活，144 次激活、143 次卸载、144 次取消，失败数为 0。稳定的屋顶和街区阶段分别有 2 和 8 个托管组件，活动请求为 2 和 3，资源持有计数保持一致。进程私有内存峰值为 1,082,769,408 B。两个阶段早晚采样中位数的变化分别为 +27.05 和 +27.79 MiB。保留了 239 次分区状态变化，健康采样省略 0 条，有界逐作业记录省略 34,552 条。[NullRHI 长跑](../../out/m28-m35/qualification/78053fee3d18/streaming/soak.json)

D3D12 在同一相机路线以 20 Hz 连续执行 16 轮、4,000 帧，共 205.53 秒。三区激活 48 次、卸载 47 次、取消 48 次，区域和虚拟页流送的失败数均为 0。16 轮中每轮的几何驻留峰值都是 252 页，纹理驻留峰值都是 384 页。首轮与末轮的静态 GI 存储峰值分别为 162.00 和 164.00 MiB，DXGI 本地实际峰值为 785.45 MiB。另将镜头固定在影院浮雕，冷启动第 1 帧与完整参考的 RMS 为 6.516，第 480 帧有 14 个几何页和 384 个纹理页驻留。[D3D12 逐轮显存与页池](../../out/m28-m35/qualification/78053fee3d18/streaming-gpu/soak.json) · [近景恢复过程](../../out/m28-m35/qualification/78053fee3d18/detail-convergence/comparison.json)

同机位停留到第 480 帧，调度修复前后相对完整参考的 RMS 分别为 4.508 和 0.902。该帧的几何回退簇从 14 变为 0。两个物理纹理池仍然满载，408 个请求使用常驻的较粗 mip。第 48 到 480 帧，三个物理池合计新增 0 个页读取请求。
