# Foundry · 主街制作

R15 从 Juniper 的可编辑文件继续制作。以米为单位，Blender 的 X 沿主街、Y 指向北侧店铺、Z 向上。进入引擎时 X 与 Y 互换。生成工具和材质均保留在工程内，原始照片单独用于研究。玩家包不包含外部街景照片。

## 复建入口

日常复建先使用 [BuildTown.py](../../BuildTown.py) 和 [已发布的交换件](../Published/manifest.json)。原生导入器按 [IdentitySeeds](../IdentitySeeds) 复用场景引用。正常构建无需重新下载扫描贴图或重做已经保存的几何。示例从工程根目录执行，工作目录选在工程盘。

```powershell
$env:DOTNET_ADD_GLOBAL_TOOLS_TO_PATH='0'
$env:DOTNET_GENERATE_ASPNET_CERTIFICATE='false'
$env:PYTHONDONTWRITEBYTECODE='1'
$env:PYTHONUTF8='1'
$base='G:/AntEngine/out/FoundryCheck'
$env:TEMP=$env:TMP=$env:TMPDIR="$base/tmp"
$env:DOTNET_CLI_HOME="$base/dotnet"
$env:BLENDER_USER_RESOURCES="$base/blender"
$env:BLENDER_USER_CONFIG="$base/blender/config"
$env:BLENDER_USER_CACHE="$base/blender/cache"
$env:CUDA_CACHE_PATH="$base/cuda"
$env:OPTIX_CACHE_PATH="$base/optix"
New-Item -ItemType Directory -Force -Path $env:TEMP,$env:DOTNET_CLI_HOME,$env:BLENDER_USER_CONFIG,$env:BLENDER_USER_CACHE,$env:CUDA_CACHE_PATH,$env:OPTIX_CACHE_PATH
$py='G:/Blender/5.3/python/bin/python.exe'
$blender='G:/Blender/blender.exe'
$sample='Samples/AlderCreek'
$tools='G:/AntEngine/out/m28-m35/optimized'
& $py -B "$sample/BuildTown.py" --blender $blender --tools $tools --work "$base/compiled" --dotnet-root 'C:/Program Files/dotnet'
$stage="$base/compiled/PortableStage"
& $py -B "$sample/VerifyFoundry.py" --stage $stage --report "$base/inspection.json"
& $py -B "$sample/VerifyStreetLife.py" --stage $stage --work "$base/priority" --backend null
& $py -B "$sample/StreetReel.py" --stage $stage --work "$base/walk" --backend d3d12
```

[VerifyStreetLife.py](../../VerifyStreetLife.py) 使用实际碰撞、车站事件和行人状态。它经过东侧人行横道，在轨道上等待让行事件，再退出车道，等待到站、折返。最后一条命令使用程序生成的玩家输入，只控制方向、移动和交互。测试均隐藏窗口，使用新建的工作目录和独立静音存档。游戏入口 `Game/Play.cmd` 仍供手动游玩。

## 修改造型

已有工程里可直接编辑 `Districts/Foundry.blend` 的 Export 集合。每个网格有自己的 `antId`，例如车厢是 `foundry.car.saloon`，前后轴复用 `foundry.car.bogie`。编辑后通过正式导出桥重新导出。不要修改仍在使用的标识或把绑定后的物体随意合为一个静态网格。

从头制作时使用另一份工作目录。下表列的是配方依赖。复建脚本在后台运行，`--` 后第一个位置参数是工作目录。大写组名对应工程资产名。

