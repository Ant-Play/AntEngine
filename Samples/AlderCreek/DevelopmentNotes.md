# 桤木溪开发记录

这里保留早期版本的制作过程、实验和本地测量。历史构建目录、归档与部分对照图已清理。当前安装和游玩方法见 [桤木溪使用说明](README.md)。

## 0.2.0　M36–M42

[1080p 启动](../../out/m36-m42/AlderCreek/PortableStage/Game/Play.cmd) · [1440p 启动](../../out/m36-m42/AlderCreek/PortableStage/Game/Play-1440p.cmd) · [4K 启动](../../out/m36-m42/AlderCreek/PortableStage/Game/Play-2160p.cmd) · [里程碑记录](../../docs/architecture/m36-42-progress.md) · [50 张植被原图对照](../../out/m36-m42/review/index.html) · [交付校验](Acceptance/Delivery-M42-RTX5070.json)

本机开发工程是 [AlderCreek.antproject](AlderCreek.antproject)。启动脚本用于手动游玩。新包从同级目录下的 `AlderCreekUserData` 读写存档和设置。它与 R33 的数据目录分开。测试使用单独的临时玩家。便携版自带 .NET 运行库，同级另有普通版 Stage 和全驻留的 ReferenceStage。

- **街道和花园**　从 Redbird 窗下花箱出发，往住宅区走上坡道，观察林缘、花园和屋顶折返时的植被。31 组美术源文件和发布素材保留在 [SourceArt](SourceArt)。新植物位于 [Nursery](SourceArt/Nursery)，[制作脚本](SourceArt/Nursery/PlantTown.py)用于在独立的旧版项目中重做迁移。当前工程已经完成迁移。
- **装卸区**　从餐馆后门去谷仓，可推动周转箱、试用铰链门和升降台。用 [VerifyPhysics.py](VerifyPhysics.py) 复测掉落、触发器、平台和读档，完整步行路线见 [MainWalk.json](Game/Tours/MainWalk.json)。
- **操作**　按 Esc 打开暂停菜单，Tab 切换页签，上下选择，左右调音量，Enter 确认改键。I 切换目标提示。菜单和动作配置在 [gameplay.json](Game/gameplay.json)。项目文本可使用 `{interact}`、`{forward}` 等占位符，改键后自动更新。
- **编辑与排查**　[编辑器命令](../../docs/architecture/editor-command-line.md)说明文档切换、引用查找、动作预览和植被笔刷。运行时使用 `--physics-debug`、`--animation-debug`、`--lighting-view=foliage` 或 `--lighting-view=foliage-overdraw`。按帧追踪时保留 timings 文件与两份 trace。

## R33　摄影、反射和返程稳定性（历史记录）

以下旧版路径保留用于查阅制作过程。先前清理过的 ZIP、原图和历史版本不在当前工作区。

[1080p 启动](../../out/m28-m35/town/PortableStage/Game/Play.cmd) · [1440p 启动](../../out/m28-m35/town/PortableStage/Game/Play-1440p.cmd) · [4K 启动](../../out/m28-m35/town/PortableStage/Game/Play-2160p.cmd) · [R33 便携包](../../out/m28-m35/town/AlderCreek-Win64-3098d912bf78.zip)

[72 组原图对照](../../out/r33/checked/index.html) · [实现与复测](SourceArt/NativeResolution/R33.md) · [验收数据](Acceptance/NativeResolution-R33-RTX5070.json)

建议先看蓝调影院、午后停车位和餐馆门厅。新版调整高光与暗部的局部曝光、灯罩边缘、反射、宽半影和相机移动时的历史采样。场景资产与渲染配置未变。复用上版已核验的资产，额外的原始采样只用于生成无损 PNG 和指标。

本机 RTX 5070，隐藏窗口。以下是不限帧的提交间隔统计，未测桌面送显。

| 路线 | R32 → R33 每秒提交 | P95 毫秒 | 最慢间隔毫秒 | 超过 25 ms |
|---|---:|---:|---:|---:|
| 4K 主街 | 51.75 → 53.61 | 24.48 → 23.82 | 26.36 → 26.15 | 24 → 7 |
| 4K 餐馆全段 | 47.65 → 48.65 | 25.22 → 24.84 | 28.88 → 28.90 | 63 → 42 |
| 4K 餐馆最重视角 | 41.11 → 41.47 | 26.38 → 26.01 | 28.88 → 28.90 | 29 → 20 |
| 2K 连续跨区 | 80.49 → 85.33 | 17.08 → 16.27 | 30.11 → 26.70 | 4 → 5 |

R33 另用默认 60 Hz 上限在 4K 单进程连续往返五次，平均每秒提交 53.42 帧，最慢连续 60 帧折合 40.52 帧/秒。餐馆门外仍未稳定在 50 帧。2K 长跑临时池分配次数已趋稳，此轮未重现上版的偶发 179 ms 停顿，根因未定。

## R32　帧间隔与跨区稳定性

[R32 便携包](../../out/m28-m35/town/AlderCreek-Win64-888cf9bc3b56.zip)

[原图、连续慢帧与五趟往返](../../out/r32/checked/index.html) · [验收数据](Acceptance/NativeResolution-R32-RTX5070.json) · [实现与复测](SourceArt/NativeResolution/R32.md)

本轮复用局部阴影静态深度、光照描述符和 VT 反馈缓冲，减少 VG 层次裁剪和蒙皮阴影绘制。启动器仍默认 60 Hz，迟到后限制下一帧追赶的幅度。场景资产和画质配置未改。局部阴影缓存增加约 99 MiB 的显存开销。

本机 RTX 5070 隐藏窗口实测，表中为取消限帧后每秒提交数和 P95 毫秒数，按 R31 → R32 排列。新旧程序各四轮，全部保留慢帧。显示器实际送显未测。

| 原生分辨率 | 主街平均提交 | 主街 P95 | 异步街区平均提交 | 异步街区 P95 |
|---|---:|---:|---:|---:|
| 1920 × 1080 | 76.29 → 81.57 | 18.54 → 16.93 | 81.70 → 89.22 | 17.10 → 15.59 |
| 2560 × 1440 | 70.89 → 75.21 | 19.71 → 18.12 | 75.20 → 81.52 | 18.43 → 16.81 |
| 3840 × 2160 | 50.30 → 51.63 | 26.35 → 24.66 | 52.93 → 54.15 | 25.10 → 24.14 |

4K 主街默认 60 Hz 下每版 960 个间隔，短于 15.67 ms 的帧从 29 个降到 0 个，相邻间隔突变超过 4 ms 的次数从 26 降到 13。另用单个 4K 进程连续往返 15,360 帧，预热后平均 51.34，P95 为 24.85 ms。没有超过 50 ms 的帧。最慢连续 60 帧仍只有 38.77 帧/秒，发生在餐馆返程。2K 跨区正式测试出现一次 179.21 ms 长帧，单独复测三轮未重现。

72 组常规图和 36 组双倍停留图最大单图平均通道差分别为 0.0758/255 和 0.0227/255。已验证的旧版不可变资产通过硬链接复用，便携 ZIP 包含完整文件。

## R31　原生 4K 表面绘制与延迟光照

