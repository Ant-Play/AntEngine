# 桤木溪 · Foxtail 制作说明

当前 `SourceArt` 下的十个 Blender 文件可以直接打开、编辑和导出。首次构建可复用 `Published/manifest.json` 记录的交换文件。只有源文件哈希匹配时才会直接解压 GLB。修改过源文件时，按 [PrepareArt.py](../../PrepareArt.py) 的导出路径重新生成交换文件和导入记录。

## 从上一版造型开始复建

这里的脚本是从 Silver 源文件到 Foxtail 源文件的一次建模过程。输入应使用保留的 Silver 版 `SourceArt`，其中的工程目录结构保持原样。同一个处理过程重复叠加会让门窗、花草和服装重复出现。本机备份在 `out/foxtail/backup/SourceArt`，扫描材质在 `out/silver/maps`。处理结果写到指定工作目录的 `finishedV2`。角色和场景的原文件哈希、结果哈希与网格清单写在对应的 JSON 中。

以下命令从仓库根目录运行。Blender 脚本使用本机已安装的 Blender 5.3 和它附带的 NumPy。场景纹理来源与授权信息见 [StreetStudy](../StreetStudy/README.md) 和 [People](../People/README.md)。

```powershell
$work = 'G:/AntEngine/out/foxtail-rebuild'
$source = 'G:/AntEngine/Samples/AlderCreek/SourceArt/Foxtail'
$originals = 'G:/AntEngine/out/foxtail/backup/SourceArt'
$maps = 'G:/AntEngine/out/silver/maps'
$blender = 'G:/Blender/blender.exe'
$env:DOTNET_ADD_GLOBAL_TOOLS_TO_PATH = '0'
$env:PYTHONDONTWRITEBYTECODE = '1'
$env:TEMP = "$work/tmp"
$env:TMP = $env:TEMP
$env:TMPDIR = $env:TEMP
$env:CUDA_CACHE_PATH = "$work/cuda"
$env:OPTIX_CACHE_PATH = "$work/optix"
New-Item -ItemType Directory -Force -Path $env:TEMP,$env:CUDA_CACHE_PATH,$env:OPTIX_CACHE_PATH
$options = @('--background','--factory-startup','--disable-autoexec','--threads','8','--python-exit-code','17')
& $blender @options --python "$source/Rebuild.py" -- --originals $originals --maps $maps --work $work --passes Buildings,Finish,TreesAndFields,Life MainStreet PublicRealm Harvest
& $blender @options --python "$source/Rebuild.py" -- --originals $originals --maps $maps --work $work --passes TreesAndFields Canopy Hillside
& $blender @options --python "$source/Rebuild.py" -- --originals $originals --maps $maps --work $work --passes Buildings,Finish Redbird
& $blender @options --python "$source/Rebuild.py" -- --originals $originals --maps $maps --work $work ShopGoods
& $blender @options --python "$source/Residents.py" -- --originals $originals --work $work Nora June Tess
& $blender @options --python "$source/Studio.py" -- "$work/studio" front rear wheel glass lamp profile clay
```

## 需要保留的约定

* 场景为米制，Blender 里 Z 向上。导出时沿街方向由 Blender 的 X 对应到 Ant 的 Y。车的局部 X 朝向车头。原有车体、玻璃、座椅和轮组在导入表里的键保持不变。
* `Buildings.py` 按独立连通体去掉旧填充。更新墙体后也要检查内侧、侧窗、屋顶和雨篷。车身和门窗边缘不要用两张共面面片模拟。
* `Finish.py` 以线性反射率混合涂层，再生成颜色、法线、遮蔽、粗糙度和金属度。贴图遮罩应贴合雨水、车流和摩擦位置。与底材有高度差的固定件仍用几何。
* `TreesAndFields.py` 的草簇、针叶和桤木枝条使用真实摆放。枝条在 Blender 的 UV 里从 V=0 生长到 V=1。glTF 导出会翻转 V 方向。只有带裁切和漫反射包裹的非蒙皮网格响应风场。半透明玻璃、实心树干和角色头发保持独立。
* `Residents.py` 以绑定姿势作眼眶测量，叠加眼睑、发丝和布料，再给现有骨骼动作加视线和头部节奏。导出后运行 [VerifyPeople.py](../People/VerifyPeople.py) 检查每位镇民只含一个角色网格、一个蒙皮、57 个关节和三段动作。
* 反射捕获要在天空和两套光照确定后运行。按 [CaptureBlock.py](../Environment/CaptureBlock.py) 的参数指定新的工作目录，再以同一个工作目录运行 [BakeBlock.py](../Environment/BakeBlock.py)。检查所有 36 张捕获和 8 级输出后再替换 `Content/Environment/ValleySky.anttex`。镜头处理、近场反弹、风动、车辆和已有局部反射在捕获中排除，以免重复计入。
