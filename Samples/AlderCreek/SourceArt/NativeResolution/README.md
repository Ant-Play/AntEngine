# 桤木溪 R27 · 原生画质下的帧时间

[本机对照页](../../../../out/r27/checked/index.html) · [机器可读记录](../../Acceptance/NativeResolution-R27-RTX5070.json) · [主街路线](../../Acceptance/TownCadenceCameras.json)

## 玩家入口

默认 `Game/Play.cmd` 以 1920 × 1080、60 Hz 上限启动。单独的 `Play-1440p.cmd` 和 `Play-2160p.cmd` 走同一存档和设置目录，也可以在原脚本后传入 `2K`、`4K` 和 `uncapped`。带边框窗口的客户区可能受桌面工作区限制。固定分辨率验证会核对渲染尺寸和单独采集的原图尺寸。

## 这次哪些工作省掉了

- 4K 的相机深度、颜色等临时资源会压到原有 256 MiB 池上限。同一个 D3D12 直接队列按提交顺序复用兼容的单 mip 渲染目标和深度附件，保留状态转换和最终释放栅栏。仍在录制的租约不可复用。放弃录制时恢复上一次提交的栅栏。放置堆、UAV、其他队列和上传缓冲未放宽。
- 普通表面和薄玻璃使用独立的编译变体。材质声明需要清漆、织物、皮肤等附加项时保留对应路径。深度预通过只对匹配的遮罩几何启用相等比较，保留透明度测试。虚拟纹理的反馈仍由实际采样产生。
- 方向光软阴影在整个采样范围都落在同一有效阴影页时复用图集坐标，跨页和回退区沿用完整查询。保留 9 个遮挡物查询和 12 个半影采样位置。局部灯仅剔除动态层没有可见接收区域的立方体面，灯光列表与离屏遮挡物继续生效。
- 普通常驻网格的相机和阴影绘制共用分段边界，单个绘制只裁掉区间两端完全在裁剪体外的段。没有切分额外的绘制调用。风动位移保留安全边距，蒙皮与 GPU 选择的虚拟几何走原路径。
- 漫反射 GI 把同一探针相邻方向的射线成对排布，结果写回原索引。探针数、更新频率和射线样本不变。

## 计时复测

在工程根目录执行。各个测试进程使用单独的临时、日志、静音设置和存档目录。不要同时运行两路性能采集。使用空白输出目录，复用目录时会核对已完成记录的二进制、路线和尺寸。

```powershell
$env:DOTNET_ADD_GLOBAL_TOOLS_TO_PATH = '0'
$env:PYTHONDONTWRITEBYTECODE = '1'
$before = 'out/r26/delivery/PortableStage'
$after = 'out/r27/delivery/PortableStage'
$work = 'out/r27-recheck'
$src = 'Samples/AlderCreek/SourceArt/NativeResolution'
$env:TEMP = (New-Item -ItemType Directory -Force -Path "$work/tmp").FullName
$env:TMP = $env:TEMP
$env:TMPDIR = $env:TEMP
$env:DOTNET_CLI_HOME = $env:TEMP
python -B "$src/Measure.py" --before $before --after $after --work "$work/matrix"
```

**主街**使用 600 帧固定相机路线，等待分区就绪。**跨街区**沿 1,536 帧路线从商店进入餐馆，再过街进入影院，保留异步流送。两者都用隐藏 D3D12 窗口，关闭限帧、垂直同步、截图和验证层。每档分别按旧、新、新、旧运行。计时记录位于 `matrix/<street 或 district>/<高度>/<0 到 3>/`。

每次扣除 120 帧预热。平均速度为总间隔数除以总间隔用时。P50、P95、P99 取两轮各自分位数的均值，最大值和慢帧数覆盖两轮。主街的 1% 低帧取合并样本中最慢的 1% 的平均间隔，再换算为每秒帧数。逐帧数据只完整覆盖前 600 帧，长路线使用全程直方图。R26 未保存长路线平均间隔，该项留空。两轮 P95 都不超过 20 ms 才记为通过 P95 指标，与平均达到 50 帧分开判断。

窗口被遮挡时，DXGI 可以返回遮挡状态。帧间隔以相邻两次 Present 返回时刻为准，报告保留新版本的成功送交计数。GPU 耗时取自 D3D12 时间戳。两者都不能代替显示器扫描输出的测量。

## 画质和连续帧

下面以 4K 为例。Compare、Ranges、Continuity 和 Detail 需要 NumPy。Capture 输出 8 位显示缓冲的 PPM、供浏览的 PNG、哈希与实际渲染尺寸。Compare 读取原始 PPM，逐像素比较，不做图像重采样。每档覆盖午后与蓝调两个时段。复测用 `--hold 128` 提供更长的流送时间，和首轮分别保留。

```powershell
$art = 'Samples/AlderCreek/SourceArt'
foreach ($version in 'base','new') {
    $kit = if ($version -eq 'base') { $before } else { $after }
    python -B "$src/Capture.py" --stage $kit --work "$work/plates/$version/2160/day" --height 2160
    python -B "$src/Capture.py" --stage $kit --work "$work/plates/$version/2160/blue" --height 2160 --preset blue-hour
    python -B "$src/Capture.py" --stage $kit --work "$work/settled/$version/2160/day" --height 2160 --hold 128
    python -B "$art/FoundryWalk/Continuity.py" --stage $kit --work "$work/movement/2160/$version" --height 2160
}
python -B "$src/Compare.py" --before "$work/plates/base/2160/day" --after "$work/plates/new/2160/day" --output "$work/2160-day.json"
python -B "$src/Ranges.py" --stage $after --work "$work/ranges" --reference "$work/plates/new/2160/day"
python -B "$art/HighStreet/Detail.py" --before "$work/movement/2160/base" --after "$work/movement/2160/new" --output "$work/motion-2160.json"
python -B "$src/Launch.py" --stage $after --work "$work/startup"
```

`Report.py` 用本次构建、打包、CTest 和各项实测记录生成本地离线页面。需要完整的交付目录。验证单个场景时可以独立运行上述脚本，不依赖网页。