[R31 便携包](../../out/m28-m35/town/AlderCreek-Win64-7417ba1352ae.zip)

[全分辨率原图和帧时间](../../out/r31/checked/index.html) · [验收数据](Acceptance/NativeResolution-R31-RTX5070.json) · [渲染路径和复测方法](SourceArt/NativeResolution/R31.md)

普通不透明表面先计算材质和太阳阴影，再按屏幕像素计算 GI、局部灯光和反射。2K、4K 满足显存及视图条件时自动采用新路径，1080p 保留前向渲染。局部阴影的 CPU 准备提前到动态几何和流送反馈仍在运行时。与 R30 校验过 2,263 个场景资源、游戏组件、画质配置和启动脚本，均保持一致。

本机 RTX 5070，D3D12，隐藏窗口取消限帧，游戏正常启动仍默认上限 60 帧。按 R30、R31、R31、R30 顺序交替测试两组，共 48 轮。下表速度采用预热后总有效间隔数除以总时长，P95 单位为毫秒。统计的是每秒提交数，实际屏幕送显未测。

| 原生分辨率 | 主街 R30 → R31 | 主街 P95 | 异步街区 R30 → R31 | 异步街区 P95 |
|---|---:|---:|---:|---:|
| 1920 × 1080 | 74.88 → 75.86 | 18.94 → 18.51 | 82.09 → 83.24 | 17.06 → 16.93 |
| 2560 × 1440 | 68.02 → 70.96 | 20.44 → 19.73 | 74.70 → 76.69 | 18.61 → 18.23 |
| 3840 × 2160 | 46.61 → 50.98 | 28.64 → 25.83 | 50.65 → 52.29 | 26.60 → 25.70 |

4K 的 8 轮 R31 测试中，每轮平均都超过 50 帧。主街最慢间隔为 28.71 ms，跨区最慢为 31.25 ms。两条路线的 P95 仍高于 20 ms。合并两段光照处理后，4K 主街的不透明绘制平均耗时从 12.80 降到 11.06 ms，整帧 GPU 时间从 21.19 降到 19.37 ms。新增表面缓冲在 4K 约占 570 MiB。

R30 与 R31 的 72 组常规对照和 36 组双倍停留对照中，最大单图平均通道差分别为 0.0588/255 和 0.0120/255。[同一版程序的 4K 前向与延迟光照对照](../../out/r31/checked/forward.json)中，本地显存峰值增加约 574 MiB。12 个机位的最大单图平均通道差为 0.0120/255，单图中差值超过 8 的像素占比最高约为 0.0029%。

统计中保留了 R30 在 1440p 主街的 259.74 ms 长帧和 R31 在 1080p 跨区的 168.47 ms 长帧。后者沿原路线[另跑两轮](../../out/r31/check-1080/replay.json)未能重现。偶发停顿的根因仍不明确。

## R30　原生分辨率、阴影裁剪与长帧定位

[R30 便携包](../../out/m28-m35/town/AlderCreek-Win64-2944bd95ce4d.zip)

[逐帧曲线与原图对照](../../out/r30/checked/index.html) · [实测数据](Acceptance/NativeResolution-R30-RTX5070.json) · [实现和复测方法](SourceArt/NativeResolution/R30.md) · [4K 长帧复测记录](../../out/r30/hitch/replay.json)

这一轮改进了 VG 和 VT 缺页调度、GI 探针更新与采样、局部灯光和虚拟阴影绘制。2,263 个场景资源、游戏组件、画质配置和启动脚本与 R29 相同，保留原生分辨率和默认 60 帧上限。

RTX 5070，D3D12 隐藏窗口，测试时取消限帧。两条路线每档分别按 R29、R30、R30、R29 交替跑两组，共 48 轮。速度按预热后的总间隔数除以总时长，P95 为各轮 P95 的均值，单位为毫秒。这里记录每秒提交数，实际屏幕送显未测。

| 分辨率 | 主街 R29 → R30 | 主街 P95 | 异步街区 R29 → R30 | 异步街区 P95 |
|---|---:|---:|---:|---:|
| 1920 × 1080 | 70.85 → 75.09 | 19.47 → 18.97 | 76.60 → 81.50 | 18.13 → 17.20 |
| 2560 × 1440 | 64.88 → 68.03 | 21.39 → 20.55 | 69.90 → 74.16 | 19.98 → 18.71 |
| 3840 × 2160 | 44.75 → 46.48 | 30.02 → 28.85 | 48.41 → 50.05 | 28.34 → 26.90 |

4K 主街平均仍低于 50，异步街区的平均速度刚过 50，两条路线的慢帧仍超过 20 毫秒。4K 主街超过 33.3 毫秒的间隔由 6 次降到 1 次，异步街区由 6 次降到 2 次。后者包含一次 221.03 毫秒长帧。第 362 帧等待第 359 帧关联的栅栏，后者 GPU 用时 218.00 毫秒。三次独立复测在同一位置附近均未重现，原因尚未确定。

常规 72 组画面与双倍停留 36 组画面的最大单图平均通道差分别约为 0.0536/255 和 0.0121/255。另在三档分辨率检查了 6 个区域的静止和移动镜头。可在对照页切换分辨率、时间和机位查看原图。

## R29　进出街区、虚拟纹理与阴影绘制

[R29 便携包](../../out/m28-m35/town/AlderCreek-Win64-ea5ba68499ca.zip)

[原图、帧时间和资源释放对照](../../out/r29/checked/index.html) · [完整数据](Acceptance/NativeResolution-R29-RTX5070.json) · [设计与复测说明](SourceArt/NativeResolution/R29.md)

新分区沿用原有流送预算提前准备虚拟几何表。退出后，已经过 GPU 栅栏的原生资源可以在后台释放。虚拟纹理成对解析相邻两级页地址，软阴影只在覆盖范围有保证时走快速路径。2,263 个场景资源、游戏组件、渲染配置和启动脚本与 R28 相同。

RTX 5070，原生渲染，D3D12 隐藏窗口，取消限帧。速度为每秒提交数，P95 单位为毫秒。每个组合用 R28、R29、R29、R28 的顺序跑两组。实际送显未测。游戏默认上限为 60 帧/秒。

| 分辨率 | 主街 R28 → R29 | 主街 P95 | 异步街区 R28 → R29 | 异步街区 P95 |
|---|---:|---:|---:|---:|
| 1920 × 1080 | 68.70 → 69.80 | 20.11 → 19.74 | 74.18 → 76.00 | 18.66 → 18.27 |
| 2560 × 1440 | 63.66 → 64.97 | 21.68 → 21.20 | 67.93 → 69.36 | 20.21 → 20.00 |
| 3840 × 2160 | 43.12 → 44.47 | 31.11 → 30.03 | 47.35 → 48.80 | 28.49 → 27.98 |

1440p 同程序短回放中，退出街区附近的平均提交峰值由 14.28 降至 0.82 ms，最长帧的两轮均值由 32.49 降至 21.75 ms。常规停留 72 组原图中，单张平均通道差最大为 0.0591/255。另做 36 组双倍停留复测，最大值为 0.0090/255。

