# 桤木溪 R24 商铺与街道

这次修改集中在两条步行路线。第一条从北街的面包店、市场走到 Redbird 餐馆的后门。第二条从南街五金店和药房经过影院，到达银行和旅店。餐馆与影院有可进入的室内，南街四家店仍是临街橱窗，背后没有可探索的楼层。

## 制作源

游戏使用已导入的资产。对应的 Blender 文件在 `SourceArt/Architecture` 和 `SourceArt/Districts`，GLB 的压缩包与哈希在 `SourceArt/Published`。修改已发布模型时直接编辑对应的 Blender 源文件，沿用原有 `antId`，再通过样例项目的 `PrepareArt.py` 导出、验证和发布。

| 来源 | 制作代码 | 内容 |
|---|---|---|
| Redbird | Restaurant.py | 餐馆后墙、咖啡炉、杯盘、冷柜、入口和吊顶 |
| Orpheum | Cinema.py | 海报、节目单、票房、墙面和入口装饰 |
| StreetNeighbours | Shopfronts.py | 四种商铺陈列、雨棚、黄铜五金、窗帘和照明 |
| MainStreet | Terrace.py | 面包店和市场的橱窗、菜单、门灯、餐馆卸货棚和停车位 |
| PublicRealm | Pavement.py、RoadPaint.py | 横坡上的标线、排水箅和树池 |
| Canopy | LeafFall.py | 树叶轮廓、中脉和路沿分布 |

`Letterpress.ps1` 使用项目内的两款字体绘制四张图集，图像均已打包进 Blender 文件。`Build.py` 是从 R23 未修订模型迁移到本版的脚本，输入为工作目录下的 `input/*.blend`、`press/*.png` 和独立的材质目录。它会拒绝在已经带有 `antPromenade` 的模型上重复添加几何。输出位于该工作目录的 `Project/SourceArt`。本次制作的 R23 源文件备份保留在本机 `out/r24/input`。

`Lighting.py` 迁移 R23 的 Startup 和 DinerInterior 两个场景。文件中原有的组件 ID 和顺序保留，新组件追加到 ComponentOrder。`TownLayout.py` 记录同一套布灯和碰撞尺寸。场景中长度大于零的聚光灯以局部 +X 为照射方向，局部 +Z 为灯管长轴。朝下的灯绕竖直轴旋转，直接光、局部阴影采样和漫反射 GI 的采样方向随之旋转。

## 复测

在工程根目录下运行，选择空的输出目录。拍摄脚本使用隐藏窗口、静音存档和固定路线。每个机位停留 56 帧，取最后一帧，原始 PPM 和 PNG 均保留在输出目录。去掉 `--views` 会使用完整路线。

```powershell
$env:DOTNET_ADD_GLOBAL_TOOLS_TO_PATH='0'
$stage='out/m28-m35/town/PortableStage'
$art='Samples/AlderCreek/SourceArt/Promenade'
python -B "$art/Capture.py" --stage $stage --work out/review24/day --views remedy brass gutter cinema
python -B "$art/Capture.py" --stage $stage --work out/review24/night --preset blue-hour
python -B "$art/Verify.py" --stage $stage --work out/review24/check --trace out/review24/night/timing.json
```

`Verify.py` 核对 Blender 源、压缩包、GLB、身份表、原生资产及灯具方向。运行时会尝试走入备餐台，再从旁边走向后门。第一条路径的预期结果是玩家胶囊在台面前停住，第二条路径要求全程落地且可通过。传入 `--trace` 后还会核对实际提交的光源数、GI 使用的光源数和虚拟资源分页错误。

实机对照使用 [本机对照页](../../../../out/r24/checked/index.html)，统计见 [RTX 5070 记录](../../Acceptance/Promenade-R24-RTX5070.json)。性能测量使用 `SourceArt/Watershed/Profile.py` 的无帧率上限隐藏窗口路线，画面对照使用固定停留帧数，两组数据分开记录。
