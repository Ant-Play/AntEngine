# Redbird 餐馆与 Nora

[本机对比页](../../../../out/r19/checked/index.html) · [独立静态模型](../../../../out/r19/checked/Nora-Static.blend) · [通用 GLB](../../../../out/r19/checked/Nora-Static.glb) · [项目中的角色源文件](../People/Nora.blend)

## 角色

Nora 是桤木溪餐馆的成年服务员。先用正面、转面和侧面检查眼睑、眼眶、鼻唇和下颌，再用全身与背面检查肩线、腰带、臀线、裙摆和鞋底。静态文件内的姿势已烘焙，角色穿着完整制服。Blender 中保留相机和四盏棚灯，GLB 中只保留模型及材质。

本轮没有修改对话或动作。游戏仍使用原有 63 关节骨架、托盘和四段动画。独立模型和游戏里的姿势不同。两个版本各有适用的检查方式。

* `PortraitStudio.py` 在临时副本里移除托盘，调整中立姿势，烘焙网格并去掉绑定。用 Cycles 检查金发、蓝色虹膜、雀斑、制服裁剪与背面。静态版有 22 个网格，35 张内嵌图片，783,336 个三角形。
* `VerifyPortraits.py` 在 AntRuntime 中对准原有角色，核对真实光照和正常材质路径。游戏版合并为一个蒙皮网格，包含托盘，共 806,804 个三角形、31 个材质分段。旧版有 589,116 个三角形、44 个材质分段。
* `Revision.py` 从两个 GLB 逐关节核对名称、次序、逆绑定矩阵、插值方式和时间、数值数组。校验同时覆盖 72 个原有网格引用和既有场景组件。角色工作不涉及重录表演。
* `NoraGuide.png` 是为本项目生成的虚构成年女性正面美术参考。它用于注册肤色和五官纹理。角色在三维网格上塑形。眼球、泪线、睫毛、眉毛、发型和衣服均有独立几何。原项目人体底模与服饰来源沿用角色目录的说明。

## 引擎材质

glTF 材质的 `extras.antPortraitResponse` 是 0 到 1 的可选强度。缺省为 0。只有显式使用该参数的基础材质才需要 AntMaterial 14，带有该覆盖项的实例使用 AntMaterial 15。已有材质继续按它们需要的旧版本保存。D3D12 每个图元的常量布局保持不变。

| 用途 | 配套参数 | 渲染路径 |
|---|---|---|
| 面部与身体 | `antDiffuseWrap` | 平滑明暗交界、双粗糙度高光和分离的屏幕空间皮肤扩散 |
| 角膜和虹膜 | `antIrisDepth`、清漆层 | 虹膜折射偏移、角膜法线和有限光源的镜面反射 |
| 头发 | `antFiberAnisotropy` | 依照发束 UV 方向计算两组高光及透射 |

静态与蒙皮网格共用像素着色器，角色响应按材质启用。GLB 可在第三方软件中读取标准 PBR 材质，其他查看器的光照与扩散效果会有差别。屏幕扩散依赖 HDR 和时域解析，也无法恢复屏幕外的光照。发型采用成束网格加细丝，仍会有较整齐的轮廓。皮肤、眼部和头发均采用实时近似。此轮未实现逐根毛发模拟、扫描级多表情重建或多层皮肤体积散射。

## 餐馆

* `Banquettes.py` 用独立的压缝表面、双色软包、滚边、镀铬底座和碎纹桌面重建三个卡座。桌面高度保留 849 mm。中间的服务位保持净空。
* `Wallbox.py` 制作点唱机、调味架、杯碟和餐巾盒。`Griddle.py` 负责冷热色不同的松饼表皮、酱汁、莓果、餐具和桌花。`Lettering.ps1` 用项目字体制作原创菜单和标签。
* `Shopfront.py` 负责门头细部、外墙回边、通风口、侧巷管线、收货口、墙板和灯具。保留上一轮吧台主体、玻璃和原有入口通道。
* `Pendant.py` 调整常驻场景的两盏过道灯，并在餐厅区域内加入两条窗边灯和菜单灯。布局参数同步至 `TownLayout.py`。
* `Parlor/Probes.py` 的 `--street` 模式同时更新室内和街道反射。四个位置各采集午后与蓝调六个方向，按区域分开预滤波。逐级按字节核对天空和影院。

## 复查

在仓库根目录执行下列命令。以下两项读现有便携包，不启动游戏窗口。项目内的 `SourceArt/Published/manifest.json` 保留源文件和发布缓存之间的映射。常规构建可直接复用缓存。

```powershell
$env:DOTNET_ADD_GLOBAL_TOOLS_TO_PATH='0'
$env:TEMP=$env:TMP=(Resolve-Path 'out/r19/tmp').Path
python -B Samples/AlderCreek/SourceArt/Redbird/CheckRedbird.py out/m28-m35/town/PortableStage out/r19/checked/recheck.json
python -B Samples/AlderCreek/SourceArt/Redbird/Revision.py out/r19
```

用 `CompareProfiles.py out/r19` 可重查同机位的 GPU 对照。它核对两个包中的着色器、程序、场景资产差异和固定镜头，并把面部与背景的像素差异分开统计。渲染器的 `AntDynamicLightingProof` 还用同一受光平面测试参数的分档变化和恢复。

本机美术重建脚本的参数为工作目录。需保留 `out/r19/base` 中记录哈希的改版前源文件、`maps` 里的原有授权材质、`exchange/glb` 和 `sizes.json`。先执行 `Lettering.ps1` 生成印刷图集，再用 Blender 后台运行 `Room.py <工作目录> all` 和 `Nora.py <工作目录> 2`。静态副本由 `PortraitStudio.py <工作目录> static-final figure uniform three front rear side hair` 和 `Still.py <工作目录>` 依次生成。脚本读取基线，在工作目录输出新版本。不要把新版源文件再当成旧版输入。

在本机中文 MSVC 和 Ninja 下，隐藏构建进程的代码页会影响头文件依赖。构建时使用隔离进程的 UTF-8 输出编码。可用 `ninja -t deps` 核对包含 `MaterialAsset.h` 的对象文件。若旧目录曾显示 0 条依赖，改用干净的构建目录。