原生 4K 的平均速度仍低于 50 帧/秒。4K 跨区测试含一次 239.90 ms 的长帧，较长时间花在 GPU 栅栏等待上。定点复测未在同一位置重现，偶发阻塞仍需继续排查。

## R28　GI、深度预通过与局部阴影

[R28 便携包](../../out/m28-m35/town/AlderCreek-Win64-39d5885846de.zip)

[原图对照与帧时间曲线](../../out/r28/checked/index.html) · [机器可读记录](Acceptance/NativeResolution-R28-RTX5070.json) · [UE 源码对照、取舍与复测步骤](SourceArt/NativeResolution/R28.md)

更改集中在渲染器和着色器。与 R27 比对过 2,263 项资源、游戏组件、渲染配置和启动脚本，全部一致。三档均原生渲染，VG、VT、VSM 和 GI 保持开启。GI 追踪的小批次增加并发组，保留全部射线与反弹次数。相机预通过与主绘制匹配时复用深度，聚光灯按发光范围过滤不可能接收投影的面。

同一台 RTX 5070 上用最终便携版交替运行。下表速度为取消帧率上限后的每秒提交帧数，P95 为提交间隔毫秒数。每条路线每档各跑四轮新版和四轮旧版，共 48 轮。启用隐藏窗口，屏幕实际送显未测。先前版本的历史成绩保留在下方，跨轮比较请使用同一表格。

| 分辨率 | 主街 R27 → R28 | 主街 P95 | 异步街区 R27 → R28 | 异步街区 P95 |
|---|---:|---:|---:|---:|
| 1920 × 1080 | 65.16 → 68.51 | 21.63 → 20.09 | 69.37 → 74.09 | 19.95 → 18.85 |
| 2560 × 1440 | 56.17 → 63.25 | 24.99 → 22.11 | 60.47 → 64.98 | 22.75 → 23.16 |
| 3840 × 2160 | 38.68 → 42.62 | 34.32 → 31.58 | 41.64 → 47.80 | 32.23 → 28.19 |

保留所有慢帧。4K 主街首组 R27 → R28 平均为 38.84 → 43.16，复跑为 38.51 → 42.09。对照页可单独查看两组结果。

进入新分区时，按当前显存余量提前为静态 GI 保留增长空间。短回放中静态 GI 缓冲搬迁从约 1.20 GB 降为 0，启动时多预留约 387 MiB。其他路线的显存开销取决于实际占用和可用预算。退出分区时仍可能有长帧。

画质核对包括 72 组同机位原图与 36 组午后双倍停留复测，复用已核验的 R27 相机和无损读回。首轮单张平均通道差最大为 0.0789/255，复测最大为 0.0111/255。连续帧另查药房、面包店和影院的 6 个区域。

## R27　原生分辨率与帧时间

[R27 便携包](../../out/m28-m35/town/AlderCreek-Win64-6b2da55835de.zip)

[原图和帧时间曲线](../../out/r27/checked/index.html) · [测试记录](Acceptance/NativeResolution-R27-RTX5070.json) · [优化原理和复测命令](SourceArt/NativeResolution/README.md)

R26 与 R27 的 2,263 个资源条目、游戏逻辑和渲染配置一致。三档均原生渲染，VG 几何误差为 1.4 像素，GI 每帧更新 32 个探针，纹理与阴影页预算保持不变。启动脚本仍默认限 60 帧。

本机 RTX 5070，D3D12 隐藏窗口，不限帧。单位为每秒提交帧数，P95 单位为毫秒。每条路线每档按旧、新、新、旧运行，每轮排除 120 帧预热。后台窗口被遮挡，以下记录不代表前台实际送显帧率。

| 原生尺寸 | 主街 R26 → R27 | 主街 P95 | 跨街区 R27 | 跨街区 P95 |
|---|---:|---:|---:|---:|
| 1920 × 1080 | 58.90 → 66.20 | 23.52 → 20.96 | 71.32 | 21.53 → 19.60 |
| 2560 × 1440 | 48.01 → 57.30 | 27.51 → 24.73 | 61.65 | 25.80 → 22.38 |
| 3840 × 2160 | 26.31 → 39.57 | 50.49 → 33.40 | 42.42 | 46.40 → 31.78 |

1080p 和 1440p 的两条路线都达到平均 50 帧/秒。三档的主街 P95 均超过 20 毫秒。R26 的跨街区长路线只记录了分位数，旧版的完整平均值不可得。

4K 主街的 960 个有效间隔中，超过 50 毫秒的从 65 次降到 0 次，超过 20 毫秒的仍有 789 次。相机深度阶段的 CPU 录制平均耗时从 20.49 降到 0.79 毫秒，其中包含资源等待。整帧 GPU 平均从 31.32 降到 25.01 毫秒，新版不透明主绘制仍占 14.11 毫秒。入口广角是最重一段，主绘制就要 19.64 毫秒。

连续切换窗口尺寸实测 5 次，当前桌面下带边框的窗口调整到最大尺寸时客户区为 3840 × 2130。上表的 4K 结果来自单独指定并核验的 3840 × 2160 渲染。保留了 [R26 的便携包](../../out/m28-m35/town/AlderCreek-Win64-ca12bef5ea15.zip) 和 [R25 与 R26 的对照](../../out/r26/checked/index.html)。

## R26　路面、橱窗与阴影

沿斑马线看坡道防滑板、轨槽和路缘落叶，再去药房与餐馆外看玻璃，按 F6 切换午后和蓝调。对照页包含 58 组午后与 50 组蓝调截图，按 Z 放大。角色、原有交互与存档位置保持不变。

PublicRealm 和 Canopy 两组网格保留了原有 286 个资源标识，净增 141,086 个三角形。警示板随坡道倾斜，标线按路拱和钢轨槽切分，落叶各自留在五个既有可见性分区内。离屏反射沿用两个时段的静态采集方案，已重采 132 个立方体面。

方向光虚拟阴影页表跟随图集分配。两次 600 帧测试共更新 1,192 次，分配 2 次。风动植被的局部投影按需分批准备，每个视图最多处理 8,192 个三角形。八机位对照中，候选风动投影三角形的提交量减少 55.3%，阴影面更新数量保持一致。

### 本机实测

RTX 5070，1920 × 1080。旧、新、新、旧各跑一轮，每轮去掉 120 帧预热。数值为两轮对应分位数的平均值，单位为毫秒。关闭帧率上限，隐藏窗口按 Present 返回时间计算帧提交间隔，显示器实际帧率未测。

| 范围 | R25 中位数 | R26 中位数 | R25 P95 | R26 P95 |
|---|---:|---:|---:|---:|
| 完整街区，正常异步加载 | 18.48 | 17.50 | 24.05 | 22.55 |
| 主街，600 帧 | 18.84 | 17.63 | 25.58 | 24.41 |
| 主街 CPU 绘制准备 | 4.38 | 3.65 | 6.15 | 5.23 |
| 主街 GPU 帧时间 | 18.48 | 17.18 | 25.18 | 23.65 |
| 主街 GPU 主绘制 | 9.03 | 8.10 | 13.18 | 11.70 |

