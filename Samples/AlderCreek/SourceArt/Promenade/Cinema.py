"""Hand-set lobby programmes, scalloped poster cases and brass ornamental work."""
from math import cos, sin, pi, tau

def star(p, k, x, y, z, r, side=-1):
    ring = []
    for i in range(16):
        a=i*tau/16
        radius=r*(1 if i%4==0 else .73 if i%2==0 else .309)
        ring.append((x+radius*cos(a),y,z+radius*sin(a)))
    for i in range(len(ring)):
        p.panel([(x,y+side*r*.236,z),ring[i],ring[(i+1)%16]],k.brass if i%2 else k.ivory)

def poster(p,k,i,x,y,z,w,h):
    p.box((x,y+.016,z),(w+.077,.032,h+.077),k.dark)
    k.sign(p,(i*1024,0,1024,1344),x,y-.0015,z,w,h)
    k.trim(p,x,y-.007,z,w+.018,h+.018,.021,k.brass,.011)
    k.trim(p,x,y-.003,z,w+.055,h+.055,.029,k.brass,.003)
    for s in (-1,1):
        for t in (-1,1):
            k.button(p,x+s*(w*.5+.017),y-.012,z+t*(h*.5+.017),.009)
        a=x+s*(w*.5-.104)
        p.sweep([(a,y+.013,z+h*.5+.026),(a,y-.069,z+h*.5+.078)],.008,k.brass,9)
    p.roll((x,y-.07,z+h*.5+.083),(1,0,0),[(-w*.422,.025),(-w*.412,.039),(w*.412,.039),(w*.422,.025)],k.dark,20,True)
    p.roll((x,y-.068,z+h*.5+.053),(1,0,0),[(-w*.356,.015),(w*.356,.015)],k.lit,14,True)

def build(k):
    k.printed('orpheum')
    p=k.panel('Movie house')
    for i,s in enumerate((-1,1)):
        x=s*4.23
        poster(p,k,i,x,7.832,1.984,1.074,1.374)
        # Art-deco fluted base below each case, connected to the back wall.
        k.sill(p,x,7.782,1.126,1.342,.196,.05,k.dark)
        k.sill(p,x,7.761,1.157,1.286,.171,.019,k.brass)
        for dx in (-.527,.527):
            p.box((x+dx,7.791,.65),(.032,.063,.907),k.brass)
        for h in [.169,.933]:
            p.box((x,7.798,h),(1.011,.036,.028),k.brass)
        for a in range(15):
            p.box((x,7.78,.297+.037*a),(.932,.038,.019),k.dark)
        # Side-wall programme and a border of brass studs. Sign faces into the lobby.
        a=-s*5.412
        c=2.914
        z=2.065
        w=1.088
        h=1.327
        p.box((a-s*.016,c,z),(.022,w+.041,h+.042),k.dark)
        loc=lambda u,v:(a,c+s*u,z+v)
        # In a +X-facing wall a viewer's right is +Y.
        k.quad(p,((1-i)*1024,0,1024,1344),[loc(-w/2,-h/2),loc(w/2,-h/2),loc(w/2,h/2),loc(-w/2,h/2)])
        for e in (-1,1):
            p.sweep([loc(e*.55,-.666),loc(e*.55,.666)],.009,k.brass,10)
            p.sweep([loc(-.55,e*.669),loc(.55,e*.669)],.009,k.brass,10)
        # The ticket island is an existing solid volume. Stay inside its envelope.
        a=-s*.93
        center=1.784
        z=1.762
        p.box((a,center,z),(.051,.993,.707),k.green)
        def loc(u,v):return (a+s*.027,center+s*u,z+v)
        k.quad(p,(i*1024,1344,1024,704),[loc(-.464,-.314),loc(.464,-.314),loc(.464,.314),loc(-.464,.314)])
        for t in (-1,1):
            p.sweep([loc(t*.476,-.325),loc(t*.476,.325)],.009,k.brass,8)
            p.sweep([loc(-.47,t*.325),loc(.47,t*.325)],.009,k.brass,8)
            p.sweep([loc(t*.423,.33),loc(t*.423,.684)],.008,k.brass,9)
        # Recessed ceiling coffers straddle the circulation aisles.
        for y in (1.31,3.93,6.46):
            for radius,mat,offset in ((.695,k.brass,0),(.642,k.green,.009),(.593,k.brass,.004)):
                ring=[(s*3.04+radius*cos(tau*j/48),y+radius*sin(tau*j/48),3.448-offset) for j in range(48)]
                p.sweep(ring+ring[:1],.011,mat,8)
            for n in range(12):
                a0=tau*n/12
                center=(s*3.04+cos(a0)*.64,y+sin(a0)*.64,3.417)
                p.turned(center,[(.011,0),(.024,.006),(.026,.011),(.024,.021)],k.lit,12)
        for x in (s*1.35,s*4.76):
            p.box((x,3.834,3.448),(.082,7.347,.039),k.dark)
            p.box((x,3.834,3.425),(.019,7.347,.01),k.brass)
    k.finish('orpheum.lobby',p)

    p=k.panel('Under the canopy')
    for i,x in enumerate((-3.84,3.84)):
        poster(p,k,i,x,-.217,1.661,.901,1.037)
        for side in (-1,1):
            for n in range(12):
                z=1.103+n*.128
                a=x+side*.512
                p.roll((a,-.18,z),(0,-1,0),[(0,.028),(.018,.034),(.03,.03)],k.brass,15,True)
                p.roll((a,-.208,z),(0,-1,0),[(0,.022),(.015,.022),(.024,.016),(.029,.006)],k.lit,15,True)
        k.trim(p,x,-.212,1.827,1.084,1.586,.037,k.brass,.0105)
        star(p,k,x,-.211,2.516,.055)
    k.finish('orpheum.cases',p)

    p=k.panel('Marquee trim')
    for side in (-1,1):
        # Dimensional starbursts on the blank ends of the opal readerboard.
        x=side*2.862
        for rad,y,mat in ((.35,-3.358,k.brass),(.307,-3.365,k.green)):
            p.roll((x,y,3.879),(0,-1,0),[(-.031,rad),(-.003,rad),(.005,rad-.009)],mat,40,True)
        star(p,k,x,-3.377,3.879,.251)
        for dx in [-.841,-.712,.712,.841]:
            for j in (-1,0,1):
                p.box((x+dx,-3.35,3.884+j*.117),(.116,.021,.031),k.brass)
    for h in (3.477,3.816,4.198):
        p.box((0,-3.343,h),(4.087,.018,.009),k.dark)
    k.finish('orpheum.marquee',p)
