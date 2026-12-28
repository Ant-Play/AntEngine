# Redbird R18 · 餐厅写实试验

打开[离线对照页](../../../../out/r18/checked/index.html)，可在同一台机器上查看 R17 与 R18、午后与蓝调、引擎与 Cycles 三组对照。另有[连续镜头](../../../../out/r18/checked/Redbird-R18.mp4)和[验收数据](../../Acceptance/Parlor-RTX5070.json)。普通游玩从 [Play.cmd](../../../../out/m28-m35/town/PortableStage/Game/Play.cmd) 启动。新道具没有改变点餐交互。

## 参考和检查顺序

1. 在门内看向顶棚，观察跨翼拼缝、吊灯的层次、窗帘杆和窗框的厚度。弧形板、压条和地面取材于老式餐车的做法。实拍参考为 Ruhrfisch 的 [Wellsboro Diner](https://commons.wikimedia.org/wiki/File:Wellsboro_Diner_interior.jpg)（[CC BY-SA 3.0](https://creativecommons.org/licenses/by-sa/3.0/)）与 Davidt8 的 [Mayfair Diner](https://commons.wikimedia.org/wiki/File:Mayfairdiner10.jpg)（公有领域）。只在对照页中显示未修改的原图，两张照片都没有进入游戏包。
2. 沿吧台从甜品罩走到奶昔机，留意玻璃边缘的背景位移、杯壁水滴、磨损的镀铬与高光移动。观察出餐口上方长条光源在瓷砖和金属上的亮度分布。
3. 在咖啡杯旁停住观察液面，再看半高窗帘。蒸汽是沿竖向流动的柔边透明曲面，波纹来自局部 UV 中的周期法线。窗帘有自己的布料几何、遮罩和固定顶边，使用原有风场和运动向量。物体均为静态布景，未做可交互的流体或布料求解。
4. 切 F6 比较蓝调。离线渲染用同一份静态 Blender 模型、相机、灯位和预设，以 Cycles CPU 20 采样并降噪。离线图不含游戏角色与程序蒸汽，玻璃用近似透射，矩形灯和色调映射与引擎不同。实拍图与游戏视角不同，仅用于比较制作方法。

## 渲染约定

- 透明薄片可用 `antGlassThickness`（光程参数，米，默认 0）与 `antGlassIor`（折射率，默认 1.5）。`antSurfaceRipple` 为液面法线扰动强度，`antVaporDensity` 为蒸汽浓度。显式光程和蒸汽使用 BLEND 及 `antThinGlass`，两种用途互斥。材质文档为版本 12，带对应覆盖项的实例为版本 13。旧材质继续使用对应旧版本。
- 选用了光程的可见表面借用一次当前帧不透明 HDR 和视空间深度快照。深度遮挡和视口边界处减弱位移，缺少这份快照时保留薄玻璃反射。界面法线来自曲面，两次穿越在局部平行界面近似下求解。没有实现多层透明之间的递归折射、焦散或屏幕外折射。镜面反射独立使用屏幕追踪及局部捕获。
- HDR 环境图的前三区域为天空和两套外景。第四区域保留影院，下半区不变。第五区域储存甜品区与工作台。室内按位置修正反射方向，重叠时按权重归一化。三处室内探针分别捕获午后、蓝调的六个方向，逐 mip 独立预滤波。当前捕获通过曝光后的玩家图像恢复近似辐射度，极亮光源有截断。改动店内模型或灯位后需要重新捕获。
- `SpotLightComponent.SourceLength` 以米计，默认 0。吧台三盏灯各长 1.83 米，宽度采用直径 0.138 米的发光圆盘近似。光轴平面内投影世界 X 确定长边，接近共线时改用世界 Y。直接光和间接光都对三处位置积分，间接光分别判定可见性。实时直接阴影仍使用中心缓存，按投影方向调整半影滤波。没有为每个积分点分配独立阴影图。
- 食物接入引擎已有的漫反射包裹和屏幕扩散路径。奶昔、奶油、果肉和烘焙食品使用不同强度。玻璃、杯面、蒸汽和餐厅内部建模分别见 [Serving.py](Serving.py) 与 [Room.py](Room.py)。

## 复测

用已发布的 Blender 文件可正常编辑并重新导出。脚本 [Build.py](Build.py) 接收工作目录，要求其 `base/SourceArt` 中有未改动的 R17 原件和对应 Published 清单。工作目录中的 `built` 存放两组更新后的原件。不要将本版文件当成上一版原件。反射采集使用 [CaptureBlock.py](../Environment/CaptureBlock.py) 的去接收体副本及摄像机方向，附加位置见 [Lighting.py](Lighting.py)。[Capture.py](Capture.py) 在新目录下建立捕获副本，支持仅复核已保存的六组帧。[Probes.py](Probes.py) 需要 NumPy 和已完成的六组 faces.json，逐一校验来源与固定机位。[Audit.py](Audit.py) 独立检查实际包中的材质、探针分区、灯具、静态网格身份和环境变化范围。

若要更新反射，先在独立工作目录放入 R17 的 `base/Content/Environment/ValleySky.anttex`。以新的 `<工作目录>/probes` 为 Capture.py 的第一个位置参数，用 `--tools` 指向编译目录，用 `--project` 指向含新模型的工程。脚本只在副本里移除移动对象与反射接收体。之后向 Probes.py 传入工作目录，用支持 NumPy 的 Python 运行。它生成 `probes/Parlor.anttex` 和独立的清单，不会替换作者工程文件。输出已存在时请使用新工作目录。

在仓库根目录的 PowerShell 执行以下命令，可将一条新回放放入独立的 G 盘目录。程序自动隐藏窗口、静音、隔离偏好和存档。回放脚本的启动不涉及用户正在使用的存档。

```powershell
$env:DOTNET_ADD_GLOBAL_TOOLS_TO_PATH='0'
$env:PYTHONDONTWRITEBYTECODE='1'
$work=Join-Path $PWD ('out/r18/test-' + [guid]::NewGuid().ToString('N'))
$null=New-Item -ItemType Directory -Path $work
$env:TEMP=$env:TMP=$work
$env:DOTNET_CLI_HOME=Join-Path $work 'dotnet'
$stage=Join-Path $PWD 'out/m28-m35/town/PortableStage'
python -B Samples/AlderCreek/SourceArt/Parlor/Sweep.py $stage $work bell chrome coffee window outside
```

## 本机复测

RTX 5070，1920 × 1080，九个餐厅机位，关闭限帧和截图。依次运行 R17、R18、R18、R17，每次 810 帧。各版两次分位数取平均，单位为毫秒。

| 版本 | 帧间隔 P50 | 帧间隔 P95 | 帧间隔 P99 | GPU P50 | CPU 至提交 P50 |
|---|---:|---:|---:|---:|---:|
| R17 | 18.600 | 22.050 | 23.875 | 14.500 | 18.175 |
| R18 | 18.750 | 22.325 | 23.825 | 15.125 | 18.325 |

[无截图测量](../../../../out/r18/checked/bench/performance.json)和[动态测量](../../../../out/r18/checked/motion.json)分开记录。移动镜头的帧间变化包含真实移动，不能单凭帧差推断画面闪烁。图像来自后台玩家，实走由输入回放驱动。没有进行独立人工试玩。

玻璃对照只将六个透明材质的光程归零。甜品罩机位中有 87664 个像素至少一个颜色通道变化超过或达到 8 级。这个计数验证作用范围，不能直接衡量折射准确度。
