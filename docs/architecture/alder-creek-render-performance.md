# 桤木溪的切区开销与 4K 帧耗

2026 年 12 月 4 日，Windows x64、RTX 5070、驱动 32.0.15.8129，D3D12 优化构建。玩家入口沿用原位置。三种包分别与自己的上一版逐条比对，613 条内容资产记录完全一致。VG、VT、VSM 和动态间接光照全部启用。[玩家入口](../../out/m28-m35/town/PortableStage/Game/Play.cmd) · [便携包](../../out/m28-m35/town/AlderCreek-Win64-186fe6427534.zip) · [完整数据](../../Samples/AlderCreek/Acceptance/RenderPerformance-RTX5070.json)

## 普通玩家窗口

旧包和新包在同机交替执行，每种分辨率和限帧组合各两轮，每轮记录 600 次成功的 DXGI Present。下表合并每轮第 121–600 帧的间隔，共 960 个样本。1% Low 是最慢 1% 帧平均耗时的倒数。窗口仍按原生分辨率渲染，测量关闭 GPU 计时及截图回读。默认启动器限 60 FPS，可用 `Game/Play.cmd uncapped` 实玩对照。[原始玩家记录](../../out/perf-focus/accepted/e47e446a22f5/exact-visible/results.json)

| 分辨率 | 模式 | 平均 FPS | 1% Low FPS | P99 毫秒 | 最长毫秒 | 超过 33.3 毫秒的帧 |
|---|---|---:|---:|---:|---:|---:|
| 1920 × 1080 | 解除限帧 | 185.7 → 208.0 | 26.0 → 61.5 | 13.0 → 12.3 | 89.5 → 25.3 | 4 → 0 |
| 1920 × 1080 | 限 60 FPS | 59.6 → 60.0 | 35.9 → 56.0 | 17.6 → 17.7 | 67.1 → 18.2 | 2 → 0 |
| 3840 × 2126 | 解除限帧 | 91.2 → 125.7 | 32.1 → 60.6 | 21.6 → 12.5 | 64.4 → 23.2 | 2 → 0 |
| 3840 × 2126 | 限 60 FPS | 50.9 → 60.0 | 23.2 → 54.8 | 36.2 → 17.6 | 70.2 → 21.0 | 75 → 0 |

包含开场最初 120 帧时，新版实测的最慢一帧为 48.2 毫秒，出现在 3840x2126 的第 5 帧。脚本在开场移动窗口并校正 Windows 客户区，每次记录实际像素尺寸与所有尺寸变更。另一趟同进程 CPU/GPU 计时中，4K 开场最慢的第 5 帧耗时 49.8 毫秒，该帧 GPU 用时 5.2 毫秒，包含 HUD、音频和玩法显示更新的 CPU Presentation 阶段用了 35.2 毫秒。[逐帧原始记录](../../out/perf-focus/accepted/e47e446a22f5/exact-visible/after/3840x2126-uncapped/run-1/present.csv) · [开场同帧归因](../../out/perf-focus/accepted/e47e446a22f5/startup-exact-4k/correlation.json)

![两个分辨率下真实玩家窗口的逐帧耗时](../../Samples/AlderCreek/Acceptance/Render-performance-frame-times.png)

异步测试保留了玩家会遇到的加载差异。两轮 1080p 解除限帧运行中，旧版在第 191、189 帧发布影院，新版在第 207、215 帧发布影院。另一组测试在渲染第一帧前等两个实景区域全部就绪，以相同画面工作量测解除限帧结果。1080p 为 **176.8 → 189.0 FPS**，3840 × 2126 为 **89.6 → 119.6 FPS**。[内容全部就绪的玩家记录](../../out/perf-focus/accepted/e47e446a22f5/exact-settled/results.json)

## 切区与首次看到居民

