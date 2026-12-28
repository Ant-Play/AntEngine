# 桤木溪主街与两处室内改造

2026 年 12 月 15 日 · [本机启动器](../../out/m28-m35/town/PortableStage/Game/Play.cmd) · [便携包](../../out/m28-m35/town/AlderCreek-Win64-5bc394bcb95c.zip) · [22 组可拖动的同机位实拍](../../out/alder-finish/accepted/1de41a788b34/Compare.html) · [验收记录](../../Samples/AlderCreek/Acceptance/StreetPolish-RTX5070.json)

从影院广场看向对街，近处是双向道路、斑马线和路边停车带。北面一排新店从书店延伸到理发店，红色 DINER 招牌标出 Redbird 的位置。街道尽头转入松林，谷地的作坊和筒仓补足山脚的轮廓。游戏默认读取已有存档。要看开场视角，可在玩家包的 Game 目录执行 `Play.cmd new`。

![左列上版，右列本版。从上到下为影院广场、蓝调时刻的烘焙坊、餐馆吧台和影院门厅。](../../Samples/AlderCreek/Acceptance/MainStreet-before-after.jpg)

## 视线能到的地方

| 位置 | 可检查的细节 | 交互范围 |
| --- | --- | --- |
| 北街 | 遮阳篷有条纹和卷边，二层有窗套、百叶和花箱。蛋糕摆在不同高度的托盘上，果摊在橱窗外侧。 | 五间新店为外景，门和店内没有新玩法。 |
| 停车带 | 三辆双门轿车和两辆皮卡带车厢、方向盘、玻璃、灯罩和轮毂。车身按两侧轮胎位置拟合横坡。 | 车辆静止，有阻挡。两处斑马线可通行。 |
| Redbird | 从右侧柜台可见饮料机、糖浆架、派、纸巾和餐具。 | 进出、与 Nora 交谈和送货巷路线沿用原有逻辑。 |
| Orpheum | 帷幕上方有厅号，墙面有压条、扇形装饰、壁灯和海报，柜台与步道之间铺了地毯。 | 可进门厅，放映厅入口为布景。 |
| 谷地 | 街树有收细的枝干和叶簇，路边的针叶树分层生长，弯道旁有细草、护栏和标记。 | 使用静态植被。远处山脊保留低面数树群。 |

## 制作与渲染

[MainStreet.blend](../../Samples/AlderCreek/SourceArt/Districts/MainStreet.blend) 新增 740,908 个源三角形，[Dressing.blend](../../Samples/AlderCreek/SourceArt/Architecture/Dressing.blend) 新增 173,238 个。两者合计 914,146 个。包含人物和既有建筑在内，[标准项目的 16 份源资产](../../Samples/AlderCreek/SourceArt/AssetInventory.json) 共 4,198,985 个。独立的千万面浮雕展示沿用上一版。

主街常驻。餐馆和影院新增陈设跟随原有区域装卸。三份被修改场景保留了全部 543 个原组件的 ID 和属性。四份变更的 Blender 源通过发布清单还原到空目录后，原生导入的 564 个资源逐一核对了 ID、文件名和内容。美术重建说明见[街区源文件](../../Samples/AlderCreek/SourceArt/Districts/README.md)。

材质增加柏油骨料、轮迹和裂缝，独立调整铺砖、路缘与地毯的基色。本版导入器读取 [glTF 自发光强度](content-import.md)。橱窗、路灯和霓虹招牌另配 15 盏点光源。空气透视从 12 米外起效，明暗曲线在空间抗锯齿之后处理高光与暗部。新参数由[小镇渲染配置](../../Samples/AlderCreek/Config/Rendering.json)启用。软阴影位于完整驻留页的内部时复用页地址，靠近边缘、过渡区和缺页时保留跨页查询。

同一个 1600 × 900 的午后开场镜头，取第 120 帧。这里用提交量描述光栅化工作，遮挡物背后的三角形也可能计入。

| 观察项 | 上版 | 本版 |
| --- | ---: | ---: |
| 可见图元 | 74 | 140 |
| 表面绘制调用 | 290 | 603 |
| 非虚拟几何表面三角形 | 553,032 | 1,231,875 |
| VG 选中三角形 | 67,246 | 67,246 |
| 直射光和 GI 收到的局部光源 | 17 | 32 |

开场机位最后 24 帧内，VT 驻留页数的中位数为 1,764，缺失页中位数为 0。相机切换时仍有临时粗层级回退。VG、VT、VSM、接触阴影、AO 和二跳 GI 全部启用。新增车、店面和大部分街道陈设走普通网格路径，原有影院高模继续使用虚拟几何。

## 本机验证