主街每版有 960 个采样间隔，超过 33.33 毫秒的次数分别为 2 和 0。正常加载下，新版两次完整街区测试的最长间隔为 39.22 和 41.00 毫秒。强制等待加载的区段对照会把加载耗时计入当帧，结果单独列在对照页。山坡区域进入时的场景同步从本轮一次性准备分段时的 7.80 和 8.62 毫秒变为 1.58 和 1.68 毫秒。

六个连续帧区域分别检查静止和横移时的亮度变化与边缘强度。药房玻璃平均相邻帧通道差从 0.130 变为 0.102，满值为 255。4K 固定分辨率、隐藏窗口尺寸切换、连续四次 F6 切灯、活动和地形路线均已复测。没有操作桌面的最大化按钮。

[制作与复测](SourceArt/HighStreet/README.md) · [实测记录](Acceptance/HighStreet-R26-RTX5070.json) · [R25 便携包](../../out/m28-m35/town/AlderCreek-Win64-ed59b455a868.zip) · [R24 与 R25 对照](../../out/r25/checked/index.html)

## R25　沿街光影

建议从街边的排水口和树池开始，走过面包店和果摊，在 Redbird 靠窗卡座看对街的反射和墙面照明。出门后到药房看玻璃后的陈列，最后去影院看雨棚和门厅。按 F6 比较午后与蓝调。原有角色、活动和存档路径不变，南街四家店的内部仍是橱窗陈列。

五组 Blender 源资产增加 516,696 个三角形，沿用了 922 个已有资产标识，新增 121 个。主街的六个反射采集点跟随观察位置混合。玻璃还使用屏幕空间反射，离屏的车辆与行人不会在静态采集图中移动。新版本增加 11 盏局部灯。灯光网格按水平位置和高度筛选，局部阴影按影响范围在前 128 盏灯中分配 64 个立方体位置。

### 本机实测

RTX 5070，1920 × 1080，隐藏窗口，关闭帧率上限。按 R24、R25、R25、R24 顺序运行，每轮跳过 120 帧。表中为两次对应分位数的平均值，单位为毫秒。帧间隔按 Present 返回时刻计算。显示器实际显示的帧率未测。

| 采样范围 | R24 中位数 | R25 中位数 | R24 P95 | R25 P95 |
|---|---:|---:|---:|---:|
| 完整街区，正常异步加载，1,536 帧 | 21.80 | 18.23 | 26.38 | 23.55 |
| 完整街区，强制等待加载，1,536 帧 | 21.03 | 18.15 | 25.83 | 23.20 |
| 原主街相机路线，600 帧 | 21.15 | 18.41 | 27.22 | 25.07 |
| 主街 CPU 绘制准备 | 6.48 | 4.28 | 7.33 | 5.80 |
| 主街 GPU 帧时间 | 16.88 | 17.98 | 22.43 | 24.60 |

主街常规帧的 CPU 时间缩短了，增加的照明和阴影也使 GPU 开销上升。R25 在短路线的 960 个采样间隔中有 4 个超过 33.33 毫秒，R24 为 0。正常异步加载时，R25 的两次完整街区测试在预热之后的最长间隔分别为 46.88 和 54.36 毫秒。强制等待街区加载时在餐馆后部仍会停顿约半秒。固定机位下药房玻璃区域的平均相邻帧通道差由 0.052 增至 0.130，通道满值为 255。

3840 × 2160 的隐藏窗口在 D3D12 验证层下通过六机位共 168 帧。另一次在同一隐藏窗口中切换 5 次尺寸，6 次读回图像与实际客户区尺寸相符。未测试桌面最大化按钮和焦点切换。已核对 92 组同机位画面、11 条活动路线、7 条地形路线与沿街碰撞。

[制作与复测](SourceArt/FoundryWalk/README.md) · [实测数据](Acceptance/FoundryWalk-R25-RTX5070.json) · [4K 药房橱窗](../../out/r25/checked/4k/remedy.png) · [R24 便携包](../../out/m28-m35/town/AlderCreek-Win64-cb361145a8bd.zip) · [R23 与 R24 对照](../../out/r24/checked/index.html)

## R24　主街商铺、餐馆与影院

建议从 Marigold 门外沿街走到 Redbird 餐馆。看橱窗前的吊牌和菜单、路沿的排水箅和树池，再进餐馆看后墙的咖啡炉和备餐台。从后门绕回大街，到对面的影院看海报和门厅。影院两侧是五金店、药房、银行和旅店。这四家店新增了橱窗陈列，室内没有开放。按 F6 比较午后和蓝调。角色资产保持原样。

新增 16 盏灯。灯光网格支持最多 128 盏，超过上限或分布过密时继续逐灯计算。条形灯沿灯具自身的长轴采样，直接光、阴影和 GI 共用这一方向。在 R24 的 74 盏灯路线，关闭和开启网格时主绘制通道的 GPU 耗时中位数分别为 11.63 和 8.45 毫秒。

版本对照使用本机 RTX 5070、1920 × 1080、隐藏窗口和相同的 600 帧路线，按 R23、R24、R24、R23 顺序运行，每轮去除前 120 帧。R23 与 R24 的帧提交间隔中位数分别是 20.65 和 22.06 毫秒，P95 为 26.91 和 27.76 毫秒。CPU 命令录制中位数从 8.90 增至 9.90 毫秒。前台显示帧率未测。

[制作与复测](SourceArt/Promenade/README.md) · [实测数据](Acceptance/Promenade-R24-RTX5070.json) · [R23 便携包](../../out/m28-m35/town/AlderCreek-Win64-702a4787eb0b.zip) · [R21 与 R23 对照](../../out/r23/checked/index.html)

## R23　林缘与主街

从主街看行道树和人行道上的阴影，往北到谷仓前看云杉和树下土壤，再到山坡庭院观察近处枝叶。按 F6 切换午后和蓝调。角色沿用 R21。

树枝加入侧芽和独立的法线、粗糙度。山脚新增三张地表虚拟纹理。引擎更新了叶片背光、间接光、阴影接收范围和动态几何的 GI 并行计算。近距离的松针仍有局部细节跳动，详见 [连续帧实测](Acceptance/Watershed-R23-RTX5070.json)。

本机 RTX 5070 在 1920 × 1080 的隐藏窗口里运行同一条路线。R21 和 R23 的帧间隔中位数分别是 23.71 和 22.47 毫秒，P95 分别是 30.50 和 29.07 毫秒。结果反映渲染提交节奏，前台显示帧率未测。[制作与验证说明](SourceArt/Watershed/README.md)

[R21 便携包](../../out/m28-m35/town/AlderCreek-Win64-daba240addad.zip) · [Nora 新旧对照](../../out/r21/checked/index.html) · [静态模型](../../out/r21/checked/Nora-Static.blend)

## R21　Nora 角色造型

在 Redbird 餐馆里查看深栗色半束长发、眼睛和山茶花发饰。按 F6 在午后和蓝调之间切换。静态模型中没有托盘、骨架和动作。游戏保留原来的服务行为。

[独立 GLB](../../out/r21/checked/Nora-Static.glb) · [美术制作记录](SourceArt/Camellia/README.md) · [本机验证](Acceptance/Nora-R21-RTX5070.json)

[R20 便携包](../../out/m28-m35/town/AlderCreek-Win64-e8a4737db596.zip) · [Nora 新旧对照](../../out/r20/checked/index.html) · [静态模型](../../out/r20/checked/Nora-Static.blend)

