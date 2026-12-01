# Phase 3 验收 · 检修站

M17–M26 以一个 Windows x64 游戏工程贯通了外部资产导入、布景、C# 玩法、渲染、声音、中文 HUD 与发行。工程里有入口气锁和涡轮机房两个区域，含五个可选检修台、两种结局和返回入口的终端。[编辑与运行检修站](../../Samples/RepairStation/README.md) · [原制作计划](phase-3-production-roadmap.md)

按本次约定，开发、独立作者操作、玩家窗口操作、重新解压和长时间运行都在同一台机器完成。参考环境为 Windows 10 19045、Core Ultra 7 265K、RTX 5070、驱动 581.29、Visual Studio 2026、CMake 4.3.2 和 x64 .NET 10.0.12。引擎与样片、构建树、缓存、符号和验收输出使用 G 盘。

## 里程碑与普通使用入口

| 里程碑 | 交付与验证 |
| --- | --- |
| M17 工程与编辑手感 | GUI 和 `AntEditor --new-project` 使用同一工程服务。测试从已存在的中文空目录创建工程、保存新场景、Cook 并启动。重复的网格、材质与预制体使用按对象登记的事务和依赖，保留撤销、失败回滚、磁盘指纹与模板外部变更检查。[工程和编辑命令](editor-command-line.md) · [生产场景基准](../../tests/Editor/PrefabAuthoringScale.cpp) |
| M18 可玩灰盒 | 窗口键鼠进入项目动作映射，60 Hz 模拟执行角色移动、胶囊扫掠、滑移、台阶、射线和触发进入/离开。玩家可拾件、开门和跨区。失焦释放按键，暂停、步进和恢复都有固定步回执。[玩法查询](../../engine/Runtime/GameFramework/Public/GameplayQueries.h) · [窗口验收](../../tests/Integration/VerifyRepairStationWindow.py) |
| M19 外部内容 | `AntImport` 和资产浏览器共用 glTF/GLB/PNG 导入服务。支持多材质段、UV 与切线、镜像坐标变换、mip、稳定子资产 ID 和显式重名映射。热重导入可增删材质段、换到新纹理，在提交后释放旧引用；独立持有和损坏载荷有回滚用例。[格式与边界](content-import.md) · [真实导入与重导入回归](../../tests/Asset/ContentImportTests.cpp) |
| M20 流送与 Cook | 按清单索引，后台读取、验证、解码；游戏线程发布世界，渲染器在自己的阶段绑定上传资源。重复请求共享作业，取消旧世代不会发布过期结果。新 stage 的文件发布数与实际派生构建数分开记录。[包流送](../../engine/Runtime/GameFramework/Public/PackageAssetStream.h) · [千资产端到端测试](../../tests/Integration/VerifyStreamingCook.py) |
| M21 布景与试玩 | 视口提供拾取、移动旋转缩放、多选、轴面工具、吸附和材质分配。隔离试玩使用未保存内容，停止后返回原编辑世界。干净源工程通过工具侧共享服务编译项目 C#，冷/暖试玩和独立 Cook 复用程序集。v2 协议公开能力描述、预演、文档版本、磁盘冲突与事务结果。[干净工程托管试玩验收](../../programs/AntEditor/VerifyViewportManagedPlay.cmake) · [共享构建服务](../../engine/Tools/GameBuild/CMakeLists.txt) |
| M22 帧与资源 | D3D12 时间戳按提交帧号与 fence 配对，CPU/GPU 可分别导出 Perfetto 轨迹。网格按材质段绘制，纹理描述与上传保留各级 mip。内建 Shader 同时包含经反射校验的 SM5/DXBC 与 SM6/DXIL。带有宽度填充的 GPU 回读只复制每行实际像素。[真实帧基准](../../tests/Renderer/Phase3FrameBenchmark.cpp) · [运行时计时](../../programs/AntRuntime/src/RuntimeFrameTrace.cpp) |
| M23 照明与画面 | 场景以线性 HDR 绘制，独立色调映射 pass 处理曝光。方向光按接收区确定阴影覆盖，保留真正贡献的画外投影体。两个样片区域均使用线性反射环境图、局部点光和聚光。当前前向视图最多选用八个局部灯。[GPU 数值与图像夹具](../../tests/Renderer/Phase3RenderProof.cpp) |
| M24 项目脚本与存档 | 项目组件通过版本化原生 ABI 接收动作、触发与场景命令。测试在工程新增一份 C# 源码，常规 Cook 会重编程序集并在游戏里收到新事件。过期句柄、组件销毁、托管异常、跨进程读档和 v1→v2 迁移均有进程级用例。音量单独写入用户设置。[项目玩法](../../Samples/RepairStation/Game/README.md) · [程序集增量验收](../../tests/Integration/VerifyRepairStationPackage.py) |
| M25 角色、声音和界面 | 原生资产带 11 关节维修机器人和两段可混合动画。GPU 蒙皮结果与 CPU 姿态比较，离开视野再进入仍正常。Windows 音频设备播放有方位衰减的单次音效，后台用循环缓冲读环境声。中文游戏 HUD 与开发 UI 分开，可捕获包含透明度的实际画面。[原始素材](../../Samples/RepairStation/SourceArt/README.md) · [微软 XAudio2 流式声音接口](https://learn.microsoft.com/en-us/windows/win32/xaudio2/how-to--stream-a-sound-from-disk) |
| M26 作者和玩家验收 | 第二位代理作者通过公开工具从空工程独立导入压力门、摆十扇门、批量对齐、覆盖材质、撤销重做、重开、Cook 及 D3D12 运行。独立玩家进程以指定游戏窗口的 Win32 消息交互、调整尺寸、失焦、暂停、读档。发行 ZIP 逐文件核验后，在另一中文目录解压并以包内 .NET 启动。[跨进程玩法验收](../../tests/Integration/VerifyRepairStationGameplay.ps1) · [发行包长跑](../../tests/Integration/SoakRepairStation.py) |

## 测量结果

| 项目 | 本机结果 |
| --- | --- |
| 构建与回归 | Debug 75/75。RelWithDebInfo 79 项通过、1 项完整内存跟踪探针按配置跳过。另一个关闭内存跟踪的 Release 构建，5 个基础套件通过。Core 内部真实跨卷用例因工作目录和临时目录同在 G 盘而跳过。 |
| 编辑 1,000 个双组件预制体 | 真实网格、材质、纹理，3 次预热和 30 组测量。放置、删除、撤销 p95 分别为 **20.69、9.80、8.34 ms**，保存与暖重开为 **756.83、227.71 ms**。首次冷打开单样本 1029.96 ms。 |
| 实际视口拖动 | 1,000 个带网格的预制体，分别选中 1、10、100、1,000 个。30 帧预热后采 60 帧，持续拖动时视口 CPU p95 为 0.0029、0.0053、0.0307、0.3388 ms。拖动期间文档与历史保持稳定。释放合并为一次可撤销事务，单选和全选的释放提交分别约 111 和 666 ms。 |
| 1,000 条资产记录 | 冷 Cook 构建 1,000 项，完全重复构建 0 项，修改一张纹理重建 1 项。破坏一份缓存记录也只重建 1 项。首区打开只读 9 个资产，延后区域的实际载荷读取数为 0。破坏二区文件后，切区失败，原区仍可 Tick，整包验证准确报告损坏文件。 |
| 1,000 个双材质段摆件 | 1920×1080，预热 120 帧、记录 600 帧；可见数 638–750。正常模式 CPU 关键路径 p95 **7.01 ms**，GPU p95 **0.67 ms**，满足 8 与 12 ms 的参考预算。启用 D3D12 调试层与图报告时分别为 16.65 与 0.83 ms。单独开垂直同步时分别为 6.18 与 0.95 ms。 |
| 检修站真实路线 | 生产游戏的已知深度检修输入是 2,025 个固定步，完成 5 个面板、2 次拾件和 2 次开门。主线在 30/60/144 Hz 下一致。游戏首帧、区域交接、CPU/GPU 分位与长帧均可按区域查询。模拟输入已知解的用时和人类首次探索时长应分别解读，本次没有采集真人首玩时长。 |
| GPU 正反例 | 移动无贡献的画外物体 X=17→1700，原生 Gallery 两张回读逐像素一致。灰卡直接光 116，曝光提高 1 EV 后为 148，关闭直接光为 0。粗糙度改变环境采样级别，近远重复纹理采到不同 mip。蒙皮混合形心参考值为 0.364。[阴影与接收点测试](../../tests/Renderer/DirectionalLightingProof.cpp) |
| 发行物 | 37 个原生资产，192 个私有 .NET 文件，全包 249 个文件。相同工具的冷、暖 Cook 输出相同清单。干净 Git 源码签出的 37 个资产及 Shader 与发行包逐字节相同；原生 EXE 与 C# DLL 在两个构建目录中的哈希有差异，两份程序均在同机独立启动。 |

### 30 分钟稳定性

构图阶段曾在每帧遗留纹理和缓冲区名称分配。MSVC 14.51 下，导入时将字符串条件表达式直接用于聚合初始化可以独立重现。生产代码改用具名资源记录，显式转移名称并补齐默认值。单个资源的长名、短名、显式名和默认名均加入 Debug CRT 活跃分配回归。相同的 529 绘制负载连续 3,000 个完整帧，修正前多出 537,000 个堆块、18,336,000 字节；修正后两个增量都为零。另修正了环境纹理在异常展开时由错误分配器回收的问题。[RenderGraph 导入测试](../../tests/RenderCore/RenderGraphTests.cpp)

带生命周期探针的独立包在 NullRHI 下运行 1,819.96 秒，走过 108,000 个固定步和 59 次探针循环切关，结束时 CLR 活跃组件归零。

最终外置发行包另按普通玩法输入在 RTX 5070 上运行 **33 分 18 秒**。使用包内 .NET、真实时间推进和 1920×1080 初始窗口，期间缩小和恢复窗口两次，并发送一次失焦/恢复。游戏完成 108,000 个模拟步、105 次区域激活（含首次进入）和 108,050 次呈现，全部 GPU 帧按 fence 匹配，退出时托管组件数为零。

200 次进程采样中，第 5–10 分钟的私有内存中位数为 **364.1 MiB**，最后 5 分钟为 **380.1 MiB**，增长 **16.0 MiB**，通过同机 64 MiB 回归门槛。相同测法下，修复前增长 342.9 MiB。最终进程工作集峰值为 348.3 MiB。[采样与判定方法](../../tests/Integration/SoakRepairStation.py)

成品清单 SHA-256 为 `7f483707281017445875b3e80f41e44428f95f5053d0d4b05da70419ba1137ca`，独立 ZIP 的 SHA-256 为 `3a7d41fe8ffa477ecb9631d75db9ec501c8b5286c82baa518537f5413a14dece`。

### 适用范围

验收覆盖本机 Windows x64 D3D12 与 NullRHI。千摆件开启调试层时，CPU 高于正常发行模式的 8 ms 目标。目前导入能力表限定了受支持的 glTF 几何、材质、图像与动画子集。实际交付包携带的引擎、程序集和着色器以清单里的 SHA-256 为准。[导入能力表](content-import.md)

## 复跑入口

- 完整 CTest 包含 `AntPrefabAuthoringScale_Production1000`、`AntStreamingCook1000`、`AntContentImportTests`、`AntEditorViewportManagedPlay`、`AntPhase3RenderProof` 与 `AntRepairStationPlayable`。
- 在优化构建的 `tests` 目录运行 `AntPhase3FrameBenchmark.exe <report.json>`。可独立附加 `--diagnostics` 或 `--vsync`，回执同时保留每帧绘制度量与 GPU 队列时间。
- 使用 `python tests/Integration/MakeStationExploration.py route.json` 生成纯玩家输入，再运行 `AntRuntime.exe --rhi=d3d12 --render-hz=60 --replay=route.json --resolution=1920x1080 --timings=timings.json`。CPU 与 GPU 各自的时钟域、fence 和帧号写入 Perfetto 可读文件。
- 发行入口、打包参数和中文 HUD 截图在[样片说明](../../Samples/RepairStation/README.md)中。本机汇总回执位于 `out/phase3-m17-m26/verification.json`。