* 便携包共 1,203 个文件，压缩后 742,220,077 字节。正式目录的 `Play.cmd` 与 `Play.cmd uncapped` 均正常启动、呈现和退出。解压副本在不限帧模式下将客户区从 1920 × 1080 放大到 3840 × 2126，再恢复到 1920 × 1080，完成 1,800 次呈现。另一次 D3D12 异步运行从人行道走到草地并返回，6 个路点均接地，完成 805 次呈现。[窗口记录](../../out/alder-finish/accepted/1de41a788b34/zip-resize.json) · [野地行走记录](../../out/alder-finish/accepted/1de41a788b34/zip-field-walk/walk.json)
* Debug 和 Optimized 各通过 26 项有针对性的 CTest，包含导入、材质、打包、D3D12、虚拟渲染和光照。
* 通过 Null RHI 走完 59 个路点，重启后恢复存档。另走了草地、两侧进出住宅区和四个地形边界。[街道碰撞测试](../../Samples/AlderCreek/VerifyStreet.py)检查 214 个碰撞盒和 15 盏灯的布局。玩家胶囊分别停在车身、果摊、烘焙坊前，保持接地。测试还独立读取两份发布 GLB，从柏油路横断面插值计算车轮间隙。20 个轮胎接触点各下压 1 毫米，容差为 2 毫米。
* 银行接缝和瓷砖边缘各自的固定镜头测量为零变化。前后轻移时，任一 RGB 通道变化超过 8 级的像素峰值占比低于 0.45%。影院旧问题机位往返时，直接光和 GI 收到相同的 32 盏灯。检查帧的灯组成员不变，局部光源变化引发的探针失效数为 0。两项检查只覆盖所选机位。
* [昼夜巡检](../../Samples/AlderCreek/VerifyEffects.py)提供 `street` 和 `storefronts` 两条固定机位路线。上版和本版的相机文件哈希一致。屏幕截图取自各包的 D3D12 读回，关闭界面，每个位置停留 120 帧。标准包和便携包共有 1,009 个字节相同的文件，包含运行程序、着色器、场景、材质和配置。

## 共享 GPU 时的实际帧率

RTX 5070 同时有其他负载。每次启动玩家前 `nvidia-smi` 读到的整卡利用率为 97% 至 100%，进程计数器显示另一个 `UnrealEditor-Cmd` 在运行。没有中止其他工作。以下数据只能说明两版在这次共享负载下的表现。外部负载随时间变化，两版差值包含这部分波动。

上版使用便携包 `2e026d9ec859`，本版使用 `5bc394bcb95c`。用相同的[相机路线](../../Samples/AlderCreek/Acceptance/TownCadenceCameras.json)交错运行两版。每种组合一次，记录 600 次成功呈现，去掉前 120 帧，按余下 480 个间隔计算。平均帧率取平均间隔的倒数，1% Low 取最慢 5 个间隔的平均值的倒数。计时覆盖实际客户端和异步区域调入，不含截图读回和 GPU 分析。[逐帧 CSV 和测量参数](../../out/alder-finish/accepted/1de41a788b34/cadence/results.json)

| 客户区 | 模式 | 平均 FPS，上版 → 本版 | 1% Low，上版 → 本版 | P99 毫秒，上版 → 本版 |
| --- | --- | ---: | ---: | ---: |
| 1920 × 1080 | 默认上限 60 | 59.9 → 53.3 | 37.1 → 29.4 | 18.4 → 29.3 |
| 1920 × 1080 | 解除限帧 | 77.8 → 53.3 | 25.0 → 31.2 | 28.2 → 28.1 |
| 3840 × 2126 | 默认上限 60 | 28.5 → 21.2 | 18.3 → 17.3 | 52.3 → 54.6 |
| 3840 × 2126 | 解除限帧 | 33.8 → 26.1 | 18.1 → 19.7 | 53.5 → 49.5 |

另一次 3840 × 2126 的 GPU 分析开启区域等待，逐帧记录渲染阶段。GPU 整帧中位数从 27.7 增到 32.7 毫秒。其中 `SwapChainSceneBasePass` 从 19.4 增到 21.0 毫秒，`DiffuseGI.TraceProbes` 从 3.4 增到 6.3 毫秒。后续优化应分别量化植被遮罩和立面遮挡造成的重复像素着色，以及新增光源、几何对探针追踪的开销。

这次[GPU 跟踪](../../out/alder-finish/accepted/1de41a788b34/profile/new/timings.json.gpu.trace.json)第 299 帧有一次 191.6 毫秒的尖峰，其中基本着色阶段占 163.2 毫秒。该帧没有区域切换，灯数仍为 32。普通窗口两次同分辨率测试中，第 299 帧的呈现间隔分别为 45.1 与 51.5 毫秒。两种测量的时间范围不同，目前无法把尖峰归因到某个着色器或其他进程。

## 复测

在仓库根目录执行，环境变量限当前 PowerShell 会话。机位和帧数见[样例说明](../../Samples/AlderCreek/README.md)。

```powershell
$env:DOTNET_ADD_GLOBAL_TOOLS_TO_PATH = '0'
$stage = 'G:/AntEngine/out/m28-m35/town/PortableStage'
$work = 'G:/AntEngine/out/street-review'
python -B Samples/AlderCreek/VerifyStreet.py --stage $stage --work "$work/contacts"
python -B Samples/AlderCreek/VerifyTemporal.py --stage $stage --work "$work/foyer" --subject foyer-lights --views lit gi --check-fixed
python -B Samples/AlderCreek/VerifyTemporal.py --stage $stage --work "$work/bank" --subject bank --views lit shadow --check-fixed
python -B Samples/AlderCreek/BenchmarkCadence.py --stage $stage --work "$work/perf" --warmup 120 --repeats 1 --compact-window
```