## R20　Nora 角色造型

在 Redbird 餐馆里查看及肩侧分金发、眼睛和制服。按 F6 在午后和蓝调之间切换。静态模型中没有托盘、骨架和动作。游戏保留原来的服务行为。

[独立 GLB](../../out/r20/checked/Nora-Static.glb) · [美术制作记录](SourceArt/Briar/README.md) · [本机验证](Acceptance/Nora-R20-RTX5070.json)

[R19 便携包](../../out/m28-m35/town/AlderCreek-Win64-1724a3c9a089.zip) · [R19 机位对照](../../out/r19/checked/index.html) · [R19 静态模型](../../out/r19/checked/Nora-Static.blend)

## R19　Redbird 餐馆与 Nora

进门后向左看卡座、桌花和点唱机，沿过道走到后墙的灯箱菜单。穿过收货口能绕到侧巷，沿街检查店面和橱窗。按 F6 切换午后和蓝调时刻。对比页可在同一机位切换两版游戏截图，也可以只观察七个材质的响应差异。

[角色和餐馆的制作记录](SourceArt/Redbird/README.md) · [静态 GLB](../../out/r19/checked/Nora-Static.glb) · [本机验收数据](Acceptance/Redbird-R19-RTX5070.json)

游戏内沿用既有行为，骨架、动作数据及游戏脚本保持一致。单独查看造型请打开静态模型。静态棚拍与 D3D12 游戏画面在页面内分开标示。

## R18　Redbird 室内光学

[R18 便携包](../../out/m28-m35/town/AlderCreek-Win64-51b65a0e80a9.zip) · [R18 机位和参考](../../out/r18/checked/index.html) · [14.4 秒实机动态](../../out/r18/checked/Redbird-R18.mp4)

在吧台甜品罩前横移，观察背景瓷砖和高光的变化。再走到咖啡杯前，观察杯口、液面和热气，回头看窗边的布帘。F6 切换午后和蓝调。原有点餐、入座、取餐操作不变。

[实现与限制](SourceArt/Parlor/README.md) · [素材与测试检查](SourceArt/Parlor/Audit.py) · [本地验收记录](Acceptance/Parlor-RTX5070.json)


## R17　Redbird 早餐营业

[上版便携包](../../out/m28-m35/town/AlderCreek-Win64-4076bc1addd8.zip) · [R17 对照](../../out/r17b/checked/index.html)

从正门走到挂着 Soda Fountain 招牌的吧台旁。留意奶昔机边缘的旧漆、桌面上的杯痕和票据，绕到另一侧看条纹布与座椅。按 F6 可以检查蓝调时刻的工作台灯光。备餐道具和食物是静态陈设，原来靠窗卡座的点餐流程仍可使用。

[制作与离线复建](SourceArt/SodaWorks/Breakfast/README.md) · [材质遮蔽验证](SourceArt/SodaWorks/Breakfast/Coverage.py) · [验收记录](Acceptance/CounterService-RTX5070.json)

## R16　Redbird 吧台

[上版 Windows 便携包](../../out/m28-m35/town/AlderCreek-Win64-af838edddc8b.zip) · [14 组同机位实机对照](../../out/r16/checked/index.html)

进 Redbird 餐厅，找到 Soda Fountain 字样下的长吧台。沿着红白靠背椅看向里侧，依次能看到收银机、电水壶、备餐板和青绿色奶昔机。双头咖啡机在后方操作台。设备是静态陈设。点餐后仍前往靠窗卡座，按 E 坐下。

[制作依据与复建](SourceArt/SodaWorks/README.md) · [资产来源和校验值](SourceArt/SodaWorks/Sources.json) · [碰撞与材质检查](SourceArt/SodaWorks/Check.py) · [验收记录](Acceptance/Redbird-RTX5070.json)

## R15　Foundry

[原 Windows 便携包](../../out/m28-m35/town/AlderCreek-Win64-d9eab8ec2713.zip) · [35 秒连续回放](../../out/r15/checked/AlderCreek-Foundry.mp4) · [街景与 Cycles 对照](../../out/r15/checked/index.html)

从 Orpheum 门口看向对街。沿东侧斑马线走近七号街车，看它在 Redbird 方向停靠。走过市场，绕到装有行李架的绿车旁，在 Marigold 店门前按 E。F6 可切换午后和蓝调。

街车运行在主街中央，遇到前方行人会减速停车。请走两侧人行道，在人行横道过街。车厢作为移动场景物件，暂不提供上车或驾驶操作。两位逛街的居民 Jean 和 Iris 有独立的往返路径。原有的点餐、送餐、摄影、影院和上山路线仍可玩。操作与玩法见下方导览。

[版本实测和限制](../../docs/architecture/alder-creek-foundry.md) · [资产制作与复建](SourceArt/Foundry/README.md) · [资源与碰撞检查](VerifyFoundry.py) · [轨道让行测试](VerifyStreetLife.py) · [行走回放](StreetReel.py) · [最终记录](Acceptance/Foundry-RTX5070.json)

### Juniper 存档版本

[Juniper 便携包](../../out/m28-m35/town/AlderCreek-Win64-6b3333b9568e.zip) · [实机短片](../../out/juniper/accepted/6331dc659fc4/AlderCreek-Juniper.mp4) · [43 组同机位对照与帧间隔](../../out/juniper/accepted/6331dc659fc4/index.html)

## 共用操作与游览建议

WASD 行走，鼠标转向，E 交互，F6 在午后与蓝调时刻之间切换。手动启动时默认目标 60 fps。解压后保留完整目录，运行 `Game/Play.cmd`。这个包自带所需的 .NET 运行时，启动器的 `new` 参数跳过本次读档，`uncapped` 参数解除帧率上限。

1. 在 Orpheum 影院门口转身推门。向 Tess 领票，绕过中央售票岛，在大堂尽头对着机械剧场按 E 看《桤木溪夜车》。下一次放映需要再领票。
2. 过马路到绿车旁，从 Marigold 正门走进去。站在柜台前看秤和取货纸盒，再回头看玻璃柜的背面。西边的印刷店外可以请 June 拍照。在她附近稍等，快门触发后会在存档旁的 `Photos` 目录写入玩家视角的 BMP。
3. 进 Redbird 找 Nora 点咖啡。对准靠窗一排中间卡座的过道侧边缘坐下。看向桌面，等 Nora 放下托盘并松开双手后按 E 取用。也可以先坐下再点单。WASD 起身。如果你站在她的送餐路线上，她会等你让出通道。
4. 从餐馆后门去送货巷，沿 Alder Walk 上山。树干有碰撞。观景屋屋顶的访客簿可以存档。点单、送达、取用与清台也会保存进度，下一次启动时会自动读取。

[实测与限制](../../docs/architecture/alder-creek-juniper.md) · [美术制作](SourceArt/Juniper/README.md) · [版本清单](Acceptance/Juniper-RTX5070.json) · [原自动导览](TourStreet.cmd)

`VerifyActivities.py` 使用独立存档测试交互。`SceneActions.py` 通过演员与组件标识完成资源替换、重放和回退。自动测试默认在后台启动。需要亲自查看时，直接使用玩家包。