UE 也会收集组件可能用到的绘制管线并提前异步编译。桤木溪按已解码网格的实际材质段、覆盖材质、蒙皮和阴影状态收集组合，再用同一个缓存服务预热与绘制。[Epic 的 PSO 预缓存说明](https://dev.epicgames.com/documentation/en-us/unreal-engine/pso-precaching-for-unreal-engine)

同一个程序关闭区域管线预热后，首次绘制带骨骼的角色时，两条原生网格管线每条在绘制线程上花了 4.7–5.1 毫秒。另用独立进程复测，每条耗时为 165.2–176.6 毫秒。启用预热后，独立进程中同样的两条管线每条在后台花了 167.1–179.2 毫秒。实测耗时受驱动缓存状态影响。材质、蒙皮和阴影所需的实际组合就绪后区域才发布。影院在四次正常环境的异步分析运行里等渲染资源就绪用了 13.8–21.0 毫秒，期间主线程继续呈现。已创建的组合可以跨区域重用。初始场景在首帧前预建所需管线。[按需创建](../../out/perf-focus/accepted/e47e446a22f5/new-process/lazy/engine.log) · [后台创建](../../out/perf-focus/accepted/e47e446a22f5/new-process/prewarm/engine.log) · [常规环境对照](../../out/perf-focus/accepted/e47e446a22f5/profile/lazy-3840x2126/engine.log)

| 发布工作 | 上一版 | 本次 |
|---|---:|---:|
| 影院，整帧 CPU 到提交 | 82.7–98.8 ms | 22.5–26.6 ms |
| 餐馆，整帧 CPU 到提交 | 57.8–69.1 ms | 17.5–19.2 ms |
| 影院，构建活动角色 GI 几何 | 29.2–32.2 ms | 5.6–6.3 ms |
| 餐馆，构建活动角色 GI 几何 | 30.6–32.0 ms | 3.8–5.0 ms |
| 单帧纹理预上传峰值 | 85.3 MiB | 15.3 MiB |

流送线程在解码时准备蒙皮几何的 GI 拓扑和遮罩纹理的 alpha。发布时使用角色当前姿势及实际材质。新增居民只上传新增的动态几何，保留角色的数据在 GPU 内复用。网格按范围准备，纹理按 mip 和行分批传输，共享每帧的准备预算。本次四次异步分析中，两处区域发布帧的同步网格和纹理上传均为 0 字节。[影院与餐馆的逐帧归因](../../out/perf-focus/accepted/e47e446a22f5/profile/after-1920x1080-1/measured.json)

## 4K 着色与纹理驻留

真实异步路线中主表面着色 GPU P95 从 14.2–15.1 毫秒降至 7.6–7.7 毫秒。局部灯的空间网格只排除不可能照到该处的灯。虚拟纹理页变化时预先算好可用的上级页，同一组 GPU 线程合并重复的反馈写入。写深度的不透明虚拟材质可以跳过已被挡住的片元。遮罩、玻璃和阴影保留各自的覆盖规则。同一 exe、3072 页、场景已就绪的两轮对照中，全部启用的主着色 P95 为 7.6–7.8 毫秒，切回旧的逐像素路径为 12.8–12.9 毫秒。各开关的收益受彼此影响。[同包对照](../../out/perf-focus/accepted/e47e446a22f5/ab)

| 同一包一次改一个条件 | 4K 主着色 P95，两次运行 |
|---|---:|
| 全部开启 | 7.6–7.8 ms |
| 不透明 VT 放到后期深度测试 | 10.2–10.2 ms |
| 每个像素遍历整张灯列表 | 8.7–8.8 ms |
| 分别写每个像素的页反馈 | 8.1–8.1 ms |
| 逐级查找纹理上级页 | 7.7–7.8 ms |

小镇在每个纹理格式池中预留 3072 页。两座纹理图集合计从 7.75 增至 121.82 MiB。相同 4K 路线上，每帧反馈中缺少的页从平均 881 降至 279。独立的容量实测中，4096 页与 3072 页的缺页数基本相同。这一配置用于桤木溪样例，其他项目可以独立设定页池。[容量扫描](../../out/perf-focus/sizing)

同包复测时可以通过 `--render-overrides` 指定 `ResolveTexturePages`、`CoalesceTextureFeedback` 和 `TexturePages`。`ANT_RENDER_DISABLE_EARLY_VT_DEPTH=1`、`ANT_RENDER_DISABLE_LOCAL_LIGHT_GRID=1`、`ANT_RHI_DISABLE_REGION_PIPELINE_PRECACHE=1` 分别回到旧的深度、灯列表和区域管线路径。`ANT_RHI_TRACE_PSO_CREATES=1` 在原生日志中记录管线键、创建阶段、线程和耗时。[窗口基准脚本](../../Samples/AlderCreek/BenchmarkCadence.py)

## 功能与画面复测

Debug 和优化构建各通过 25 项相关 CTest。GPU 回读逐像素比对了虚拟页缺失、有上级页和页被换出后的采样与反馈，另测了普通、不透明遮挡与 alpha 遮罩绘制。影院门厅复测了转动相机时的直射与间接光，银行立面复测了画面和阴影。野地路线的 6 个点全部走通。帧率数据来自本机，本轮没有同场景的 Unreal 帧率对照。[门厅](../../out/perf-focus/accepted/e47e446a22f5/foyer-lights/lit/measurements.json) · [银行](../../out/perf-focus/accepted/e47e446a22f5/bank/lit/measurements.json) · [野地](../../out/perf-focus/accepted/e47e446a22f5/terrain/receipt.json) · [发行身份](../../out/perf-focus/accepted/e47e446a22f5/delivery.json)
