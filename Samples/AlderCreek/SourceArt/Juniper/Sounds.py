"""Procedural mono Foley. Emit self-contained 22.05 kHz PCM cues on the project drive."""
from pathlib import Path
import numpy as np
import json,wave,sys

ROOT=Path(__file__).resolve().parents[2]
RATE=22050
CUES=[
    ('SwingDoor','Hinge','',.093,6),
    ('CoffeeOrdered','Receipt','Nora 接了单，去靠窗的中间卡座等她吧。',.24,5),
    ('CoffeePoured','Pour','',.281,4),
    ('BoothSeated','Vinyl','坐下了。看向桌边按 {interact} 交互，移动可起身。',.25,4),
    ('BoothLeft','Vinyl','',.153,4),
    ('YieldingAisle','Steps','请给端盘子的 Nora 留点过路空间。',.218,3),
    ('CoffeePending','Receipt','咖啡正在准备，稍等一下。',.107,3),
    ('TrayServed','Porcelain','咖啡到了。看向 Nora 或在卡座按 {interact} 取用。',.368,7),
    ('CoffeeCollected','Sip','咖啡已取用。进度已保存。',.338,4),
    ('TrayRemoved','Porcelain','',.16,4),
    ('FrameRequested','FocusRing','June 正在取景，稍等一会儿。',.322,5),
    ('PhotoShutter','Shutter','快门响了。照片取自你看到的小镇画面。',.412,7),
    ('TicketIssued','Ticket','已领到票。去大堂后方的机械剧场放映《桤木溪夜车》。',.34,4),
    ('TicketHeld','Ticket','票还在手里，去大堂后方使用。',.189,4),
    ('AdmissionRequired','Ticket','先向大厅的 Tess 领一张票。',.166,4),
    ('ShowStarted','Motor','《桤木溪夜车》开演。',.217,6),
    ('TrainWhistle','Whistle','',.256,9),
    ('ShowCompleted','Brake','放映结束。可以回到售票亭再次领票。',.259,7)
]


def render(name):
    rng=np.random.default_rng(413+sum((i+3)*ord(x)for i,x in enumerate(name)))
    length={'Motor':11.934,'Whistle':2.4,'Porcelain':1.077,'Sip':1.417,'Pour':1.281}.get(name,.742)
    y=np.zeros(round(length*RATE))
    def hit(a,d,freq,strength,fall=6,pitch=0,broad=0):
        start=round(a*RATE);end=min(len(y),round((a+d)*RATE))
        if end<=start:return
        t=np.arange(end-start)/RATE
        q=t/d
        envelope=(1-np.exp(-t*1400))*np.exp(-q*fall)*np.minimum((1-q)*30,1)
        phase=2*np.pi*freq*(t+.5*pitch*q*t)
        if freq:signal=np.sin(phase)
        else:
            noise=rng.standard_normal(len(q))
            noise=np.convolve(noise,np.ones(max(1,broad))/np.sqrt(max(1,broad)),mode='same')
            signal=noise
        y[start:end]+=strength*signal*envelope
    def wood(a,power):
        hit(a,.122,0,power*.43,7,0,9)
        for f in (95,166,289,601):hit(a,.135,f,power*rng.uniform(.22,.6),7,-.29)
    if name=='Porcelain':
        for t,s in ((.02,1),(.063,.59),(.147,.54),(.221,.25)):
            wood(t,s*.31)
            for f in (1271,1432,2877,3460,4543):hit(t,.72,f*rng.uniform(.994,1.009),s*rng.uniform(.10,.3),6)
    elif name in ('FocusRing','Ticket','Receipt'):
        n={'FocusRing':17,'Receipt':9,'Ticket':4}[name]
        for k in range(n):
            a=.014+k*(.417/n)
            hit(a,.061,0,.26,5,0,3)
            hit(a+.008,.072,714+52*k,.141,6,-.45)
        hit(.053,.451,0,.103,2,0,8)
    elif name in ('Vinyl','Steps','Hinge','Brake','Shutter'):
        dt={'Vinyl':.23,'Hinge':.481,'Brake':.163,'Steps':.312,'Shutter':.126}[name]
        for i in range(2):
            t=.031+i*dt;wood(t,.879)
            if name=='Shutter':
                hit(t,.061,0,.565,7)
                hit(t+.018,.044,1242,.431,4,-.683)
                hit(t+.022,.068,0,.29,5,0,2)
            elif name!='Steps':
                hit(t+.01,.238,176+i*38,.491,4,.183)
                hit(t,.28,0,.235,3,0,27)
        if name=='Hinge':
            hit(.07,.406,511,.168,2,-.416)
            hit(.155,.296,1032,.112,1.7,-.237)
    elif name in ('Pour','Sip'):
        for k in range(194):
            a=rng.uniform(.064,length*.78)
            f=rng.uniform(624,3217)
            hit(a,rng.uniform(.025,.084),f,.028,4,1.4)
            hit(a,.086,0,.037,4,0,6)
        if name=='Sip':
            hit(.104,.916,0,.041,1,0,28)
            wood(1.021,.168);hit(1.04,.32,1934,.056)
    elif name=='Motor':
        for k in range(127):
            a=.018+k*.092
            hit(a,.06,0,.06,4,0,4)
            hit(a,.082,176 if k%3 else 211,.087,7,-.09)
            if k%4==0:wood(a,.064)
        hit(0,length,61,.021,.22)
    elif name=='Whistle':
        for t in (.04,.612):
            d=.391 if t<.6 else 1.327
            for f in (304.4,384.,462.5,613.5):
                hit(t,d,f,.101,1.38,-.051)
                hit(t+.12,d+.24,f*2,.027,2,-.051)
        hit(.063,1.594,0,.058,1.97,0,5)
    else:raise ValueError(name)
    edge=min(len(y)//2,round(.024*RATE))
    y[:edge]*=np.linspace(0,1,edge);y[-edge:]*=np.linspace(1,0,edge)
    assert np.isfinite(y).all() and max(abs(y))>.01
    return np.rint(y*(24615/max(abs(y)))).astype('<i2')


if __name__=='__main__':
    folder=Path(sys.argv[1]);folder.mkdir(exist_ok=True,parents=True)
    for sound in sorted({row[1]for row in CUES}):
        with wave.open(str(folder/(sound+'.wav')),'wb')as out:
            out.setparams((1,2,RATE,0,'NONE','not compressed'))
            out.writeframes(render(sound).tobytes())
        print(sound,flush=True)