### 历史版本

[Foxtail 便携包](../../out/m28-m35/town/AlderCreek-Win64-3be9e5d639b2.zip) · [15 秒实机短片](../../out/foxtail/accepted/5168f77d0616/AlderCreek-Foxtail.mp4) · [帧间隔与页反馈](../../out/foxtail/accepted/5168f77d0616/FrameTimes.html)

[43 组同机位和 Cycles 对照](../../out/foxtail/accepted/5168f77d0616/index.html) · [人物、动作与渲染开关](../../out/foxtail/accepted/5168f77d0616/switches.html) · [银行轮廓逐帧对照](../../out/foxtail/accepted/5168f77d0616/edges.html) · [实现与实测](../../docs/architecture/alder-creek-foxtail.md) · [Blender 制作说明](SourceArt/Foxtail/README.md) · [验收数据](Acceptance/Foxtail-RTX5070.json)

![主街与车辆实机对照](Acceptance/Foxtail-before-after.jpg)

![三位镇民与职业动作](Acceptance/Foxtail-residents.jpg)

[Silver 便携包](../../out/m28-m35/town/AlderCreek-Win64-06007a248a9e.zip) · [旧版机位](../../out/silver/accepted/2a0e68590ba4/index.html) · [Silver 实测](../../docs/architecture/alder-creek-silver.md) · [制作说明](SourceArt/StreetStudy/README.md) · [验收数据](Acceptance/Silver-RTX5070.json)


[九月集市便携包](../../out/m28-m35/town/AlderCreek-Win64-acf242a7b3e9.zip) · [48 组实机对照](../../out/harvest/accepted/e3c932359422/Compare.html) · [帧时间与页反馈](../../out/harvest/accepted/e3c932359422/FrameTimes.html)

九月集市版从街口的灯串和花篮一直更新到了住宅区的坡地与花园。印刷店里有新印的山谷风景画，餐馆的桌上摆了早餐，售票台添了爆米花机。Nora、June、Tess 更换了发型和配饰，新增眼睑和视线动画。[制作记录与性能测量](../../docs/architecture/alder-creek-harvest.md) · [本机验收数据](Acceptance/Harvest-RTX5070.json) · [三位镇民的实机对照](Acceptance/Harvest-residents.jpg)

![同机位的住宅区、货站与主街昼夜实拍](Acceptance/Harvest-before-after.jpg)

[车辆近景和高密度场景](../../docs/architecture/alder-creek-coachwork.md) · [高密度版本数据](Acceptance/Coachwork-RTX5070.json) · [更早的主街](../../docs/architecture/alder-creek-main-street.md) · [影院和三位镇民的早期实拍](preview.png)

从影院门口向左看，可以找到薄荷绿双门车和 Marigold 烘焙坊。沿街经过 Valley Market 的水果摊，红色竖招下是 Redbird。进门向右看饮料机、派和吧台，出门按 F6 看蓝调时刻的橱窗和店招。影院门厅有金色扇饰和两间放映厅的帷幕。新加的五家店是带橱窗陈列的外景，路边车辆停放展示。

在绿车左侧车道对着车窗，可以看到浅色轮圈、座椅和街对面的倒影。走到印刷店东墙能查看砖缝和破损的砖边。路面有真实起伏，沿用原有的车道和过街坡道高程。[29 组拖动对照](../../out/coach/accepted/9d7ff099f396/Compare.html) · [冷启动加载回放](../../out/coach/accepted/9d7ff099f396/Residency.html)

本机发行记录包含素材和可执行文件身份、每项技术的开关对照、完整游览帧耗和反复切区的物理页用量。[M28–M35 验收](../../docs/architecture/milestone-28-35-closure.md) · [RTX 5070 测量数据](Acceptance/RTX5070.json)

玩家画面修订记录包含同机位的新旧截图、逐帧闪烁数据和普通启动器日志的保存位置。[画面与日志修订](../../docs/architecture/alder-creek-player-quality.md) · [街景、餐馆对照图](Acceptance/Street-and-diner-comparison.png)

最大化退出、银行与影院接缝、镜头轻转后的近景投影有独立的本机复测。[窗口与近景阴影](../../docs/architecture/alder-creek-window-and-shadows.md)

影院局部灯的选取、门厅间接光和餐馆区域卸载使用独立的亮度对照。普通玩家日志也记录灯组与光照预设变化。[相机移动时的光照](../../docs/architecture/alder-creek-local-lights.md)

可以从北侧人行道走入野地，或从北面进出 Cedar Heights。谷地和住宅坡地的高度场都来自实际显示的 Blender 三角面。[野地通行与 1080p、4K 帧耗](../../docs/architecture/alder-creek-terrain-performance.md) · [地形系统的后续开发](../../docs/architecture/landscape-roadmap.md)

区域切换和 4K 像素着色的同机前后对照，包含普通窗口帧率、低帧与完整逐帧记录。[小镇性能复测](../../docs/architecture/alder-creek-render-performance.md)

影院高模、清漆、可变半影、接触阴影、AO 和二跳 GI 均有玩家实拍及 GPU 对照。[上一版画质与帧率](../../docs/architecture/alder-creek-rendering-effects.md) · [上一版千万面展示](../../out/effects-focus/ultra/ReleaseStage/Game/Play.cmd)

## 游览

双击发行目录中的 `Game/Play.cmd`。WASD 行走，鼠标转向，E 推门、交谈和签访客簿，F6 切换午后与蓝调时刻。启动器把存档和临时文件放在发行目录旁的 `AlderCreekUserData` 下，重新出包后仍能继续游玩。命令行也可以直接运行根部的 `AntRuntime.exe`，用 `--save=<路径>` 和 `--resume` 选择存档。

每次双击都会在 `AlderCreekUserData/Logs/Player-*` 建立独立记录。按修改时间打开最近的目录，`runtime.log` 包含引擎输出、运行程序指纹、显卡、最近的场景和位置、窗口大小、移动输入及关闭原因。每条记录即时写盘。`launcher.txt` 记录开始、结束时间和进程退出码。直接启动 AntRuntime 时也可用 `--log=<文件>` 指定位置。

启动器默认以 1920×1080 打开窗口，按真实经过时间推进游戏，并用高精度定时器安排 60 Hz 呈现。`Play.cmd vsync` 使用显示同步，`Play.cmd uncapped` 同时关闭显示同步和软件限速，物理仍按真实经过时间推进。两种呈现模式均可与 `720p`、`new` 组合，彼此互斥。`uncapped` 会在 DXGI 支持时请求允许窗口撕裂，玩家日志和 `AntRuntimeResult.presentMode` 记录实际生效的模式。

玩家日志约每五秒记录一次 `Present cadence`，包含测得帧数、FPS、帧间隔的 P50、P95、P99、最大值和超过 33 ms 的帧数。首次呈现建立基准，最小化时结束当前采样段，恢复后的首帧重新建立基准。

