# Nora · 山茶花

[游戏实拍与造型对照](../../../../out/r21/checked/index.html) · [Blender 静态文件](../../../../out/r21/checked/Nora-Static.blend) · [独立 GLB](../../../../out/r21/checked/Nora-Static.glb) · [角色工作文件](../People/Nora.blend)

Nora 是 Redbird 餐馆的成年店主。R21 使用原创的深栗色半束长发、象牙色珐琅山茶花与后颈的墨绿色缎带。沿用 R20 的蓝色虹膜基调、珍珠耳坠、绣字围裙和餐馆制服。人体底模及原始资源见 [人物来源](../People/Sources.json)，材质使用项目中已有的 [面部参考](../Redbird/NoraGuide.png)。

## 查看

在餐馆过道查看 Nora，F6 切换两个时间段。对比页包含游戏实拍、固定棚灯下的静态造型、使用 31 个餐馆室内组件的 Blender 人像。第三组单独布光与对焦，用来检查模型细节。第一组才是 AntRuntime 的实际画面。

静态文件有 26 个网格、39 张内嵌贴图、710,762 个三角形。已移除骨架、托盘和动作。游戏版带托盘，共 734,230 个三角形和 48 个材质分段。它继续使用原来的角色标识、63 个关节和四段表演。工作文件和静态模型的手臂姿势不同。

## 制作

* `Visage.py` 在原有中立网格上重新分配眼眶、鼻翼、下颌和唇部体积。睫毛沿皮肤与眼球的空间交线生成。眉形、眼妆、虹膜色素与皮肤微表面分别制作。角膜高光由灯光和环境提供。
* `Silk.py` 从头皮向外分层梳理。下层承接长发轮廓，侧面发束在脑后交叠。发尾权重渐变到颈部和脊柱，前方一束沿衬裙和衣领的包络落下。透明裁切用于两层细发片，另有独立细丝。
* `Pin.py` 生成三层弯曲花瓣、金边、玉色叶片、梳齿和束发结。饰物使用头部关节。
* `Cast.py` 复用 [R20 的局部遮蔽采样与导出流程](../Briar/Contact.py)，使用新发型重新投射，覆盖 13 份 ORM 材质。
* 发片在侧后方仍能看出成束结构。当前发型绑定到既有骨架，没有逐根毛发动力学。近距离强侧光会突出这一区别。

## 眼睛和发丝着色

引擎导入的切线框架以法线贴图正 Y 为上方，glTF 图像 V 坐标向下。`EyeChartV` 为虹膜视差和角膜曲率提供纹理 V 轴，保留法线解码原来的手性。该修正对所有启用了 `IrisDepth` 的材质生效。发丝采用入射方向衰减外层高光，在内层保留染色反射。

[渲染回归](../../../../tests/Renderer/DynamicLightingProof.cpp) 使用带真实切线方向的测试平面。在顶部和底部分别照明，断言高光移到同一侧。用相反方向的光照能发现只在一个视角下不明显的轴向错误。Nora、June、Tess 也做了真实 GPU 读回。

## 复查

从项目根目录运行以下检查。比较需要保留 `out/r20/delivery` 的上一版和 `out/r21` 的导出记录。

```powershell
$env:DOTNET_ADD_GLOBAL_TOOLS_TO_PATH='0'
$env:TEMP=$env:TMP=(Resolve-Path 'out/r21/tmp').Path
python -B Samples/AlderCreek/SourceArt/Camellia/Verify.py out/r21 out/m28-m35/town/PortableStage
```

`Verify.py` 比较两次导出中每条动画通道的采样时间、插值、数据、关节顺序和逆绑定矩阵。场景、游戏程序集、运行程序和渲染配置保持不变。着色器单独核对经过测试的编译产物。R21 的游戏资源差异限定在 Nora 目录内。

重建造型时使用 `out/r21/base/SourceArt/People/Nora.blend` 的 R20 基线副本。后台 Blender 运行 `Cast.py <工作目录> 4` 生成完整版本。独立站姿使用 `Briar/PortraitStudio.py` 烘焙，`Redbird/Still.py` 导出通用 GLB，`Briar/CounterPortrait.py` 生成单独的室内参考。日常编辑可直接打开 `People/Nora.blend`。
