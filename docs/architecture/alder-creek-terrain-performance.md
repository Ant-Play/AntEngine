# 桤木溪野地通行与帧耗实测

2026-12-04，Windows x64、D3D12、RTX 5070。本次发布的 613 项资产中有两份新增的原生高度场。607 项模型、纹理和材质的包记录与反馈版本完全相同，两个版本使用同一份内置着色器二进制。[启动桤木溪](../../out/m28-m35/town/PortableStage/Game/Play.cmd) · [便携 ZIP](../../out/m28-m35/town/AlderCreek-Win64-da682ba855e5.zip) · [可携带的测量数据](../../Samples/AlderCreek/Acceptance/TerrainAndFrameTimes-RTX5070.json)

## 离开街道后的地面

10:55 的玩家日志记录了窗口最大化到 3840×2126。第 3,211 帧脚底仍在 `Z=0.001 m`，第 3,511 帧已经降到 `−38.747 m`。旧包的草地和山丘是可见静态网格，角色可碰的地面主要来自道路、台阶和建筑的手工碰撞体。用原玩家控制器重走，从起点到北侧人行道的三个检查点均通过，第四个草地点无法接地，等待超时时脚底已到 `−218.15 m`。[反馈会话日志](../../out/m28-m35/town/AlderCreekUserData/Logs/Player-5403-3926/runtime.log) · [旧包步行回执](../../out/terrain-field/old/walk/walk.json)

现在导入时从实际显示的 GLB 三角面提取 `.antheight`，记录 XY 采样、16 位高度、局部坐标系以及每格的对角线和洞。静态网格继续承担显示。独立的 `HeightfieldColliderComponent` 接入角色胶囊和射线查询，随着所属场景发布和卸载。392 × 372 m 的谷地常驻，Cedar Heights 坡地从北面进入前预取，加载球到最远包围盒角点留出 3.18 m。高度误差取源网格三角形内部 188,992 个样本，谷地最大 0.265 mm，住宅坡地最大 0.038 mm。[源地形对照](../../out/terrain-field/accepted/22f0816c9d22/source-heights.json) · [UE 5.8.3 源码核对与长期路线图](landscape-roadmap.md)

实际 D3D12 玩家从影院出发，过街、进入野地、走到反馈坐标再原路返回。六个检查点都接地，反馈坐标处脚底 `−0.239 m`，返回人行道时 `0.022 m`，全程 805 次成功呈现。角色可以上 0.261 m 的真实路沿。超过 0.29 m 的台阶及车辆高度盒体有单独的阻挡回归。南坡上行和北坡进出还单独覆盖了异步加载、折返和卸载。有限谷地的四个外缘均验证了角色在边界前停止、脚底保持接地。[可见玩家步行回执](../../out/terrain-field/accepted/22f0816c9d22/live-walk/verified.json) · [北坡正常异步路线](../../out/terrain-field/accepted/22f0816c9d22/north-async/north/walk.json) · [四边阻挡与坡地回执](../../out/terrain-field/accepted/22f0816c9d22/terrain/receipt.json)

## 帧率与长帧

相机来自反馈会话落空前的日志采样点。在一条 600 帧的路线内插值回放，区域保持正常异步加载，GI、VG、VT 和 VSM 全部开启。每个配置两次独立启动，后一次反转测试顺序。下表合并每次第 121–600 帧，共 960 个有效间隔。使用完整原生分辨率，保留窗口一角可见。时间取自成功的 DXGI `Present` 返回，测量时关闭图像回读和 GPU 详细计时。这一指标描述应用提交画面的节奏，显示器扫描输出是另一个测量点。1% low 使用最慢 1% 帧的平均耗时取倒数。[相机路线](../../Samples/AlderCreek/Acceptance/TownCadenceCameras.json) · [逐次统计和 CSV 索引](../../out/terrain-field/accepted/22f0816c9d22/visible-cadence/results.json)

| 分辨率和模式 | 平均 FPS | 1% low FPS | 帧耗 P95 | 帧耗 P99 | 最长帧 |
| --- | ---: | ---: | ---: | ---: | ---: |
| 1920×1080，默认 60 Hz | 59.8 | 36.8 | 17.42 ms | 17.63 ms | 64.96 ms |
| 1920×1080，解除限帧 | 192.8 | 26.9 | 8.72 ms | 12.51 ms | 87.56 ms |
| 3840×2126，默认 60 Hz | 59.3 | 32.7 | 17.94 ms | 19.20 ms | 76.15 ms |
| 3840×2126，解除限帧 | 96.6 | 34.9 | 16.97 ms | 18.45 ms | 65.52 ms |

1080p 无限帧组的 960 个间隔中，269 个达到单帧 3.33 ms 的预算，10 个达到 2 ms。最大化分辨率的 960 个间隔都超过 3.33 ms。从原入口启动后保持开场机位，解除限帧模式的一个五秒窗口实测 269.6 FPS。视角和区域加载会显著影响玩家实际得到的帧率。[默认启动日志](../../out/m28-m35/town/AlderCreekUserData/Logs/Player-19889-6417/runtime.log) · [解除限帧启动日志](../../out/m28-m35/town/AlderCreekUserData/Logs/Player-19925-26345/runtime.log)

![两种分辨率下原生窗口逐帧耗时](../../Samples/AlderCreek/Acceptance/Terrain-frame-times.png)

**区域加载时的顿挫。** 单独开启引擎分析器做同路线前后对照。旧包 1080p 无墙钟限帧的两次运行，影院区域激活帧为 135.1、138.9 ms。第一轮 GPU 在对应帧仅用 4.45 ms，CPU 同步场景用了 57.4 ms，其中首次上传纹理 261,007,984 字节。餐馆激活又集中上传 94,661,472 字节。修订后，校验和解码完成的材质纹理可按区域票据预传，发布时复用同一 GPU 资源。两次影院激活帧降为 91.7、88.6 ms，餐馆由 79.7、73.8 ms 降为 56.3、54.1 ms，区域发布帧中的首次纹理上传字节均为 0。[旧包提交帧](../../out/terrain-field/old/1920x1080-uncapped-detail-1/detail-summary.json) · [当前包提交帧](../../out/terrain-field/accepted/22f0816c9d22/profile/1920x1080-uncapped-detail-1/detail-summary.json)

**持续渲染的成本。** 300 FPS 的整帧预算为 3.33 ms，500 FPS 为 2 ms。在最大化分辨率的两次无限帧详细采样里，仅主表面着色通道的 GPU P95 就约 13.5 ms，完整 GPU 帧 P95 为 16.5–16.7 ms。这里要计算材质、纹理页采样、近景阴影、间接光探针和局部灯。单项技术开关只用于诊断，交付包的画质沿用原配置。[4K 通道计时](../../out/terrain-field/accepted/22f0816c9d22/profile/3840x2126-uncapped-detail-1/timings.json)

切区仍有可见的长帧。角色 GI 移动几何首次准备仍约 28–31 ms，网格上传和场景实例化也占用主线程，最大的一张纹理仍以 85.3 MiB 整张上传。下一轮应先做角色 GI 代理的可复用派生数据和网格分批准备，以影院、餐馆激活帧低于 33.3 ms 作为第一道验收，再针对全分辨率主表面着色逐项复测。普通 `Play.cmd` 会记录最近约五秒的 FPS、P95、P99、最长帧和超过 33 ms 的次数，`Game/Play.cmd uncapped` 可以带真实时间步实玩对照。
