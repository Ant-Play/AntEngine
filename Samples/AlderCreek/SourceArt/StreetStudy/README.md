# 桤木溪街区的美术源与光照参考

> 历史开发记录。当前操作请看[桤木溪教程](../../README.md)。

## 取材和比例

- [Sonora 华盛顿街的实景](https://commons.wikimedia.org/wiki/File:Sonora.JPG) 用于核对二层砖砌街楼、遮阳篷阴影和街树的比例。
- [西雅图餐馆柜台的实景](https://commons.wikimedia.org/wiki/File:Diner_Lunch_Counter.jpg) 用于核对座椅、奶白台面、镀铬收边、餐具与咖啡器具。两张照片仅用于观察。
- [Sources.json](Sources.json) 列出 23 组素材和 100 个文件的作者、下载地址、长度和 SHA-256，按 [Poly Haven CC0](https://polyhaven.com/license) 使用。包括扫描表面、食物、消防栓、盆栽、灌木和树枝。可见字样、包装和价签由 [Press.py](Press.py) 用项目自带字体排版。
- 环境天空另有[来源记录](../Environment/Sources.json)。街道和室内反射从运行中的 AntRuntime 拍摄，保留原天空的 8 级 mip。

## 研究范围

- `MainStreet` 调整橱窗纵深、车漆、磨损和价牌。`Dressing Redbird` 重排餐具、收边和吧台。
- `PublicRealm Hillside Harvest StreetNeighbours Printworks Orpheum` 处理坡地、林冠、街具和其余店面。
- `Macadam ChipSeal RoadMend Terrazzo BroomFinish SierraFired` 保留高密度地面几何，叠加真实尺度的颜色、法线和粗糙度。

## 同机位参考

[Cameras.json](Cameras.json) 存储 Blender 米制坐标和垂直视场角。实机使用 [CaptureStreet.py](../../CaptureStreet.py)，逐个机位停留，读取 1920 × 1080 帧缓冲。离线脚本读取实际场景层级、流送原点和灯位，共 656 个静态摆放和 56 盏灯。两条路径使用独立输出目录，建议顺序运行。

Cycles 参考采用 1280 × 720、36 采样、AgX 和降噪。静态参照图省去实时人物，灯光功率、锥角过渡、曝光、透明材质和天空贡献按近似值设置。用于比较形体、尺度、明暗和遮挡。它不能作为 D3D12 的逐像素真值或性能基准。
