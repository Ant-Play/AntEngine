# 桤木溪 R25　沿街光影

[同机位对照](../../../../out/r25/checked/index.html) · [默认开场](../../../../out/r25/checked/installed-default/start.png) · [实测结果](../../Acceptance/FoundryWalk-R25-RTX5070.json) · [探针采集记录](Radiance.json)

## 看哪些地方

从北街面包店走到果摊，抬头看窗下护栏、檐口和路灯旗。往街对面看药房橱窗，移动几步观察玻璃里的倒影。餐馆看卡座壁画和暖气格栅，影院看雨棚底面的灯座、门厅墙面的护墙板和边灯。南街四家店的陈列都在橱窗内。可进入的餐馆和影院沿用原有的通行和互动路线。

## 如何复测

以下命令在仓库根目录运行。所有测试都用独立存档，输出目录需要是新的。常规脚本只用标准库，连续帧分析和环境图卷积使用带 NumPy 的 Python。采集照片开启隐藏窗口模式，性能测量使用独立的无帧率上限进程。

```powershell
$env:DOTNET_ADD_GLOBAL_TOOLS_TO_PATH='0'
$env:PYTHONDONTWRITEBYTECODE='1'
$art='Samples/AlderCreek/SourceArt/FoundryWalk'
$stage='out/m28-m35/town/PortableStage'
$before='out/r24/delivery/PortableStage'
$work='out/FoundryWalkCheck'
python -B "$art/Review.py" --stage $stage --work "$work/day"
python -B "$art/Review.py" --stage $stage --work "$work/dusk" --preset blue-hour
python -B "$art/Review.py" --stage $stage --work "$work/day-details" --details
python -B "$art/Review.py" --stage $stage --work "$work/dusk-details" --details --preset blue-hour
python -B "$art/Verify.py" --stage $stage --work "$work/check" --trace "$work/day/timing.json" --trace "$work/dusk/timing.json"
$versions=@($before,$stage,$stage,$before)
for ($i=0; $i -lt $versions.Count; $i++) {
    python -B "$art/../Watershed/Profile.py" --stage $versions[$i] --work "$work/cadence/$i"
}
python -B "$art/Compare.py" "$work/cadence/0" "$work/cadence/1" "$work/cadence/2" "$work/cadence/3" --output "$work/cadence/summary.json"
python -B "$art/District.py" --before $before --after $stage --work "$work/district"
python -B "$art/Streaming.py" --before $before --after $stage --work "$work/live"
python -B "$art/Launch.py" --stage $stage --work "$work/startup"
python -B "$art/Resize.py" --stage $stage --work "$work/resize"
& 'G:/Blender/5.3/python/bin/python.exe' -B "$art/Surfaces.py" --before out/r25/input/manifest.json --output "$work/sources.json"
& 'G:/Blender/5.3/python/bin/python.exe' -B "$art/Continuity.py" --stage $stage --work "$work/continuity"
```

对照页的原图来自同一个机位序列。午后 50 个机位，蓝调 42 个机位，两个时段都包含 `--details` 路线的 8 处近景，每处停留 56 帧再读回。人物、车流、风和缓存历史都会影响图片差异。隐藏窗口测出的帧间隔来自每次 Present 返回的时间戳，不能直接当作显示器上的帧率。两条路线按旧、新、新、旧运行，每次去除前 120 帧。分段表汇总每个版本两次测量的对应分位数。

600 帧路线按逐帧时间线计算 480 个间隔。完整街区路线持续 1,536 帧，超过 RuntimeFrameTrace 默认的 600 帧详细跟踪范围。全程统计使用引擎对 1,416 个间隔的累计直方图，100 毫秒以下精度为 0.05 毫秒，分位数取区间上界。前 600 帧逐帧记录渲染功能，之后每 15 帧记录一次。这些采样用于检查各项渲染功能和资源驻留情况。

District.py 使用 `--wait-regions` 以保证同位置加载相同内容。它还把街区分成四段独立重放，每段预热 120 帧，之后保留原路线各机位的时间间隔。Streaming.py 去掉等待开关，按 Play.cmd 使用的异步街区加载方式再次测量全程，核对山坡街区的进入与退出。两者都关闭帧率上限，Play.cmd 启动时默认目标为 60 Hz。

如果只想重建本机的对照页，可在仓库根目录运行下面的命令。脚本从现有验收结果生成页面，校验每张图的相机路线、拍摄帧、版本和内容。保留同级的 `runs` 目录和 `checked` 内的测试记录。

```powershell
python -B Samples/AlderCreek/SourceArt/FoundryWalk/Gallery.py --checked out/r25/checked
```

## 资产与光照

| 区域 | 资产库 | 对应脚本 |
|---|---|---|
| 北街 | MainStreet | North.py |
| 南街 | StreetNeighbours | South.py |
| 路灯、花箱、排水口 | PublicRealm | Kerb.py、Flowering.py |
| 餐馆 | Redbird | Diner.py |
| 影院 | Orpheum | Arcade.py |

