# 桤木溪街区的美术源与光照参考

本页描述如何复做绿车、Marigold 橱窗、Redbird 餐馆和街景细节。正常打开工程、构建和游玩都不需要联网。可编辑的 Blender 文件仍在 `Architecture`、`Districts` 中，每组都有 `Export` 集合。[发布清单](../Published/manifest.json) 绑定源文件和 GLB 压缩件。[项目构建工具](../../PrepareArt.py) 默认优先复用匹配的已发布资产。

## 取材和比例

- [Sonora 华盛顿街的实景](https://commons.wikimedia.org/wiki/File:Sonora.JPG) 用于核对二层砖砌街楼、遮阳篷阴影和街树的比例。
- [西雅图餐馆柜台的实景](https://commons.wikimedia.org/wiki/File:Diner_Lunch_Counter.jpg) 用于核对座椅、奶白台面、镀铬收边、餐具与咖啡器具。两张照片仅用于观察。
- [Sources.json](Sources.json) 列出 23 组素材和 100 个文件的作者、下载地址、长度和 SHA-256，按 [Poly Haven CC0](https://polyhaven.com/license) 使用。包括扫描表面、食物、消防栓、盆栽、灌木和树枝。可见字样、包装和价签由 [Press.py](Press.py) 用项目自带字体排版。
- 环境天空另有[来源记录](../Environment/Sources.json)。街道和室内反射从运行中的 AntRuntime 拍摄，保留原天空的 8 级 mip。

## 在独立工作目录复建

下面的命令从工程根目录运行，使用本机 Blender 和 G 盘缓存。先在当前 PowerShell 进程设置临时目录，关闭脚本自动执行。需要有 Pillow 和 NumPy 的 Python 生成印刷图集。Blender 自带的 Python 负责几何与表面处理。

```powershell
$env:DOTNET_ADD_GLOBAL_TOOLS_TO_PATH = '0'
$env:PYTHONDONTWRITEBYTECODE = '1'
$work = 'G:/AntEngine/out/StreetRebuild'
$env:TEMP = "$work/tmp"
$env:TMP = $env:TEMP
$env:BLENDER_USER_RESOURCES = "$work/blender"
$env:BLENDER_USER_CONFIG = "$work/blender/config"
$env:BLENDER_USER_CACHE = "$work/blender/cache"
$env:CUDA_CACHE_PATH = "$work/cuda"
$env:OPTIX_CACHE_PATH = $env:CUDA_CACHE_PATH
New-Item -ItemType Directory -Force -Path $env:TEMP,$env:BLENDER_USER_RESOURCES,$env:BLENDER_USER_CONFIG,$env:BLENDER_USER_CACHE,$env:CUDA_CACHE_PATH
$src = 'Samples/AlderCreek/SourceArt/StreetStudy'
$maps = 'G:/AntEngine/out/silver/maps'
python -B "$src/Fetch.py" --target $maps
python -B "$src/Press.py" "$work/cache/v2/shop-letterpress.png"
& G:/Blender/blender.exe -b --factory-startup --disable-autoexec --python-exit-code 17 --python "$src/BuildStudy.py" -- --maps $maps --work $work FountainGoods ShopGoods Canopy
```

`Fetch.py` 默认只校验。需要在其他机器重取原始贴图时，添加 `--download` 并选择空的 `--target`。已有文件校验不符时会报错，避免覆盖手工修改。不同配方应指定新的 `--work`，以免复用旧贴图缓存。

`FountainGoods` 是餐馆陈列和卡座细节，`ShopGoods` 是店铺与车灯细节，`Canopy` 包括林带和街具。三组原生模型按 `antId` 绑定，通过 [TownLayout.py](../../TownLayout.py) 装入对应的常驻或流送区域。重建结果位于 `finishedV2`，不自动写回已发布的源文件。

对旧模型的修改是一次性加工。以旧版的原始 `SourceArt` 为输入，本机副本在 `G:/AntEngine/out/silver/backup/SourceArt`。新模型已经包含加工结果，日常二次创作直接编辑成品。需要复做原版加工时，在上面 Blender 命令的 `--work $work` 后接 `--originals G:/AntEngine/out/silver/backup/SourceArt`，再指定以下组名。

- `MainStreet` 调整橱窗纵深、车漆、磨损和价牌。`Dressing Redbird` 重排餐具、收边和吧台。
- `PublicRealm Hillside Harvest StreetNeighbours Printworks Orpheum` 处理坡地、林冠、街具和其余店面。
- `Macadam ChipSeal RoadMend Terrazzo BroomFinish SierraFired` 保留高密度地面几何，叠加真实尺度的颜色、法线和粗糙度。

重新导入时保留 [IdentitySeeds](../IdentitySeeds)，用 [VerifyHarvest.py](../../VerifyHarvest.py) 核对组件、灯具类型和树干碰撞，用 [TownTerrain.py](../../TownTerrain.py) 的 `--verify` 核对地形。Blender 文件可能包含版本和路径元数据。复建核对几何、材质和标识，发布复验则按固定 GLB 和导入件逐字节核对。

## 同机位参考

[Cameras.json](Cameras.json) 存储 Blender 米制坐标和垂直视场角。实机使用 [CaptureStreet.py](../../CaptureStreet.py)，逐个机位停留，读取 1920 × 1080 帧缓冲。离线脚本读取实际场景层级、流送原点和灯位，共 656 个静态摆放和 56 盏灯。两条路径使用独立输出目录，建议顺序运行。

```powershell
python -B Samples/AlderCreek/CaptureStreet.py --stage out/m28-m35/town/Stage --work "$work/d3d12"
& G:/Blender/blender.exe -b --factory-startup --disable-autoexec --python-exit-code 17 --python "$src/Reference.py" -- "$work/cycles" --samples=36
& G:/Blender/blender.exe -b --factory-startup --disable-autoexec --python-exit-code 17 --python "$src/Reference.py" -- "$work/cycles" --samples=36 --dusk
```

Cycles 参考采用 1280 × 720、36 采样、AgX 和降噪。静态参照图省去实时人物，灯光功率、锥角过渡、曝光、透明材质和天空贡献按近似值设置。用于比较形体、尺度、明暗和遮挡。它不能作为 D3D12 的逐像素真值或性能基准。

如需重做环境反射，使用 [CaptureBlock.py](../Environment/CaptureBlock.py) 的 `--tools` 和全新 `--work` 创建独立项目并采集 36 个立方体面，随后运行 [BakeBlock.py](../Environment/BakeBlock.py) 指向同一 `--work`。验证输出 `Street.anttex` 的天空分层、预过滤和灯光预设，再更新项目中的 `ValleySky.anttex`，保留原有资源标识。
