"""Write a local comparison from AntRuntime readbacks. No image modification or server."""
import json
from pathlib import Path
import sys

LABELS = dict(sidewalk="主街行道树",planter="餐馆花箱",entry="坡道入口",oak="老树下",
              garden="住宅花园",willow="新栽柳树",edge="公园林缘",distant="林缘远景",
              roof="屋顶远眺",back="折返主街")
MODES = dict(base="M41 静态布景",tagged="仅迁移",calm="M42 无风",wind="M42 有风",detail="无风全细节")


def generate(folder):
    doc=json.loads((folder/'comparison.json').read_bytes())
    values={}
    for mode,display in MODES.items():
        values[mode]={}
        runs=doc['runs'][mode]
        masks=doc['runs']['tagged'] if mode=='base' else runs
        for name in LABELS:
            file=folder/(mode+'-lit')/(name+'.png')
            if not file.is_file():
                raise FileNotFoundError(file)
            cost=runs['timed']['views'][name]
            mask=masks.get('foliage',{}).get('views',{}).get(name,{})
            over=masks.get('foliage-overdraw',{}).get('views',{}).get(name,{})
            values[mode][name]=dict(name=display,img=file.relative_to(folder).as_posix(),
                fields=[f"{cost['gpuMs']:.2f} ms",f"{cost['submitP95']:.2f} ms",f"{cost['worstMs']:.1f} ms",
                        f"{cost['peakDXGiMiB']:.0f} MiB",str(cost['vsmPages']),
                        f"{100*mask['visibleFraction']:.2f}%" if mask else '—',
                        f"{over['overdraw']:.2f}" if over else '—',
                        f"{runs['lit']['views'][name]['lateFrameMAE']:.3f}"])
    payload=json.dumps(dict(shots=LABELS,modes=MODES,values=values),ensure_ascii=False)
    (folder/'index.html').write_text(PAGE.replace('__DATA__',payload), encoding='utf-8')


PAGE="""<!doctype html>
<html lang="zh-CN"><meta charset="utf-8"><meta name="viewport" content="width=device-width, initial-scale=1">
<title>桤木溪 · 植被实景复核</title>
<style>
*{box-sizing:border-box}body{background:#101818;color:#e6eee8;font:15px system-ui,"Microsoft YaHei",sans-serif;margin:0}
main{max-width:1440px;margin:auto;padding:28px}header,nav,.sides{display:flex;align-items:center;gap:10px;flex-wrap:wrap}
header{justify-content:space-between}h1{font-size:25px;margin:0}header small{letter-spacing:.1em;color:#90b5af}
select,button{color:inherit;border:1px solid #394949;background:#192425;border-radius:6px;padding:7px 11px;cursor:pointer}
[aria-pressed=true],button:hover{color:#081316;background:#dbb884;border-color:transparent}
nav{margin:20px 0}.sides{justify-content:space-between;margin:12px 0}.sides label{font-weight:600}
#frame{position:relative;aspect-ratio:16 / 9;overflow:hidden;--split:50%;border-radius:6px}
img{width:100%;height:100%;position:absolute;object-fit:contain}
#left{clip-path:inset(0 calc(100% - var(--split)) 0 0)}
#bar{position:absolute;left:var(--split);height:100%;width:2px;background:#fff5da;box-shadow:0 0 3px #333}
#bar:after{position:absolute;content:"↔";background:#fff5da;color:#132426;top:50%;transform:translate(-50%,-50%);padding:6px;border-radius:50%}
#drag{position:absolute;inset:0;opacity:0;width:100%;height:100%;margin:0;cursor:ew-resize}
#frame:focus-within{outline:2px solid #dbb884}#table{overflow:auto}
table{border-collapse:collapse;width:100%;white-space:nowrap;font-variant-numeric:tabular-nums}
th,td{font-weight:400;text-align:right;padding:12px 9px;border-bottom:1px solid #354745}th:first-child,td:first-child{text-align:left}
th,p{color:#a8c3bb}p{line-height:1.7;font-size:13px;margin:11px 0}
@media(max-width:740px){main{padding:12px}nav{gap:4px}button{padding:6px 8px}h1{font-size:22px}}
</style>
<main><header><h1>桤木溪 · 植被实景复核</h1><small>ALDER CREEK　/　D3D12 · 1080p · RTX 5070</small></header>
<nav id="shots" aria-label="切换机位"></nav>
<div id="frame"><img id="right" alt=""><img id="left" alt=""><div id="bar"></div>
<input aria-label="拖动分界线比较左右原图" id="drag" type="range" min="0" max="100" value="50" step="0.2"></div>
<div class="sides"><label>左　<select id="a"></select></label><button id="swap">交换左右</button><label>右　<select id="b"></select></label></div>
<div id="table"><table><thead><tr><th>版本</th><th>GPU 均值</th><th>提交 P95</th><th>最长间隔（含切区）</th><th>显存峰值</th>
<th>阴影更新页</th><th>植被覆盖</th><th>片元 / 像素</th><th>相邻帧差</th></tr></thead><tbody></tbody></table></div>
<p>左右为同一相机、午后光照和固定步的游戏原图，拖动分界线可对照。每个机位停留 60 帧，显示最后一帧。计时另跑无截图版本，GPU 均值与提交 P95 取后 36 帧，显存、阴影页和最慢间隔包含切镜。切镜时相机瞬移并强制等到区域就绪，可能造成秒级间隔。连续移动的表现请查五次往返记录。隐藏窗口的提交间隔不能代表显示器实际刷新率。</p>
<p>覆盖率统计深度测试后的可见植被。片元计数关闭深度，保留透明度裁剪，单像素上限 255。M41 的这两项以只加植被标记的迁移版测量。无风全细节关闭细节距离剔除。相邻帧差按最后四帧 RGB 通道绝对差计算，范围 0–255，包含风动与角色活动。</p></main>
<script>
const data=__DATA__, $=s=>document.getElementById(s);
let view='planter';
for(const [k,title] of Object.entries(data.shots)){
 const b=document.createElement('button');b.textContent=title;b.dataset.key=k;
 b.onclick=()=>{view=k;show()};$('shots').append(b)
}
for(const id of ['a','b']){
 for(const [k,label] of Object.entries(data.modes))$(id).add(new Option(label,k));
 $(id).onchange=show
}
$('a').value='base';$('b').value='wind';
$('drag').oninput=e=>$('frame').style.setProperty('--split',e.target.value+'%');
$('swap').onclick=()=>{let a=$('a').value;$('a').value=$('b').value;$('b').value=a;show()};
function show(){
 for(const b of $('shots').children)b.setAttribute('aria-pressed',b.dataset.key===view);
 const rows=document.querySelector('tbody');rows.replaceChildren();
 for(const [key,img] of [['a','left'],['b','right']]){
  const item=data.values[$(key).value][view];$(img).src=item.img;$(img).alt=data.shots[view]+item.name;
  const tr=rows.insertRow();for(const v of [item.name,...item.fields])tr.insertCell().textContent=v
 }
}
show();
</script></html>"""


if __name__=='__main__':
    generate(Path(sys.argv[1]).resolve(strict=True))
