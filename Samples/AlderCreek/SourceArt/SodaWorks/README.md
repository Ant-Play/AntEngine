# Redbird 吧台制作和复核

本次范围是餐厅的顾客席、吧台与背后工作台。街道、车、角色和其他商店不在本轮替换范围。游戏里的设备是静态布景，点餐仍通过 Nora 和靠窗卡座完成。

## 制作依据

- 吧椅按 [Petersen 固定式吧椅](https://www.kpetersen.com/pages/budget-soda-fountain-counter-stools)的柱脚尺度和 [6070-656 靠背椅](https://www.chairsandbarstools.com/counter-stool-6070656.aspx)的坐面尺度设计。70 毫米立柱、191 毫米钟形底罩和约 406 毫米座面在 Blender 中以米建模。坐垫上片按平面裁剪，侧围沿周长展开，靠背拼色按实际缝线分片。支架、滚边、螺钉和线迹是几何。旋转角是固定摆位。
- [老式单轴搅拌器实物记录](https://auctions.mellorsandkirk.com/catalogue/lot/6e31b0d53e896b7b3ab822c5a5ce7747/6d0808242845d9a724247bb4d43cabe3/fine-art-antiques-collectors-sale-lot-566/)和 [Hamilton Beach 单轴机资料](https://pics.acitydiscount.com/specs/HMD200.pdf)用于判断尺度、杯座及动力头关系。Swift 58 的压铸机柱、机盖、支架和铭牌由本项目制作。
- [双头咖啡机参考](https://lamarzoccousa.com/commercial-products/espresso-machines/linea-classic-s/)用于判断台深与冲煮头、蒸汽阀和杯架的位置。Pacific 为场景自制型号。机壳、软管与接水盘均按可见结构建模，散热槽使用深色槽口和凸起百叶。没有制作内部传动、加热或实际流体。
- [Sources.json](Sources.json)记录 [Poly Haven CC0](https://polyhaven.com/license) 每个文件的来源、作者、字节数和 SHA-256。收银机、电水壶、木砧板和青柠沿用原模型的网格、UV 和法线。小窗使用引擎薄玻璃。红白皮革、橡木、大理石各用对应表面数据，颜色和粗糙度做了调整。拉丝、镀铬、釉面与喷漆各用独立程序纹理。实物照片没有作为游戏贴图。

## 从源文件复核

日常编辑直接用 [Redbird.blend](../Architecture/Redbird.blend) 和 [FountainGoods.blend](../Architecture/FountainGoods.blend)。这两个文件内已经打包图像，正常导出不需要联网。沿用两个组的全部静态网格 ID，模型与场景碰撞分开保存。调整椅子时同步更新 [TownLayout.py](../../TownLayout.py) 与 [DinerInterior.antscene](../../Content/Scenes/DinerInterior.antscene)。

[Build.py](Build.py) 是从 Foundry 到本版的增量制作脚本。输入必须是与脚本内哈希一致的原始两份文件，切勿在成品上重复加装配件。工作目录内的 `base/SourceArt/Architecture/` 保留输入，`maps/` 放来源文件，`built/` 接收结果。当前开发机的制作工作目录为 `out/r16`。若另起制作工作目录，应先准备上述两份原件。以下命令在仓库根目录执行，使用工程盘上的缓存与后台 Blender。

```powershell
$env:DOTNET_ADD_GLOBAL_TOOLS_TO_PATH='0'
$env:PYTHONDONTWRITEBYTECODE='1'
$work=Join-Path $PWD 'out/r16'
$source=Join-Path $PWD 'Samples/AlderCreek/SourceArt/SodaWorks'
$env:TEMP=$env:TMP=Join-Path $work 'tmp'
$env:BLENDER_USER_RESOURCES=Join-Path $work 'blender/scratch/blender'
$env:BLENDER_USER_CACHE=Join-Path $work 'blender/scratch/blender/cache'
$env:BLENDER_USER_CONFIG=Join-Path $work 'blender/scratch/blender/config'
$env:DOTNET_CLI_HOME=Join-Path $work 'dotnet'
python -B "$source/../StreetStudy/Fetch.py" --target "$work/maps" --sources "$source/Sources.json"
& G:/Blender/blender.exe -b --factory-startup --disable-autoexec --threads 6 --python-exit-code 27 --python "$source/Build.py" -- $work
```

缺少原料时，为 Fetch.py 增加 `--download` 可按清单获取缺失文件。修改材质烘焙公式时应改变缓存键，或在新的工作目录重烘。导出与导入分别使用 [PrepareArt.py](../../PrepareArt.py) 和 AntImport。更新发布归档前检查静态网格 ID、原料收据和场景碰撞。

## 实机检查

```powershell
$stage=Join-Path $PWD 'out/m28-m35/town/PortableStage'
$run=Join-Path $work ('manual-' + [guid]::NewGuid().ToString('N'))
python -B "$source/Check.py" $stage "$work/check.json"
python -B "$source/Views.py" $stage "$run/day"
python -B "$source/Views.py" $stage "$run/details" --details
```

[Views.py](Views.py) 使用隐藏的 D3D12 窗口、独立静音设置和存档，先后拍摄九个常规机位和五个特写。固定机位可以进入不可站立的位置，不能据此判断玩家能否到达。[Timings.py](Timings.py) 只测不截图，同一台机器以旧、新、新、旧的顺序分别运行。报告按各次的分位数取平均，包含切换机位的开销。不要把它解读成全城步行平均帧率。[Clay.py](Clay.py) 的灰模图由 Blender 单独生成，仅用于检查几何。

[14 个机位对照](../../../../out/r16/checked/index.html) · [验收记录](../../../../out/r16/checked/results.json)