五份正式 Blender 文件位于相邻的 Architecture 和 Districts 目录。修改已交付模型时可直接打开它们，保持导出集合中的 `antId`。GLB 交换文件、身份表和材质依赖通过样例的 PrepareArt 流程发布。Build.py 是从 R24 到 R25 的一次性增量制作脚本，输入为 R24 备份和 StreetStudy 授权清单内的原扫描素材。它按组写入工作目录的 Project/SourceArt，并拒绝重复添加。Letterpress.ps1 使用项目字体绘制原创招牌和装框图案。Finishes.py 在已有扫描素材上生成表面颜色、法线和粗糙度等通道。最终所需的图片都已嵌入 Blender 源。

Surfaces.py 使用 NumPy，逐份解压正式发布的 GLB，核对压缩包、解压后内容、索引范围、顶点、UV 和法线。旧导出清单位于本机 `out/r25/input/manifest.json`。此次修订的五组资产中，R24 与 R25 各有 540 个零面积三角形，它们在网格局部空间的三个顶点坐标和出现次数都相同。这里没有检查网格自交。

Setup.py 从 R24 的场景文件追加货架和壁画灯，保留既有组件顺序，布置参数同时保存在 TownLayout.py 中。街道反射使用一个投影盒和 1 × 6 网格。沿反射方向计算与投影盒边界的交点，从相邻采集位置重新投影，再按接收点位置混合。室内两间大空间及餐馆两个细分区域继续独立采样。视口中可用的屏幕空间信息仍然参与近处反射。

在仓库根目录使用下面的命令重新烘焙，结果位于独立工作目录。将新纹理和配套的 JSON 记录一起核对后再更新正式资产。

```powershell
& 'G:/Blender/5.3/python/bin/python.exe' -B "$art/BuildProbes.py" --tools out/m28-m35/optimized --work "$work/ProbeBake"
```

BuildProbes.py 复制正式 Rendering.json，调用 Environment/CaptureBlock.py 的 prepare，生成去除车辆、行人和旧反射图的独立场景。CaptureGrid.locations 从正式设置计算位置，CaptureGrid.capture 使用该场景的 Stage 和 positions.json 采集两个时段。Radiance.py 校验每一面与来源清单，为每个面板分别做 GGX 预过滤，再把原始天空和局部图像写入同一份 8 级 RGBA16F 纹理。场景有 6 个主街采集点、4 个室内采集点和 1 个全局采集点，两个时段共 132 张立方体表面。离屏反射保存的是采集时的静态环境，无法跟踪新出现的行人和车辆。

## 引擎约束与验证

- 动态 GI 的 CPU 姿态计算与场景绘制准备重叠。RHI 上传仍在渲染线程执行。第一个视图未录制时，另一个视图在修改姿态前复制尚待上传的内容。可用 `ANT_GI_VALIDATE_REFIT=1` 逐字节核对并行与串行结果。
- D3D12 的大纹理初始上传在完整行边界分段，最后一次提交再转换资源状态。按帧分配的传输页按需增长，上限从 24 MiB 增至 32 MiB，其中动态 GI 姿态窗口最多 12 MiB。超过窗口的突发数据仍走独立的暂存路径。
- 在 4K 下，单张 3840 × 2160 的 RGBA16F 纹理约占 63.3 MiB。渲染图在同一命令列表中复用已经结束最后一次访问的单级、规格相同的临时渲染目标。租约延续到命令列表提交或放弃，外部纹理、放置堆和多级纹理不走这条路径。验证使用固定 3840 × 2160 隐藏窗口，覆盖街道、餐馆与影院六个机位，未操作桌面的最大化按钮。 另外运行 Resize.py 只改变该脚本启动的隐藏客户区尺寸，不移动窗口也不激活窗口。脚本按本机 4K 桌面设置请求两次大窗口，读取 Windows 给出的实际客户区尺寸，并逐次核对从交换链取回的图像。本机带边框的 3840 × 2160 请求实际为 3840 × 2130。
- 虚拟几何只合并相邻且变换、页表和输出范围兼容的工作。共享深度绘制继续区分遮罩、双面、不同网格和不同骨骼矩阵。反馈与运动矢量仍按原分段寻址。
- 光源列表超过 32 盏时可使用 32 × 32 水平网格和独立的 32 层高度掩码。超过 128 盏或网格过密时直接遍历光源。前 128 盏候选光源可共享最多 64 个局部阴影立方体，按灯位和范围保留已有分配。超过容量时优先保留靠近相机且有影响的灯。直接光和间接光仍按完整灯光列表计算。
- 研发对照开关 `ANT_RENDER_PLANAR_LIGHT_GRID=1` 可切回平面网格，`ANT_GI_DISABLE_VIEW_OVERLAP=1` 可禁用姿态任务与视图准备的重叠。仅在对照进程中设置。
