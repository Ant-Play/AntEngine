# R17 · Redbird 早餐营业

本轮只制作 Redbird 的吧台、后方工作台及五把旋转椅。沿用 R16 的静态网格标识、遮挡边界、点餐逻辑和靠窗卡座。杯子、票据、奶昔、蛋糕与器具均为静态道具，加入新陈设不会增加游戏交互。

## 先看实机

[20 组同机位前后对照](../../../../../out/r17b/checked/index.html) · [蓝调时刻](../../../../../out/r17b/screens/blue/bar.png) · [实测记录](../../../Acceptance/CounterService-RTX5070.json)

站在长吧台前先看机器支脚、杯碟底部和木砧板，再沿客席看条纹布、点单夹与椅背。按 F6 可以检查日夜切换。对照页中有部分用于检查物件背面或操作侧的自由相机机位。灰模使用单独的 Blender 摄影棚。

## 本机实测

RTX 5070，1920 × 1080，关掉截图与限帧，按 R16、R17、R17、R16 的顺序跑同一条 9 机位路线，每次 810 帧。下表是各版两次运行分位数的平均值，单位为毫秒。相机切换、其他后台负载和单次波动都会影响尾部数据。

| 版本 | 帧间隔 P50 | 帧间隔 P95 | 帧间隔 P99 | GPU P50 |
| --- | ---: | ---: | ---: | ---: |
| R16 | 18.050 | 21.425 | 23.625 | 13.450 |
| R17 | 18.075 | 21.525 | 23.175 | 14.025 |

新版 P95 的变化为 +0.100 毫秒。两轮采样不足以归因到某个材质或某盏灯。记录见[无截图实测](../../../../../out/r17b/checked/bench/performance.json)。

后台 D3D12 实走 31 个路点，呈现 5123 帧，完成一次点单、送达、取餐和清台。20 个午后与 9 个蓝调机位对应帧均无缺失 VT 页。两个资产组保持 22 个网格身份，其余 13 个网格的位置和拓扑相同，重新导出产生了微小的 UV 和切线差异。详见[网格对照](../../../../../out/r17b/checked/boundaries.json)。

从原始图像通道到常驻 mip 的[遮蔽检查](../../../../../out/r17b/checked/occlusion.json)覆盖 48 个 ORM 材质，其中 36 个红通道有变化。只有静态工作面使用了新烘焙。玻璃近距离的折射、金属反射的连贯性、糖浆瓶的重复和奶油的规则轮廓仍有改进空间。此版本仅作为餐厅评审样本。

## 这版解决的问题

- R16 的颜色和法线进入游戏，ORM 只连接了粗糙度 G 与金属度 B。Blender 导出的 glTF 缺少 `occlusionTexture` 时，AntImport 按 glTF 语义用 255 补入红通道。[Breakfast.py](Breakfast.py) 仅在本次制作的材质上把 R 接到 glTF Material Output 的 Occlusion 插口。青柠原件只有灰度粗糙度，不将其作为遮蔽使用。
- [Coverage.py](Coverage.py) 分别检查导入的线性贴图和游戏实际常驻的贴图。虚拟纹理的常驻文件只含低分辨率 mip，比较均值与变化范围。完整常驻版本还会比对遮蔽通道的哈希。[Boundaries.py](Boundaries.py) 对比静态网格身份，另检查房间其余网格的拓扑、位置、UV 和切线差异。
- [Contact.py](Contact.py) 从已完成的两组网格做局部半球可见度烘焙。前台 1152 × 300 点，后台 1024 × 128 点，每点发射 32 条余弦加权射线，距离上限 0.295 米。仅写入间接光遮蔽。没有把光源方向或阴影画进颜色贴图。小件放置改变后需重烘两组，移动角色的遮蔽仍由运行时计算。
- [TownLayout.py](../../../TownLayout.py) 内的 `booth_lights` 只调整长吧台一侧三盏吊灯，给第一层搁架底部新增三个向下照明的光源。它们近似连续灯带，沿瓷砖墙仍有亮度变化。
- [Patina.py](Patina.py) 按机身的实际轮廓和拼缝放置瓷漆磨损。五张座垫单独展开上表面，使用原来红皮革的纹理与法线，调整坐压位置的粗糙度。台面按整块石板展开，加入擦拭与杯环。表面细节均随物体固定。
- [Morning.py](Morning.py)、[Paper.py](Paper.py)、[Linen.py](Linen.py)、[Fountain.py](Fountain.py)、[Prep.py](Prep.py) 和 [Pastry.py](Pastry.py) 制作出餐和备餐道具。胡萝卜蛋糕复用项目已有的 [Poly Haven CC0 素材](https://polyhaven.com/a/carrot_cake)。摄影 Greg Zaal，处理 James Ray Cock。输入文件和哈希在 [Sources.json](Sources.json) 与[上一版清单](../Sources.json)。切开的青柠、奶昔和奶油是本地程序建模。菜单和小票由 [PrintStock.ps1](PrintStock.ps1) 使用项目内的两款字体及系统字体排版。

牛角包按盘面重新对齐。以实际餐盘为目标，从扫描网格的每个顶点上方发射一条向下的射线，检查底部净空。[着盘检查](../../../../../out/r17b/pastry.json)保留了位移和穿插计数。

## 离线复建

正常编辑直接打开 [Redbird.blend](../../Architecture/Redbird.blend) 与 [FountainGoods.blend](../../Architecture/FountainGoods.blend)。它们已打包纹理。以下步骤仅用于从上一版原件重新生成，工作目录为工程盘上的独立目录。当前制作机保留了 `out/r17b/base/SourceArt/Architecture` 中的 R16 原件。脚本拒绝把已完成的版本当作输入反复叠加。

```powershell
$env:DOTNET_ADD_GLOBAL_TOOLS_TO_PATH='0'
$env:PYTHONDONTWRITEBYTECODE='1'
$work=Join-Path $PWD 'out/r17b'
$source=Join-Path $PWD 'Samples/AlderCreek/SourceArt/SodaWorks/Breakfast'
$env:TEMP=$env:TMP=Join-Path $work 'tmp'
$env:DOTNET_CLI_HOME=Join-Path $work 'dotnet'
$env:BLENDER_USER_RESOURCES=Join-Path $work 'blender/scratch/blender'
$env:BLENDER_USER_CACHE=Join-Path $work 'blender/scratch/blender/cache'
$env:BLENDER_USER_CONFIG=Join-Path $work 'blender/scratch/blender/config'
python -B "$source/../../StreetStudy/Fetch.py" --target "$work/maps" --sources "$source/../Sources.json"
python -B "$source/../../StreetStudy/Fetch.py" --target "$work/maps" --sources "$source/Sources.json"
& "$source/PrintStock.ps1" -Work $work
& G:/Blender/blender.exe -b --factory-startup --disable-autoexec --threads 6 --python-exit-code 27 --python "$source/Breakfast.py" -- $work
```

若原料目录不全，在相应 Fetch.py 命令加 `--download` 即可按哈希补齐。先制作 FountainGoods，随后 Redbird 烘焙时临时载入道具，完成后释放临时数据，避免在两个文件中重复保存相同网格与纹理。使用 [PrepareArt.py](../../../PrepareArt.py) 导出、导入并更新身份记录。后台检查使用 [Views.py](../Views.py) 的默认、`--details` 与 `--service` 三条路线。关闭截图的帧耗复测见 [Timings.py](../Timings.py)。
