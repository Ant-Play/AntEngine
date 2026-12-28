# 桤木溪 R23 · 林缘与主街

[同机位对照](../../../../out/r23/checked/index.html) · [场景实测](../../../../out/r23/checked/PortableStage.json) · [帧时间原始汇总](../../../../out/r23/checked/profiles.json)

## 场景改动

- 主街和山坡的云杉保留原树位和枝条骨架。Boughs.py 用项目中已有的松枝色彩、透明度、法线和表面参数图组合出不同方向的侧芽。Rebuild.py 沿近处主枝中轴补了 6,882 个有独立朝向的侧枝片。远处继续使用原来的面片数量。树干复用扫描树皮。松枝和树皮来源见 [StreetStudy 清单](../StreetStudy/Sources.json) 中的 pine_tree_01 与 bark_platanus。
- 街边桤木按枝脉和叶形生成覆盖图，切线空间法线表现叶片扭转。实机仍用双面透明裁切材质。非常近或侧着观察时仍能看见片状结构。
- 山脚地面从一张覆盖整片山谷的颜色图改为 10.83 米周期的虚拟纹理。它混合了 Hillside 里的土壤、枯枝和草甸材质。三张图分别存储颜色、法线和表面参数。现有地形三角划分和高度采样不变。远景仍可能出现重复纹理。
- 改动的原始文件为 [MainStreet](../Districts/MainStreet.blend)、[Hillside](../Districts/Hillside.blend) 和 [PublicRealm](../Districts/PublicRealm.blend)。人物、车辆造型和玩法数据没有重做。

## 渲染改动

叶片沿用 MASK 与 DiffuseWrap 标记。直接光、环境和 GI 都按相同的比例分配反射与透射。反面探针光照读取同一探针的相反方向，共用遮挡和插值权重。太阳阴影的偏移始终朝向光源，以减少越过叶片平面时的变化。

GI 光线先按每批 32 盏灯筛选影响范围，再按原顺序计算可见性。GPU 对照测试让第 9、32、33、65 盏灯分别占用四个贡献组，对比优化路径和逐灯路径的一次与二次反弹。计算动态几何包围盒时，渲染线程与后台线程共同分批领取相邻子树，尾部缩小批量。设置进程变量 ANT_GI_VALIDATE_REFIT=1 时会额外生成串行结果并逐字节比较包围盒与向量，仅用于检查。

虚拟阴影接收范围按八个顶点的平面距离判定。全在内部的盒子直接使用八个顶点，全在同一个平面之外的盒子被排除。部分相交继续做双向裁剪，覆盖视锥被大盒子包住以及两端都在外面的穿越边。

## 本机复查

从工程目录执行。每轮实机检查使用单独的存档、设置和日志目录。渲染和地形测试均隐藏窗口，后者用空渲染后端检查碰撞及流送。Sweep.py 使用的 Python 需要 NumPy。

~~~powershell
$env:DOTNET_ADD_GLOBAL_TOOLS_TO_PATH='0'
$env:PYTHONDONTWRITEBYTECODE='1'
$base=(Get-Location).Path
$work=Join-Path $base ('out/valley-check-' + [guid]::NewGuid().ToString('N'))
$null=New-Item -ItemType Directory -Path $work
$env:TEMP=$env:TMP=$env:TMPDIR=$work
$stage=Join-Path $base 'out/m28-m35/town/PortableStage'
$scripts=Join-Path $base 'Samples/AlderCreek/SourceArt/Watershed'
python -B "$scripts/Verify.py" --stage $stage --report "$work/materials.json"
python -B "$scripts/Profile.py" --stage $stage --work "$work/profile"
& 'G:/Blender/5.3/python/bin/python.exe' -B "$scripts/Sweep.py" --stage $stage --work "$work/sweep"
python -B Samples/AlderCreek/VerifyTerrain.py --stage $stage --work "$work/terrain"
~~~

Profile.py 读取隐藏窗口的 CPU 时间线。即使 DXGI 没有接受一次显示请求，也能测量两次 Present 返回之间的提交间隔。这不能代替前台实显帧率。Sweep.py 每个机位取 16 张静止帧和 25 张横移帧，共用首尾衔接帧。叶片在风中会动，横移也产生视差，故逐像素变化只作诊断。

## 从原版复建

常规编辑直接使用三个已更新的 Blender 文件。复做这次生成步骤需要上一版的输入，不要在加工后的枝条上再次添加侧枝。本机输入副本位于 G 盘工程下的 out/r23/input，原始松枝与树皮图在 out/silver/maps。另建工作目录，把三个原版 .blend 放入其 input 子目录，使用已有项目的环境隔离和隐藏进程工具执行下面的参数。成品写入工作目录的 Project/SourceArt/Districts，材质图写入 maps。之后通过 PrepareArt 的 Export 集合和现有身份表导入。

~~~text
blender --background --factory-startup --disable-autoexec --python-exit-code 27 --python Samples/AlderCreek/SourceArt/Watershed/Rebuild.py -- <工作目录> <原始贴图目录> MainStreet Hillside PublicRealm
~~~
