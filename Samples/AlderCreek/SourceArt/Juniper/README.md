# 桤木溪 Juniper 美术源文件

这些 Blender 脚本为已经发布的上个版本制作增量细节。正式项目里保留更新后的可编辑文件、导出凭据与导入身份。美术人员可以直接编辑这些源文件。需要从上一版重做本轮细节时，在工程盘单独准备工作目录，再把原版文件按相对路径放在 `backup/SourceArt` 下。不要把已加工过的模型当作输入重复叠加。

## 角色

- `Residents.py` 的 `shape` 阶段沿原绑定姿势制作眼球、眼睑包裹、毛孔、唇褶、油脂分布、卷发和衣料。卷发根部按原有发束取样，长发和短发沿实际轮廓投射。保留头部与眨眼权重。
- `animate` 阶段复用中间文件。在头骨下增加下颌、左右嘴角和眉部控制，保存凝视、左右错开的眨眼和对话动作。对话是一段表达性动作，没有按语音音素同步。脚掌使用每秒 1.05 米、36 帧每周期、每秒 30 帧的直线路程。更换行走速度时，需一起改变步长或播放率。
- 托盘随根骨独立移动。先给出桌面轨迹，再逆解双臂，计算小臂旋转、指节和手腕。落盘时让出相邻餐具的位置。餐桌局部高 0.849 米，盘底预留 0.5 毫米。第 55 到 102 帧盘底锁定。Nora 含祖先节点使用 64 个骨骼调色板槽位，继续扩展前应先处理这个上限。

以下命令在仓库根目录执行。Blender 配置、临时文件、导出物和报告应指向工程盘工作目录。

```powershell
$env:DOTNET_ADD_GLOBAL_TOOLS_TO_PATH='0'
$env:PYTHONDONTWRITEBYTECODE='1'
$work='G:/AntEngine/out/juniper'
$src='Samples/AlderCreek/SourceArt/Juniper'
$env:TEMP=$env:TMP="$work/scratch"
$env:BLENDER_USER_CONFIG="$work/blender/config"
$blender='G:/Blender/blender.exe'
& $blender -b --factory-startup --disable-autoexec --threads 6 --python-exit-code 17 --python "$src/Residents.py" -- $work shape Nora June Tess
& $blender -b --factory-startup --disable-autoexec --threads 6 --python-exit-code 17 --python "$src/Residents.py" -- $work animate Nora June Tess
& $blender -b --factory-startup --disable-autoexec --threads 6 --python-exit-code 17 --python "$src/CheckContacts.py" -- $work
& $blender -b --factory-startup --disable-autoexec --threads 6 --python-exit-code 17 --python "$src/CheckSteps.py" -- $work
```

`ServiceTable.py` 是上一版餐桌的单次迁移。新造街区的 `Districts/Harvest.py` 已留出同一席位。生成物写到 `finishedV2`。使用正式 Blender 导出器和 `AntImport` 进行独立预导入，并核对每个已有网格的键、标识与发布路径。预检目标要从与本次身份种子一致的目录开始。通过后再发布源包、更新清单和重做玩家包。

`CheckSteps.py` 只统计平路上匀速直行，支撑时段取第 4 到 13 帧，另一侧错开半个周期。鞋网格中心位移包含鞋帮形变。手部测量使用变形后的手掌、手指顶点和托盘最近表面。两者均不涵盖引擎里的转向过渡和穿插。配合 `VerifyPortraits.py` 的实机视角与 `VerifyService.py` 的读回、文件摘要、动作身份检查使用。


## 店面和山坡

街区保留旧网格的键与文件名。店门和建筑碰撞使用 `Marigold.py` 的编辑器命令，树干与新植被分块使用 `Trunks.py`。两者是从上一版一次性迁移的脚本，均在开始前保存原场景与测绘清单。当前作者项目已应用这些迁移。重新制作时要同时使用同一版的高度场、测绘清单、灯光和身份种子，避免只换一个源文件造成错位。

1. `Block.py -- <work> Bakehouse,Motors MainStreet ShopGoods` 在 Blender 里制作门框、橱窗背柜、店面细节和四辆普通车。Blender 传参时把 `--` 放在脚本路径之后。用 `Trade Redbird Orpheum PublicRealm` 制作售票台、餐馆、长椅。先处理原始柜体的倒角，再加细节，以免小零件重复倒角。
2. `GroundMosaic.py` 以游戏实际使用的 `CedarHeights.antheight` 生成 4096² 颜色、法线和表面参数。使用 `Block.py -- <work> Silviculture Hillside Canopy` 建造坡地、树干、叶片及按连通部件划分的植物组。预制图在 `<work>/block/textures/Hillside`，改变测绘输入时使用新工作目录。已有实物地貌三角形与碰撞格必须保持一致。
3. `Habitat.py` 以地形坡度、近邻凹凸和日照朝向估计水分。住宅、步道、平台和树下留空由同一套场地坐标生成。水分仅用于植被分布与地表配色，没有模拟地下水或实时水流。柏油、路沿和花坛各用自己的高度与种植区，山坡供植物生长的坐标要经过区域原点换算才能用作全图相机位置。
4. `VerifyRetail.py` 检查重复机位、地砖导出的实际密度和三张贴图的虚拟化状态。`VerifyGrove.py` 另需 `--block <work>/block` 的两份报告，用来关联受检的植被组与树干坐标。`VerifyFoliage.py` 可用 `--mode calm`、`breeze`、`static-lamps` 比较同一路线，`views` 用于拍摄。每轮使用不同输出目录。

