# 桤木溪 R26 · 街道路面与渲染稳定性

[实机对照](../../../../out/r26/checked/index.html) · [完整数据](../../Acceptance/HighStreet-R26-RTX5070.json) · [启动游戏](../../../../out/m28-m35/town/PortableStage/Game/Play.cmd)

## 查看

从开场向东走到第一处斑马线。北侧坡道的警示板顺着路面倾斜，斑马线会在钢轨两边断开。沿人行道走到餐馆窗前看路灯投影，进餐馆后向窗外看，最后去药房和影院，按 F6 比较午后和蓝调。

对照页有两组操作。左右拖动可以对照两版，按 Z 后在画面内移动指针可以放大细节。方向键切换机位。两版采用相同的相机和拍摄帧号，人物、车辆与虚拟纹理到达的时间仍可能有差异。

## 改动与边界

- 方向光虚拟阴影的页表随图集一起分配。每个图集最多包含 32 × 32 个页表项，共 4 KiB。映射变化时，`VirtualShadow.UploadPageTable` 在当前渲染图内按实际长度写入，主绘制显式依赖这次写入。同一图集的映射、淡入进度和物理页在提交成功时一起生效。独立待提交视图继续使用独立图集。
- 对带风动遮罩的静态网格，按材质区段每 256 个三角形记录一组局部包围盒。只在局部阴影面实际请求网格时开始建立包围盒，每个视图最多处理 8,192 个三角形。分段完成前按完整区段绘制，所有区段准备好后才启用裁剪。每个局部灯的活动阴影面使用包含滤波边界的投影矩阵，将六个裁剪面变换到网格空间。风动幅度在场景空间扩张。中间缺口不超过 512 个三角形时仍合并绘制，统计会扣回这些三角形。骨骼变形、静态阴影层和相机使用的 VG 切分沿用原路径。
- 局部光先检查整段条形光源对单面材质的有效范围，保留跨过法线平面的端点贡献。对完全遮挡的灯跳过材质响应计算。光源总表、间接光和阴影覆盖分别验证。
- 屏幕空间反射沿连续采样坐标取色，通过深度检查限制跨轮廓污染。透明表面与背景深度分离时，时域重建只在附近有匹配深度、位移足够小时保留历史。离屏环境来自 11 个位置、两个时段的静态采集，行人和车辆不写入环境图。
- `Districts/PublicRealm.blend` 保留原道路对象，替换两个路口的警示板和漆面。板面、凸点与螺钉使用同一坡度，标线跟随路拱并避开两条钢轨。路面碰撞继续使用原来可行走的坡道，毫米级细节不改变行走高度。
- `Districts/Canopy.blend` 使用五个已有的落叶对象。每处树池仅生成自己的落叶，避免主对象跨越全街和旧分区叠加。叶片保留中脉、叶柄、次脉和折边。角色源文件保持不变。
- 两组源模型的旧版备份位于本机 `out/r26/input`。一次性增量制作脚本 Build.py 读取这个目录下的 R25 清单和 Blender 源，在另一个目录 `out/r26/Project` 中写入新模型。日常修改直接编辑正式 Blender 文件，保留现有 `antId`。使用 PrepareArt 验证 GLB、原生导入清单和标识，更新反射时使用 [BuildProbes.py](../FoundryWalk/BuildProbes.py)。

## 复测

从仓库根目录运行。脚本启用隐藏窗口，独立存档和新的输出目录。带 NumPy 的 Python 用于源几何、图像和连续帧分析。测帧时间时应停止其他 GPU 测试。命令中的 `$before` 是已保留的 R25 便携版。

```powershell
$env:DOTNET_ADD_GLOBAL_TOOLS_TO_PATH='0'
$env:PYTHONDONTWRITEBYTECODE='1'
$art='Samples/AlderCreek/SourceArt/HighStreet'
$tools='G:/Blender/5.3/python/bin/python.exe'
$before='out/r25/delivery/PortableStage'
$stage='out/m28-m35/town/PortableStage'
$run='out/HighStreetCheck'
python -B "$art/Review.py" --stage $stage --work "$run/day"
python -B "$art/Review.py" --stage $stage --work "$run/evening" --preset blue-hour
python -B "$art/PresetLoop.py" --stage $stage --work "$run/presets"
python -B "$art/../FoundryWalk/Resize.py" --stage $stage --work "$run/resize"
& $tools -B "$art/WindProof.py" --stage $stage --work "$run/wind"
& $tools -B "$art/../FoundryWalk/Surfaces.py" --before out/r26/input/manifest.json --output "$run/sources.json"
& $tools -B "$art/../FoundryWalk/Continuity.py" --stage $before --work "$run/old"
& $tools -B "$art/../FoundryWalk/Continuity.py" --stage $stage --work "$run/new"
& $tools -B "$art/Detail.py" --before "$run/old" --after "$run/new" --output "$run/detail.json"
$versions=@($before,$stage,$stage,$before)
for ($i=0; $i -lt $versions.Count; $i++) {
    python -B "$art/../Watershed/Profile.py" --stage $versions[$i] --work "$run/main/$i"
}
python -B "$art/../FoundryWalk/Compare.py" "$run/main/0" "$run/main/1" "$run/main/2" "$run/main/3" --output "$run/cadence.json"
python -B "$art/../FoundryWalk/Streaming.py" --before $before --after $stage --work "$run/live"
python -B "$art/../FoundryWalk/District.py" --before $before --after $stage --work "$run/district"
```

使用已有实测数据重建对照页时要保留 `out/r26/runs` 里的原图和 `out/r26/checked` 里的报告与各项记录。ShadowGraph.py 需要先运行 AntDynamicLightingProof。

```powershell
python -B "$art/ShadowGraph.py" --graphs out/m28-m35/optimized/tests/dynamic-lighting-proof/RelWithDebInfo --output "$run/shadow.json"
python -B "$art/Gallery.py" --checked out/r26/checked
```

## 读数

完整街区使用 1,536 帧路线。主街使用既有的 600 帧路线。每版测两次，顺序为 R25、R26、R26、R25，每轮舍弃前 120 帧。完整路线使用原生 1,416 个间隔的分布，分段测量独立重放原镜头，避免 600 帧详细跟踪上限。异步加载接近日常启动路径，强制等待让对照机位拥有一致的已加载区域。两种测试都关闭帧率上限。数值描述隐藏交换链提交间隔，无法据此确认显示器实际呈现帧率。

连续帧分析在相同像素框内比较 11 帧静止和 17 帧横移，移动距离为 64 毫米。RGB 平均绝对差测量相邻帧变化。对静止帧先取平均图，再计算中心差分的亮度梯度均方根。移动过程中逐帧计算空间梯度。该指标帮助识别大面积模糊，不能排除所有重影或反光变化。
