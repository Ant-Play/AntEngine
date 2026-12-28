"""Shared Cedar Heights survey for ground cover, collision and Blender placement."""
from pathlib import Path
import json,math,struct,sys
import numpy as np

SAMPLE=Path(__file__).resolve().parents[2]
sys.path.insert(0,str(SAMPLE))
from TownTerrain import HEADER,MAGIC,Terrain,HOLE

ALDERS=[(-13.05,10.60,3.50,5.34),(2.80,15.30,2.83,4.21),(12.80,16.40,3.62,5.38),
        (13.,27.10,4.02,5.55),(-.92,25.70,3.88,5.61),(-5.50,27.90,3.21,4.46),(12.40,37.10,3.25,4.64)]

ROOTS=[(-11.817,10.60,3.50,5.34)]+ALDERS[1:-1]+[(14.477,38.661,3.25,4.64)]
# x,y, crown diameter, overall height, growth habit. In the region's own survey axes.
NEW_TREES=[(-3.34,10.448,4.71,6.31,'oak'),(5.75,20.50,4.31,5.23,'oak'),
           (12.91,9.57,2.35,5.95,'pine'),(-10.644,24.82,3.33,7.16,'pine'),
           (-1.87,32.78,3.55,8.28,'pine'),(1.876,27.06,2.83,6.67,'pine'),
           (1.673,40.166,3.65,7.42,'pine'),(15.83,21.91,3.81,6.83,'oak')]


def field(name):
    data=(SAMPLE/'Content/Terrain'/(name+'.antheight')).read_bytes()
    assert data.startswith(MAGIC)
    info=HEADER.unpack_from(data,len(MAGIC))
    n=info[0]*info[1]
    start=len(MAGIC)+HEADER.size
    elevations=struct.unpack_from(f'<{n}H',data,start)
    result=Terrain(*info,elevations,data[start+2*n:])
    assert len(result.flags)==(result.width-1)*(result.height-1)
    return result


def ease(t):
    v=np.clip(t,0.,1.)
    return v*v*(3.-2.*v)


class Survey:
    def __init__(self):
        self.terrain=field('CedarHeights')
        self.foothills=field('Foothills')
        self.layout=json.loads((SAMPLE/'SourceArt/Districts/Hillside.route.json').read_bytes())
        self.route=self.layout['routeCenterline']
        self.flats=self.layout['collision']['landings']
        houses=self.layout['homes']
        self.boxes=[(q['shellMinXY'],q['shellMaxXY'])for q in houses]
        self.boxes.extend((a['minXY'],a['maxXY'])for q in houses for a in q['porches'])
        self.elev=np.asarray(self.terrain.samples,dtype=np.float32).reshape((self.terrain.height,self.terrain.width))
        self.elev=self.elev*self.terrain.scale+self.terrain.z

    def surface(self,x,y):
        # Blender X and Y map to the second and first gameplay axis respectively.
        z=self.terrain.ground_at(y,x)
        if z is None:raise ValueError(('terrain hole or bounds',x,y))
        return z

    def sample(self,x,y):
        g=self.terrain
        u=np.clip((y-g.x)/g.dx,0,g.width-1)
        v=np.clip((x-g.y)/g.dy,0,g.height-1)
        col=np.minimum(u.astype(np.int32),g.width-2);row=np.minimum(v.astype(np.int32),g.height-2)
        fu=u-col;fv=v-row
        a,b,c,d=(self.elev[row+j,col+i]for i,j in ((0,0),(1,0),(0,1),(1,1)))
        # Same diagonal as the walkable triangles. The edge ring is fitted
        # against the persistent heightfield by the caller.
        bits=np.frombuffer(g.flags,np.uint8).reshape((g.height-1,g.width-1))[row,col]
        if np.any(bits&HOLE):raise ValueError('Do not scatter across unmeasured holes')
        alternate=np.where(fu+fv<=1,a+(b-a)*fu+(c-a)*fv,d+(c-d)*(1-fu)+(b-d)*(1-fv))
        default=np.where(fv<=fu,a+(b-a)*fu+(d-b)*fv,a+(d-c)*fu+(c-a)*fv)
        return np.where((bits&1)!=0,alternate,default)

    def cover(self,x,y):
        # Compute the slope, local concavity and a proxy for water retention.
        # Moisture collects in hollows. South-facing exposed ridges dry faster.
        z=self.sample(x,y)
        dx=self.sample(x+.41,y)-self.sample(x-.41,y)
        dy=self.sample(x,y+.41)-self.sample(x,y-.41)
        slope=np.hypot(dx,dy)/.82
        hollow=sum(self.sample(x+i,y+j) for i,j in [(1.28,0),(-1.28,0),(0,1.28),(0,-1.28)])*.25-z
        variation=.16*np.sin(.67*x+.29*y)+.126*np.sin(.41*y-.21*x)+.095*np.cos(2.7*x-.98*y)
        moisture=ease(.57+.93*hollow-.418*slope-.13*dy+variation-.043*z)
        distance=50.
        for a,b in zip(self.route,self.route[1:]):
            vx,vy=b[0]-a[0],b[1]-a[1]
            t=np.clip(((x-a[0])*vx+(y-a[1])*vy)/(vx*vx+vy*vy),0.,1.)
            distance=np.minimum(distance,np.hypot(x-a[0]-vx*t,y-a[1]-vy*t))
        def box_distance(lo,hi):
            return np.hypot(np.maximum(0,np.maximum(lo[0]-x,x-hi[0])),np.maximum(0,np.maximum(lo[1]-y,y-hi[1])))
        setback=distance-.5*self.layout['collision']['rampWidth']
        for pad in self.flats:
            setback=np.minimum(setback,box_distance(pad['minXY'],pad['maxXY']))
        buildings=50.
        for lo,hi in self.boxes:buildings=np.minimum(buildings,box_distance(lo,hi))
        clearance=np.minimum(setback,buildings)
        maintain=ease(1.0-np.maximum(0,clearance-.22)/1.32)
        return z,slope,moisture,clearance,maintain


if __name__=='__main__':
    survey=Survey()
    g=survey.terrain
    trees=ROOTS+NEW_TREES
    x,y=(np.array([t[a] for t in trees])for a in (0,1))
    z,slope,wet,gap,mow=survey.cover(x,y)
    assert max(abs(z[i]-survey.surface(f[0],f[1]))for i,f in enumerate(trees))<1e-5
    print('Tree beds',[[i,round(float(z[i]),2),round(float(gap[i]),2)]for i in range(len(x))])