| 脚本 | 输入和依赖 | 生成内容 |
| --- | --- | --- |
| [Paving.py](Paving.py) | Juniper 原始五组路面放在 `base/SourceArt/Districts`。扫描图放在 `scans`。另用旧素材目录 `maps` | 支承环、接缝、表面起伏和成组的 VT 贴图 |
| [Spring.py](Spring.py) | Juniper 的 `base/SourceArt/Districts/PublicRealm.blend` 和 `maps` | 五棵行道树、远处枝梢、标线 |
| [Promenade.py](Promenade.py) | 当前工程的 June、Tess 原始绑定和动作 | Jean、Iris 两位配角。保留站立和步行，重新绑定帽子与面包袋 |
| [Forge.py](Forge.py) | `maps` 和上一步生成的 `built/Jean.blend` | 立面、廊台、钟楼、车厢、司机、轨道、行李架及橱窗 |
| [Assembly.py](Assembly.py) | 完成导入的候选工程和一份尚无 Foundry 演员的 Juniper 启动场景 | 新组件、演员、控制器字段及碰撞，ID 按场景和角色稳定派生 |
| [Chime.py](Chime.py) | 数学合成的两次敲击 | 单声道 22050 Hz 出发铃声 |

```powershell
$src=(Resolve-Path "$sample/SourceArt/Foundry").Path
$common=@('--background','--factory-startup','--disable-autoexec','--threads','6','--python-exit-code','27')
New-Item -ItemType Directory -Force -Path "$base/built"
& $py -B "$src/Scans.py" --folder "$base/scans"
& $blender @common --python "$src/Promenade.py" -- $base
& $blender @common --python "$src/Paving.py" -- $base Macadam ChipSeal RoadMend BroomFinish Terrazzo
& $blender @common --python "$src/Spring.py" -- $base
& $blender @common --python "$src/Forge.py" -- $base Commerce Freight Mobility Wayside Windows
```

`built` 下的结果可先独立查看。配方只读 Juniper 的原始文件，最终封装使用经过核对的正式工程。复用旧版本的 [StreetStudy 贴图](../StreetStudy/Sources.json) 时，按该目录的 [Fetch.py](../StreetStudy/Fetch.py) 做摘要验证。[Scans.py](Scans.py) 默认仅校验本地文件，缺图时可加 `--download` 获取并逐项验收。新的 [PavingSources.json](PavingSources.json) 记录两套扫描的来源、作者、文件名与 SHA-256。[Asphalt 01](https://polyhaven.com/a/asphalt_01) 和 [Road Damaged Clean](https://polyhaven.com/a/road_damaged_clean) 按 [Poly Haven 的 CC0 许可](https://polyhaven.com/license) 使用。

## 街景依据与光照

沿街二层外廊、架空线路、窄店面和天际线分别参考了 [Sonora 的 Washington Street](https://commons.wikimedia.org/wiki/File:Sonora.JPG) 和 [Placerville 街口](https://commons.wikimedia.org/wiki/File:Downtown_Placerville,_CA_2021.jpg)。保留桤木溪原本的地块和动线。街车的结构参考 [Western Railway Museum 的 Sacramento Northern 62](https://www.wrm.org/visit/car-roster/passenger-cars/streetcars/item/91-sacramento-northern-62) 所示双端、拱顶布置。七号车尺寸、外观、路线和商标均为本街区设计。

地面高度取同一份位移扫描的低频分量，保留原始车辙和修补带，法线图只补足高频信息。贴图使用非颜色空间读取数字，颜色图最后仍输出 sRGB。高度裁剪和边界归零使相邻道路网格连续。脚下碰撞复用测量过的路拱，没有把毫米级石子变成独立碰撞体。

离线参照由 [Reference.py](../StreetStudy/Reference.py) 运行 Cycles，读取 [Cameras.json](../StreetStudy/Cameras.json)、启动场景、附加区域、当前灯光预设和作者文件里的变换。只取静态构图，不重演实时骨骼动作或风场。与引擎的曝光、空气透视及反射方法不同。直接比较遮挡和造型时宜同时看两边的阴影区域，勿把全画面亮度差当成 GI 误差。

动态反射的离屏部分要重新生成。使用 [CaptureBlock.py](../Environment/CaptureBlock.py) 从独立副本移除固定反射接收物及移动街车和行人，禁用屏幕追踪与自动曝光，分别采集街道、影院和餐馆的正交轴六面。再使用 [BakeBlock.py](../Environment/BakeBlock.py) 重新预过滤各分区。曝光、店面或大型遮挡物变化之后应复核反射，特别留意车内玻璃或橱窗中是否出现旧店铺轮廓。

