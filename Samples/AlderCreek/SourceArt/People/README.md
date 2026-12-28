# 桤木溪镇民

角色源文件各有独立的 `Export` 集合、可编辑的服装和道具网格、变形骨架、动作曲线和打包贴图。`Reference Lighting` 单独保存，里面的灯光和摄影机不进入游戏。场景用米制，鞋底静态绑定姿势对齐原点，Blender 模型面向 `-Y`，glTF 输出面向 `+Z`。

| 角色 | 造型与道具 | `Idle` | `WalkInPlace` | 职业动作 |
| --- | --- | --- | --- | --- |
| Nora，31 岁 | 咖啡店主。深栗色半束长发、蓝眼睛、山茶花发夹和珍珠耳坠、深绿翻领制服、绣字围裙和双杯木托盘。游戏版保留 63 个关节，独立静态造型见 [R21 制作说明](../Camellia/README.md) | 2.0 s | 1.2 s | `ServeTray`，2.0 s |
| June，28 岁 | 摄影师。偏分低发髻、皮革相机背带、橄榄色短夹克、内搭和黑靴，使用带取景窗、握柄和调焦环的相机 | 2.0 s | 1.2 s | `FramePhotograph`，2.0 s |
| Tess，36 岁 | 影院经理。暖棕波浪发、珠链、酒红拼接裙、黄铜别针、耳钉和复古深色便鞋 | 2.0 s | 1.2 s | `Welcome`，2.0 s |

正式 Blender 导出桥读取 `Export` 集合的 `antMergeSkin` 和 `antId`，在内存中合并可编辑的部件，保留材质分段、UV、切线和蒙皮，运行时每人只有一个带骨骼的网格。每个顶点保留最强的四项权重并归一化。`WalkInPlace` 保留竖直步态，水平位移由游戏驱动。职业道具绑定右手，左手补齐托举或握持姿态。动作的 glTF 通道使用 `LINEAR`。`blink_l` 和 `blink_r` 单独驱动上眼睑与睫毛。`gaze_l` 和 `gaze_r` 负责眼球微动。待机和职业动作都包含眨眼，行走时保留视线变化。`VerifyPeople.py` 会读出每个控制骨的有效权重数，并检查导出动作的实际变化幅度。

`ResidentFeatures.py` 在绑定姿势下细化眼周、嘴角、眉睫和肤色，按原 UV 投射腮红与唇色。`ResidentStyle.py` 负责各人的发束、缝边和首饰。`BuildPeople.py` 在装配动作后运行这两步，手工修订现有模型时直接导出即可。皮肤用 `antDiffuseWrap` 调整明暗交界处的漫反射，服装用 `antFabricSheen` 调整掠射角光泽。两者默认关闭。

制服节点使用对应服装 UV 的 CC0 折痕、原创织纹和线性粗糙度图。皮肤用低幅切线法线、线性粗糙度和校准过的介电反射保留面部层次。发片法线沿现有发束纹理生成，透明裁切沿用原来的 MASK。新图均已打包到 `.blend`。`PeopleSurface.py` 可从 CC0 服装法线和当前角色文件重新生成这些纹理。

Nora 的 R21 造型从既有角色源文件继续制作。`BuildPeople.py` 与早期参考图记录的是原始版本。需要复现当前的模型和材质时，请使用 [Camellia](../Camellia/README.md) 的流程。

## 重新导出

从 `G:\AntEngine` 运行，在 `.blend` 中编辑完成后直接通过正式桥重新导出。下面以 Nora 为例。

```powershell
$personArt = 'G:\AntEngine\Samples\AlderCreek\SourceArt\People'
$personWork = 'G:\AntEngine\out\m28-m35\people'
$env:BLENDER_USER_RESOURCES = "$personWork\blender-user"
$env:TEMP = "$personWork\tmp"
$env:TMP = "$personWork\tmp"
foreach ($name in 'Nora', 'June', 'Tess') {
    & 'G:\Blender\blender.exe' -b "$personArt\$name.blend" --python-exit-code 1 --python "$personArt\ExportPerson.py" -- --output "$personWork\glb\$name.glb"
    if ($LASTEXITCODE -ne 0) { throw "Export failed for $name" }
}
python -B "$personArt\VerifyPeople.py" --glb "$personWork\glb" --blends $personArt --report "$personWork\characters.json"
```

从上游素材重新生成时，先将系统资产包解压到 `out\m28-m35\people\system`，再运行下方命令。`--blends` 指向独立目录可保护已经手动修改的原件。`--person Nora` 可单独生成某一位，`--no-render` 可略过参考渲染。

```powershell
& 'G:\Blender\blender.exe' -b --factory-startup -t 10 --python-exit-code 1 --python "$personArt\BuildPeople.py" -- --mpfb 'G:\AntEngine\out\m28-m35\sources\mpfb-d9648f3.zip' --system "$personWork\system" --work "$personWork\work" --blends "$personWork\rebuilt" --glb "$personWork\glb" --reference "$personWork\reference"
```

`Reference` 内的 `Portrait`、`Costume`、`Action` 和 `SideLight` 记录 M35 首次发行时的角色外观。`Portrait` 使用柔和正侧日光，`SideLight` 使用同一摄影机与曝光，改变主光方位并降低填光。GLB 静查核验分段、内嵌纹理、权重、骨骼索引、动画和原地步态。实机场景和帧耗由打包运行验收。

## 来源

人体拓扑、权重、面部和体型变形来源于 MPFB2 的 CC0 资产。服装基础裁片、皮肤、眼球主体、虹膜、眉睫及发片素材来自 MakeHuman CC0 系统资产包。角色身份、形体组合、导出权重修整、服装重塑、部分纹理与辅料、毛束、道具、打光和动画为本工程制作。来源下载、检查点及哈希见 [Sources.json](Sources.json)。[MPFB2 资产许可](https://github.com/makehumancommunity/mpfb2/blob/master/LICENSE.md) · [MakeHuman 系统资产包](https://www.makehumancommunity.org/assets/assetpacks/makehuman_system_assets.html)
