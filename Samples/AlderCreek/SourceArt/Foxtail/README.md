# 桤木溪 · Foxtail 制作说明

> 历史开发记录。当前操作请看[桤木溪教程](../../README.md)。

## 需要保留的约定

* 场景为米制，Blender 里 Z 向上。导出时沿街方向由 Blender 的 X 对应到 Ant 的 Y。车的局部 X 朝向车头。原有车体、玻璃、座椅和轮组在导入表里的键保持不变。
* `Buildings.py` 按独立连通体去掉旧填充。更新墙体后也要检查内侧、侧窗、屋顶和雨篷。车身和门窗边缘不要用两张共面面片模拟。
* `Finish.py` 以线性反射率混合涂层，再生成颜色、法线、遮蔽、粗糙度和金属度。贴图遮罩应贴合雨水、车流和摩擦位置。与底材有高度差的固定件仍用几何。
* `TreesAndFields.py` 的草簇、针叶和桤木枝条使用真实摆放。枝条在 Blender 的 UV 里从 V=0 生长到 V=1。glTF 导出会翻转 V 方向。只有带裁切和漫反射包裹的非蒙皮网格响应风场。半透明玻璃、实心树干和角色头发保持独立。
* `Residents.py` 以绑定姿势作眼眶测量，叠加眼睑、发丝和布料，再给现有骨骼动作加视线和头部节奏。导出后运行 [VerifyPeople.py](../People/VerifyPeople.py) 检查每位镇民只含一个角色网格、一个蒙皮、57 个关节和三段动作。
* 反射捕获要在天空和两套光照确定后运行。按 [CaptureBlock.py](../Environment/CaptureBlock.py) 的参数指定新的工作目录，再以同一个工作目录运行 [BakeBlock.py](../Environment/BakeBlock.py)。检查所有 36 张捕获和 8 级输出后再替换 `Content/Environment/ValleySky.anttex`。镜头处理、近场反弹、风动、车辆和已有局部反射在捕获中排除，以免重复计入。
