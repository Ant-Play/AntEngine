# Nora · R20

[前后对比](../../../../out/r20/checked/index.html) · [静态模型](../../../../out/r20/checked/Nora-Static.blend) · [静态 GLB](../../../../out/r20/checked/Nora-Static.glb) · [角色源文件](../People/Nora.blend)

这次的范围是 Redbird 餐馆里的成年店主 Nora。R19 的餐馆、镜头逻辑、游戏行为、台词、着色器和场景光照保持原样。角色的基底来自已有的 MakeHuman 角色，沿用 [人物来源清单](../People/Sources.json) 和 R19 的原创 [面部材质参考](../Redbird/NoraGuide.png)。

## 查看

游戏内按原来的路线进入 Redbird 餐馆，站在过道看向店主，按 F6 对比午后和蓝调。对比页提供三种视图。

* 游戏实拍使用正式便携包的 AntRuntime 和 D3D12。同一组新旧照片的相机数据、角色标识和灯光预设必须匹配。
* 静态造型使用 Blender 的固定棚灯与独立站姿模型。模型内嵌 39 张贴图，包含 25 个网格，共 604,256 个三角形。鞋底贴齐地面。静态模型不含托盘、骨架和动作。
* 餐馆棚拍使用真实的 Redbird、Dressing、FountainGoods、Harvest 中的 31 个室内组件。Cycles 单独布光和对焦，适合检查造型与材质，在游戏内不会自动得到相同的反射和景深。

## 编辑

游戏角色仍然通过 `alder-creek.people.nora.resident` 导入。保留原 63 个关节、绑定矩阵及四个片段。新版本含托盘，共 627,724 个三角形和 41 个材质分段。

1. `Cast.py` 读取 R19 的源文件，保留骨架和动作。`Features.py` 修改面部轮廓、眼睑边界、鼻唇深度与下颌，基于曲面交线建立睫毛和湿润边缘，生成单独的蓝色虹膜材质。
2. `Waves.py` 用左右不同的引导曲线梳理及肩发。发束芯层、两种裁切发片、局部发丝与发际线分别生成。方向性高光沿引擎的 `antFiberAnisotropy` 通路计算。
3. `Fitting.py` 修改制服和围裙，使用曲面投射放置翻领、门襟、胸牌、腰带、项链、耳饰和鞋面细节。
4. `Contact.py` 对 9,984 个采样顶点发出 628,992 条半球射线，使用 41 毫米的近场范围。将可见度写入面部 ORM 的 R 通道。在 glTF 中为 13 份材质显式连接遮蔽输入，导出后逐项检查。
5. `PortraitStudio.py` 在单独的场景副本里冻结造型。需要继续做绑定工作时应使用 `People/Nora.blend`。静态成品用于独立查看。
6. `CounterPortrait.py` 只在内存里搭建餐馆人像场景，不向游戏写入灯光。

本机工作目录为 `out/r20`。正式版本可直接打开角色源文件。重建需保留工作目录里的 R19 输入副本，`Cast.py` 校验源文件 SHA-256。用后台 Blender 启动，脚本参数在 `--` 之后。依次为 `Cast.py <工作目录> 4`、`PortraitStudio.py <工作目录> static-final uniform front three figure profile side rear hair bust shoes`、`Redbird/Still.py <工作目录>`。镜头为 `Angles.py` 和样例已有的 `VerifyPortraits.py`。二者使用隐藏窗口、独立存档和有限帧数。

## 验证

`Audit.py` 校验动画采样数据、贴图连接和实际游戏包的差异范围。当前工程内可以复查已发布版本。

```powershell
$env:DOTNET_ADD_GLOBAL_TOOLS_TO_PATH='0'
$env:TEMP=$env:TMP=(Resolve-Path 'out/r20/tmp').Path
python -B Samples/AlderCreek/SourceArt/Briar/Audit.py out/r20 out/m28-m35/town/PortableStage
```

发丝在近距离和轮廓处仍能看见一些成组的几何，眼球反光取决于场景中实际灯具和局部反射。当前人物没有扫描级面部表演、逐根毛发模拟或动态服装求解。这一轮只检查造型和已有姿势下的显示。
