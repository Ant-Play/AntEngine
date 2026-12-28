# 桤木溪 · 高密度资产与近场光照

2026 年 12 月 4 日，D3D12、RTX 5070。当前玩家包和可单独观看的千万面展示都从压缩包解出后运行过。[启动小镇](../../out/m28-m35/town/PortableStage/Game/Play.cmd) · [小镇便携 ZIP](../../out/m28-m35/town/AlderCreek-Win64-2e026d9ec859.zip) · [启动千万面展示](../../out/effects-focus/ultra/ReleaseStage/Game/Play.cmd) · [千万面展示 ZIP](../../out/effects-focus/ultra/Orpheum-Relief-10M-Win64-b6f12977a129.zip)

![实际玩家中的影院、青铜浮雕和烤漆冠饰](../../Samples/AlderCreek/Acceptance/Orpheum-rendered-effects.jpg)

## 玩家能走近的资产

Orpheum 门口的铜浮雕和石座有 **1,124,190** 个源三角面，面积约一米见方。河槽、山脊、铸字、叶脉和边缘破损具有真实几何。三张独有的 4096² Base Color、法线和 ORM 图描述风化石材、裸铜、铜锈和积垢。雨棚两端增加了 **553,600** 面的镂空铸翼，使用独有的 2048² 三图。裸铜滚边和烤漆腹板分段着色，腹板的介质清漆强度 0.52、粗糙度 0.28，由 glTF 导入、原生材质序列化至 D3D12。直接光、局部光和环境都能在罩层产生自己的高光。当前支持常数清漆参数。遇到清漆专用贴图会给出属性路径诊断。[4K 玩家原帧](../../out/effects-focus/accepted/bc9e0f0b0244/Orpheum-detail-4K.png) · [美术清单](../../Samples/AlderCreek/SourceArt/AssetInventory.json) · [Khronos 清漆规范](https://github.com/KhronosGroup/glTF/tree/main/extensions/2.0/Khronos/KHR_materials_clearcoat)

按全常驻源包中的唯一网格统计，小镇由 1,477,010 增至 **3,154,800 面**，旧版最大的 VG 网格为 47,496 面。常规包增加两件主资产，独立展示档使用同一雕刻设计的另一套精度，源网格有 **10,619,766 面、5,337,994 个导入顶点**。它经 Blender、glTF、AntImport、AntCook 和真实玩家完整跑通。[可编辑源资产与复建方法](../../Samples/AlderCreek/README.md) · [独立展示生成工具](../../Samples/AlderCreek/BuildUltraRelief.py)

## 虚拟几何和虚拟纹理

常规小镇同时启用 VG、VT、VSM、屏幕 AO、太阳接触阴影和二跳间接光。独立千万面展示单独观察 VG 与 VT，几何池固定 4,096 页，每个纹理格式池 3,072 页，GI 与 VSM 在该展示中关闭。

原先索引数上限为 100 万，单个三角网格最多约 33.3 万面。新入口支持本次 3,185.9 万索引的真实模型。Cook 从叶簇生成同材质多级父组，保留外边界，累计几何误差。运行时从当前视图自上而下选取符合屏幕误差的层级，近处的叶簇页按预算读入。相机深度、表面和阴影使用同一个视图已经选好的几何。相同网格段的分散父组共用间接绘制提交。GPU 测试中 4,096 个分散父组以一次提交绘制，整图通过像素比对。当前以视锥、屏幕误差和深度测试控制可见工作，叶级保底网格仍占常驻空间。[VG 选择验证](../../out/effects-focus/accepted/bc9e0f0b0244/ultra-scale-check.json) · [Epic 的 Nanite 技术说明](https://dev.epicgames.com/documentation/en-us/unreal-engine/nanite-technical-details)

下表取固定视图最后一段的中位数。三角数记录主表面送入绘制的几何，页反馈来自已完成的 GPU 帧。最后一列仅含分页 mip 的不同纹理页，远处能直接使用常驻的小 mip。

| 千万面展示机位 | 全常驻提交三角 | VG 选中三角 | 选中父组 | 表面 API 提交 | VT 页反馈 |
|---|---:|---:|---:|---:|---:|
| 32 m 正面 | 10,619,766 | 1,464,488 | 5,886 | 3 | 0 |
| 约 1.7 m 正面 | 10,619,766 | 4,592,366 | 0 | 2 | 4,290 |
| 约 0.55 m 局部 | 10,619,766 | 1,454,594 | 0 | 2 | 4,587 |
| 转身离开 | 0 | 0 | 0 | 0 | 0 |
| 96 m 正面 | 10,619,766 | 608,634 | 1,394 | 1 | 0 |

这件独立模型的进程本地显存峰值，分页模式为 732 MiB，全常驻为 766 MiB。虚拟页池、索引和常驻叶级保底都会占显存。本例最明显的收益在远距离提交量和开包速度。96 米处的实际选级也仍有 608,634 面。[两种模式的真实提交](../../out/effects-focus/accepted/bc9e0f0b0244/ultra/effects.json) · [全常驻参照](../../out/effects-focus/accepted/bc9e0f0b0244/ultra-full/effects.json)

同一可执行文件交替开包两轮，旧文本保底网格的首帧等待为 25.2–27.9 秒，本次层级与二进制保底包为 2.5–2.5 秒。保底网格从 1,234,661,446 B 降至 525,690,873 B，顶点属性、索引和材质段经过回环比对。D3D12 的大初始缓冲按暂存页分段上传。[开包记录](../../out/effects-focus/accepted/bc9e0f0b0244/startup-scale/results.json) · [逐属性回环](../../out/effects-focus/evidence/vg-check/ultra-binary-roundtrip.json)

![相同机位的常驻小 mip、分页渲染与完整源资产](../../Samples/AlderCreek/Acceptance/Orpheum-virtual-detail.jpg)

浮雕和冠饰的六张原生纹理连同所有 mip 合计约 320 MiB。完整小镇的同机位采样中，分页包的进程本地显存峰值为 1163 MiB，全常驻参照为 1429 MiB。这是整个进程的测量，包含几何、纹理和渲染目标。[分页包计时](../../out/effects-focus/accepted/bc9e0f0b0244/town/timings.json) · [全常驻计时](../../out/effects-focus/accepted/bc9e0f0b0244/full-source/timings.json)

每张 4K 图有 13 个源 mip，每张 2K 图有 12 个。小镇实测后将每个纹理格式池调至 4,608 页、几何池调至 8,192 页。固定两处近景各观察 300 帧，旧候选预算 3,072 / 4,096 的缺页中位数分别为 1,010、1,402，当前预算为 0、0。同一实验的进程本地显存峰值由 1039 增至 1160 MiB。最终小镇的浮雕正面固定区域相对全常驻参照的 RGB 平均绝对差为 1.93/255，使用常驻小 mip 的对照为 6.83/255。[原始机位与逐 mip 反馈](../../out/effects-focus/accepted/bc9e0f0b0244/town/effects.json) · [预算对照](../../out/effects-focus/quality-study/50c6ad0be711)

## 投影、AO 与间接光

上一版已经读取材质 ORM 的环境遮蔽通道，探针也记录天空可见度和单次漫反射。它的太阳阴影有像素足印过滤。此次增加与挡距相关的半影、近距离的几何遮蔽、独立太阳接触项和第二次漫反射。

| 实现 | 可核对的 GPU 结果 |
|---|---|
| 太阳 VSM 使用 blocker 深度和角半径估算半影，并跨页取样。桤木溪午后太阳的美术角半径为 0.75°。 | 同一高处遮挡物的半影从点状太阳的 0 像素，变为 0.75° 的 10 像素和 1.5° 的 20 像素，贴近受光面的投影为 0 像素。 |
| 相机深度通道保留蒙皮、虚拟几何与遮罩，跳过薄玻璃。半分辨率屏幕 AO 根据局部地平线计算近场环境可见度，深度引导上采样，和原有 ORM 遮蔽取较紧的值。桤木溪半径 0.55 m。 | 测试平面 255/255，靠近凸台 212/255，远处 255/255。开启 AO 后测试自发光红通道仍为 109。 |
| 接触阴影从受光面向太阳短程步进相机深度，单独影响太阳项。小镇长度 0.16 m，屏外遮挡仍由光空间阴影处理。 | 控制夹具长射线的背光侧 12/255，短射线 255/255，向光侧 255/255。太阳转向，遮挡换边。 |
| 动态探针增加带颜色的第二次漫反射。每个更新探针 96 条主射线，最多 24 条次射线，两段各限 2.5 格，当前为 5 m。二跳能量单独缓存，受影响区域随灯、几何和场景变化失效。 | 同一测试取样区，一跳读数 91。白墙二跳增量 10，换红墙后红、绿、蓝增量分别为 10、0、0，灭灯后二跳增量 0。 |

![实际 GPU 读回的软阴影、环境遮蔽与接触阴影](../../Samples/AlderCreek/Acceptance/Orpheum-lighting-readbacks.png)

### 小镇里的第二次反弹

首轮实现能够通过白墙、红墙的受控实验，但在普通小镇，人物持续运动使大量探针反复失效。专门更新二跳的工作还会挤占一跳预算，且从墙面逃向天空的次射线没有返回天空辐亮度。修订后优先刷新一跳，剩余名额才用于二跳专有更新。连续的小幅运动保留短时历史并在有界时间内衰减。灯光关闭、换场和突发遮挡仍会撤销失效能量。

次射线经真实漫反射表面、向天空逃逸时会乘该表面的 RGB 反照率，并在全场景距离上检测遮挡。HDR 天空使用两个纬度带的低频辐亮度，保留色调与强度。白墙测试读数从 0 增至 85，在近段以外加屋顶后为 0，撤掉屋顶恢复到 85，关闭天空为 0。

实景对照保留镇民运动，使用同一包、相机、曝光与光照预设，每处固定观察 240 帧。在仅显示间接光的 8 位读回里，蓝调餐馆固定区域的一跳/二跳平均绝对差从首轮实现的 0.018 提升至 2.99 级。最终包午后餐馆为 0.87 级，午后门厅为 0.11 级。蓝调餐馆的一跳待刷新数在开关二跳两组分别为 220 和 220。后者与二跳待刷新数独立记录。[逐机位数据](../../out/effects-focus/gi-real/bc9e0f0b0244/comparison.json)

![门厅和餐馆内的两组间接光原生读回，第三列为标明倍率的差值](../../Samples/AlderCreek/Acceptance/Orpheum-GI-bounce.jpg)

玩家命令行可用 `--lighting-view=ao`、`--lighting-view=contact` 或 `--lighting-view=gi` 分别检查三种效果，`--gi-second-bounce=off` 可在同一包内对照单跳。下面的命令固定真实镇民场景的三个机位，保存每个机位的图像、时序和资产身份。

```powershell
python -B Samples/AlderCreek/VerifyEffects.py --stage out/m28-m35/town/PortableStage --work out/inspect-real-gi --study indirect --lighting-preset blue-hour --view gi --hold 240 --resolution 960x540
```

AntEngine 本次提供有界的两跳探针 GI、屏幕空间近场遮蔽和有限采样的太阳软阴影。Lumen 使用的表面缓存、硬件光追和反射系统仍属于另外的能力范围。屏幕射线只能利用当前相机深度。[原生读回数据](../../out/effects-focus/accepted/bc9e0f0b0244/native-proofs.json) · [Epic 的 VSM 说明](https://dev.epicgames.com/documentation/en-us/unreal-engine/virtual-shadow-maps-in-unreal-engine) · [Lumen 技术说明](https://dev.epicgames.com/documentation/en-us/unreal-engine/lumen-technical-details-in-unreal-engine)

## 普通玩家窗口

实现入口包括[几何分层 Cook](../../engine/Runtime/Asset/Private/VirtualGeometryCook.cpp)、[太阳软阴影](../../engine/Shaders/Private/SunSoftShadow.ash)、[屏幕 AO 与接触阴影](../../engine/Shaders/Private/ScreenOcclusion.ash)和[间接光射线追踪](../../engine/Shaders/Private/DiffuseGIUpdate.ash)。

与上一次性能版小镇交替运行，两轮各 600 次成功 Present，每轮取后 480 帧。客户区尺寸由 Win32 实测，1% Low 为最慢 1% 帧平均耗时的倒数。两版运行相同相机路线，各自使用自己的场景资产与画质设置。

| 分辨率 | 模式 | 平均 FPS，原 → 新 | 1% Low，原 → 新 | P99 毫秒，原 → 新 |
|---|---|---:|---:|---:|
| 1920 × 1080 | 解除限帧 | 226.6 → 150.5 | 65.3 → 57.6 | 10.6 → 13.4 |
| 1920 × 1080 | 限 60 FPS | 60.0 → 60.0 | 55.5 → 56.4 | 17.6 → 17.6 |
| 3840 × 2126 | 解除限帧 | 130.1 → 62.3 | 55.6 → 39.6 | 12.7 → 24.3 |
| 3840 × 2126 | 限 60 FPS | 60.0 → 54.7 | 53.6 → 39.9 | 17.7 → 24.4 |

内容预先就绪的独立 4K GPU 采样中，主着色 P95 从 7.35 变为 15.00 ms。相同新包只将太阳角半径设为 0 时，主着色为 8.85 ms，软阴影过滤是本次最大的单项增量。新版相机深度通道为 0.25 ms，屏幕遮蔽计算为 0.70 ms。各单项开关和显存在机器回执中。[玩家逐帧记录](../../out/effects-focus/accepted/bc9e0f0b0244/cadence/results.json) · [机器回执](../../Samples/AlderCreek/Acceptance/RenderingEffects-RTX5070.json)

Debug 与优化版各通过 26 项相关 CTest。银行立面、门厅光照、4K 窗口切换和野地路线均已复测。千万面 ZIP 解出后通过自己的启动器完整播放 1500 帧。[复测工具](../../Samples/AlderCreek/VerifyEffects.py) · [两个包的校验](../../out/effects-focus/accepted/bc9e0f0b0244/delivery.json) · [独立展示启动日志](../../out/effects-focus/accepted/bc9e0f0b0244/ultra-play.json)