直接给 `AntRuntime.exe` 传 `--frame-times=<新文件.csv>` 可连续记录 `frame,elapsed_us,interval_us`。`frame` 是从 1 起算的渲染帧号，`elapsed_us` 从首次成功的交换链呈现返回计时，`interval_us` 是相邻成功呈现返回的间隔。首行数据和恢复后的首个数据行的间隔留空。最小化的墙钟时间仍计入 elapsed_us，停止呈现期间不产生帧间隔。CSV 缓冲写入，并在运行中定期刷盘。该计时独立于 `--timings` 的 GPU 与详细跟踪。

源工程使用四个场景。Startup 保留相机、玩家、街道、可远眺的店面外墙和全局光照。CinemaQuarter、DinerInterior 和 CedarHeights 随玩家距离叠加或卸载。角色动作由 C# 根据小镇时钟选择，居民的平移、朝向、骨骼动作和门的开合均在游戏中执行。

## 从可编辑资产生成工程

正式项目是 [AlderCreek.antproject](AlderCreek.antproject)。场景、交互对象、游戏配置和美术源均随仓库保存。首次检出后，以下命令在原项目中还原大体积导入产物，随后生成两个可运行发行包。需要包含 AntEditor、AntImport、AntCook 和 AntRuntime 的同一份 Windows 构建，以及带 Cycles 和 glTF 导出器的 Blender。

```powershell
python -B Samples/AlderCreek/BuildTown.py --in-place --blender G:/Blender/blender.exe --tools G:/AntEngine/out/m28-m35/optimized --work G:/AntEngine/out/m28-m35/town --art G:/AntEngine/out/m28-m35/author-art --full-reference
```

在同一条命令末尾加 `--dotnet-root "C:/Program Files/dotnet"`，会同时生成可搬走的 `PortableStage`。AntCook 从这套安装中读取匹配的 .NET 10 运行库、许可和第三方声明，写入发行目录。搬走整个 `PortableStage` 后，仍通过里面的 `Game/Play.cmd` 启动。`Stage` 和 `ReferenceStage` 使用本机安装的 .NET 10。

用 AntEditor 打开项目，可直接修改演员、组件或材质实例。修改建筑或人物模型时，打开对应的 `.blend`，保留对象上的稳定 `antId` 和 `Export` 集合，再运行同一命令。首次导入使用 [身份清单](SourceArt/IdentitySeeds) 恢复场景引用的 UUID 和文件名，后续重导入复用原有资产。只还原资产时可用 `--through import`。省略 `--in-place` 会在工作目录下建立用于实验的独立项目副本。

本机的优化版 AntEditor 可以从仓库根目录直接打开源工程。

```powershell
& ./out/m28-m35/optimized/programs/AntEditor/AntEditor.exe --project ./Samples/AlderCreek/AlderCreek.antproject
```

脚本和 AI 可以经同一个场景文档接口修改资产。样例使用组件 ID 给店招设置材质，再给 Nora 的 C# 实例设置朝向、时间偏移和问候语，保存后从新进程重新打开并烘焙。[场景命令](../../docs/architecture/editor-command-line.md) · [完整示例](VerifyTownEdits.py)

每个已发布美术版本保留一份通过原生导入的压缩 GLB，记录源 `.blend`、导出桥和交换文件的哈希。同一份影院倒角模型在 Blender 5.3 单线程重复导出时，部分 UV 和切线会产生浮点差异。干净检出从[发布清单](SourceArt/Published/manifest.json)校验并还原确切字节。保存过的 Blender 文件会触发新导出。审好改稿后加 `--publish-art` 发布这一版，使用 `--reexport` 可以显式重跑当前导出器。

建筑和道具源文件在 [Architecture](SourceArt/Architecture)。南街的药房、五金铺、银行、旅馆和街尾水塔，以及住宅区与可通行坡道，都在 [Districts](SourceArt/Districts/README.md)。三位镇民的可编辑模型、肖像和职业动作在 [People](SourceArt/People/README.md)。餐馆铁路版画和影院海报使用 [矢量原稿](SourceArt/Artwork)。[来源记录](SourceArt/Architecture/Sources.json) 列出了引入的壁灯和字体。

Orpheum 门口的[溪谷浮雕](SourceArt/Architecture/OrpheumRelief.blend)使用 1,124,190 个三角面雕出铸字、远山、河槽、桤木叶脉和石座。整块浮雕使用一套独有的 4096² Base Color、切线法线和 ORM，区分裸铜、氧化铜、潮湿积垢和石灰岩孔蚀。棚沿的[镂空铸翼冠饰](SourceArt/Architecture/OrpheumCrest.blend)使用 553,600 个三角面和独有的 2048² 三图，铸翼和同心镜徽之间的空隙保留实际几何。两件都从原生 `Startup.antscene` 引用，网格通过 VG 分页，贴图通过 VT 分页。在 `VerifyTown.py --mode visual --views dedication dedication-oblique dedication-street marquee-crest` 中可以查看固定机位。

`BuildOrpheumRelief.py` 和 `BuildOrpheumCrest.py` 可以在 Blender 中从源绘制和压制贴图。以下命令将重建结果写到工作目录，便于与已保存的 `.blend` 比较。替换对应作者文件后，普通 `BuildTown.py` 流程会更新原生资源。

```powershell
& G:/Blender/blender.exe --background --factory-startup --disable-autoexec --threads 8 --python-exit-code 13 --python Samples/AlderCreek/SourceArt/BuildOrpheumRelief.py -- --work G:/AntEngine/out/orpheum-art/relief --output G:/AntEngine/out/orpheum-art/OrpheumRelief.blend
& G:/Blender/blender.exe --background --factory-startup --disable-autoexec --threads 8 --python-exit-code 13 --python Samples/AlderCreek/SourceArt/BuildOrpheumCrest.py -- --work G:/AntEngine/out/orpheum-art/crest --output G:/AntEngine/out/orpheum-art/OrpheumCrest.blend
```

独立的 Ultra 工程以 **2216 × 2392** 的雕刻网格生成 **10,619,766 三角面**，用更细的几何刻出锤击、铸件孔蚀和石材崩口。桤木溪常规场景使用 1,124,190 三角面的版本。下面的命令从源生成 `.blend`，经标准 GLB 和 AntImport 导入独立工程，再用 AntCook 生成展示包。

```powershell
$ultraWork = "G:/AntEngine/out/orpheum-ultra"
$ultraTools = "G:/AntEngine/out/m28-m35/optimized"
python -B Samples/AlderCreek/BuildUltraRelief.py --work $ultraWork --blender G:/Blender/blender.exe --tools $ultraTools
& "$ultraTools/programs/AntCook/AntCook.exe" "--project=$ultraWork/Project/Ultra.antproject" "--runtime=$ultraTools/programs/AntRuntime/AntRuntime.exe" "--stage=$ultraWork/Stage" "--cache=$ultraWork/CookCache"
```

已有导入结果时，用 `python -B Samples/AlderCreek/BuildUltraRelief.py --work $ultraWork --configure-only` 刷新展示路线和启动器。双击展示包的 `Game/Play.cmd`，镜头先展示浮雕全貌，再掠过铸字、山脊和河槽，约 25 秒后自动退出。日志、临时文件和进程工作目录在展示包旁的 `OrpheumUltraUserData`。

街外草地与 Cedar Heights 花园分别使用 `Foothills.antheight` 和 `CedarHeights.antheight`。`BuildTown.py` 从 `AntImport` 使用的同一份 GLB 读取格点和三角形对角线。常驻草地在 Ant 世界坐标覆盖 X −162 至 210 米、Y −188 至 204 米，边界碰撞贴合网格外沿。花园通过 Cedar Heights 场景平移到世界坐标，外围低于常驻草地约 2 厘米，两个地面从重叠区自然衔接。Cedar Heights 的 37 米加载半径按三维距离包住整个地形，最远包围盒角点仍有 3.18 米预取余量，离开 44 米后卸载。

以下命令比较发布网格与碰撞，检查当前玩家包进出草地、住宅区南北坡、四条地图边缘和新增街道障碍物。北侧路线可加 `--probe north --paced`，使用异步流送和实时帧进度。只有复现首次地形修订前的旧包坠落时才传 `--released`。

```powershell
python -B Samples/AlderCreek/TownTerrain.py --verify
python -B Samples/AlderCreek/VerifyTerrain.py --stage G:/AntEngine/out/m28-m35/town/PortableStage --work G:/AntEngine/out/terrain-fixed-proof
python -B Samples/AlderCreek/VerifyStreet.py --stage G:/AntEngine/out/m28-m35/town/PortableStage --work G:/AntEngine/out/street-contact-proof
```

## 渲染与实测

本项目开启 `FilmicToneCurve`，先在映射后的线性颜色上做空间抗锯齿，再调整暗部和高光。设置 `AerialExtinction` 为 `0.0065`，单位为每米。空气透视从 12 米外开始，到 42 米达到完整密度。这两项在没有指定的项目里默认关闭。

以下两个固定相机序列复现主街白天 15 个、蓝调时刻 7 个机位。每个机位停留 120 帧。每次输出的 `effects.json` 记录相机、包和截图哈希、绘制次数及虚拟资源采样。

```powershell
$stage = 'G:/AntEngine/out/m28-m35/town/Stage'
python -B Samples/AlderCreek/VerifyEffects.py --stage $stage --work G:/AntEngine/out/street-day --study street --lighting-preset afternoon --hold 120 --resolution 1600x900
python -B Samples/AlderCreek/VerifyEffects.py --stage $stage --work G:/AntEngine/out/street-night --study storefronts --lighting-preset blue-hour --hold 120 --resolution 1600x900
```

[Rendering.json](Config/Rendering.json) 定义探针间距、页面容量、几何误差和昼夜光照。Stage 保留虚拟页，同一程序支持 `--gi=on|off`、`--vt=on|off`、`--vsm=on|off`、`--vg=on|off` 和 `--lighting-preset=afternoon|blue-hour`。在分页包里关闭 VT 或 VG 时，有标记的资产会使用随包常驻的粗 mip 或几何回退层级。ReferenceStage 由相同工程和相同资产 ID 生成，包含完整纹理和完整刚体几何。

`VSMUpdatesPerFrame` 控制每帧可清除并重绘的阴影页数量。桤木溪设置为 `12`，`0` 允许重绘所有能放进 `ShadowPages` 页池的候选页。预算之外的失效页立即撤下映射，改用本帧的 coarse 阴影。帧回执分别记录候选、实际绘制、延期和复用页。

查切区卡顿时，从 `timings.json` 的 `additiveRegionChanges[].presented` 取实际帧号、fence、场景同步、GI 准备、上传字节和 GPU 时间。大于 600 的帧号也会记录切区归因。查细节迟迟不出现时，查看 `renderFeatures.frames[].virtualResources.pagePools` 中的 `srgb`、`linear` 和 `geometry`。每个池都有读请求、已读待上传页、驻留页和实际上传字节，可以分辨卡在读入、等待物理页或传输预算的情况。

自动化运行保留全分辨率 D3D12 交换链，隐藏游戏和子进程控制台，禁止测试窗口置顶。旧的 `--compact-window` 参数现按隐藏模式运行。性能脚本自动在独立工作目录中设为静音。运行脚本依然会消耗 GPU 和显存。手动双击 `Play.cmd` 可照常游玩。[最大化和还原测试](VerifyWindowResize.py) 会显示窗口，必须显式指定 `--interactive`，请单独安排在无人使用桌面时进行。

以下命令分别生成固定镜头、真实行走和渲染性能证据。固定镜头使用 D3D12 后缓冲原始像素和帧追踪。玩家巡检使用普通输入、碰撞与交互射线。性能路线按步行速度移动观察相机，使用真实异步调入，记录 CPU、GPU、呈现间隔和页面工作。

```powershell
python -B Samples/AlderCreek/VerifyTown.py --stage G:/AntEngine/out/m28-m35/town/Stage --reference G:/AntEngine/out/m28-m35/town/ReferenceStage --work G:/AntEngine/out/m28-m35/town-proof --mode visual
python -B Samples/AlderCreek/VerifyTown.py --stage G:/AntEngine/out/m28-m35/town/Stage --work G:/AntEngine/out/m28-m35/town-proof --mode walk
python -B Samples/AlderCreek/VerifyTown.py --stage G:/AntEngine/out/m28-m35/town/Stage --work G:/AntEngine/out/m28-m35/town-proof --mode performance --resolution 1920x1080
python -B Samples/AlderCreek/VerifyTemporal.py --stage G:/AntEngine/out/m28-m35/town/Stage --work G:/AntEngine/out/m28-m35/town-temporal --check-fixed
python -B Samples/AlderCreek/VerifyTemporal.py --stage G:/AntEngine/out/m28-m35/town/Stage --work G:/AntEngine/out/m28-m35/bank-temporal --subject bank --views lit --check-fixed
python -B Samples/AlderCreek/VerifyTemporal.py --stage G:/AntEngine/out/m28-m35/town/Stage --work G:/AntEngine/out/m28-m35/foyer-light-temporal --subject foyer-lights --views lit gi --check-fixed
python -B Samples/AlderCreek/VerifyTerrain.py --stage G:/AntEngine/out/m28-m35/town/Stage --work G:/AntEngine/out/m28-m35/town-terrain
python -B Samples/AlderCreek/BenchmarkCadence.py --stage G:/AntEngine/out/m28-m35/town/PortableStage --work G:/AntEngine/out/m28-m35/town-cadence --repeats 2
```

固定镜头包括影院浮雕、门厅、餐馆卡座、丝网门、居民和坡顶。GI 的离屏颜色反弹、遮挡及关灯对照使用 [独立 Cycles 工况](SourceArt/Reference/README.md)。[VerifyAuthoring.py](VerifyAuthoring.py) 检查 Blender 重导入、实例身份、原生撤销和真实铁网的渲染覆盖。

用下面的命令在同一玩家进程里反复跨越广场和坡顶。短促折返会触发取消，随后在两端停留供新区域就绪。每轮回执记录 DXGI 本地显存、静态 GI 存储、纹理与几何驻留页和阴影页。改用 `--backend null` 可以单独核对后台作业、资产持有者、脚本和句柄的长期变化。

```powershell
python -B Samples/AlderCreek/SoakRegions.py --stage G:/AntEngine/out/m28-m35/town/Stage --work G:/AntEngine/out/m28-m35/gpu-soak --backend d3d12 --cycles 16 --hz 20 --dwell 6
```
