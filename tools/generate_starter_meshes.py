"""Build the native starter geometry, materials and skin. Metres, +Z up, +X forward."""
from math import sin, cos, sqrt, pi, radians
from pathlib import Path
import argparse
import json
import struct
import uuid

PALETTE = {
    "Porcelain": ((.81,.865,.91),.44,.10),
    "Paving": ((.41,.52,.655),.81,0),
    "Slate": ((.062,.10,.17),.60,.22),
    "Ink": ((.014,.023,.044),.42,.42),
    "Lagoon": ((.012,.34,.39),.37,.26),
    "Orange": ((1,.215,.035),.38,.08),
    "Gold": ((.995,.57,.06),.4,.13),
    "Steel": ((.25,.32,.38),.30,.75),
    "Visor": ((.008,.043,.074),.16,.62),
    "Pulse": ((.031,.70,.92),.20,.33),
    "Snow": ((.81,.824,.83),.30,.47),
    "Graphite": ((.034,.045,.06),.48,.53),
    "Rubber": ((.021,.029,.038),.73,.04),
    "Nickel": ((.46,.51,.55),.24,.91),
    "Beacon": ((1,.44,.043),.32,.02),
    "Safety": ((.95,.195,.028),.85,.30),
    "Asphalt": ((.125,.145,.167),.93,.07),
    "Concrete": ((.63,.655,.68),1,.07),
    "Casing": ((.76,.792,.809),.82,.58),
    "Bronze": ((.75,.29,.086),.83,.84),
    "Ridge": ((.13,.166,.178),1,.052),
}


def add(a,b): return tuple(x+y for x,y in zip(a,b))
def sub(a,b): return tuple(x-y for x,y in zip(a,b))
def mul(a,k): return tuple(x*k for x in a)
def dot(a,b): return sum(x*y for x,y in zip(a,b))
def unit(a): return mul(a,1/sqrt(dot(a,a)))
def cross(a,b): return (a[1]*b[2]-a[2]*b[1],a[2]*b[0]-a[0]*b[2],a[0]*b[1]-a[1]*b[0])
def axis(i): return tuple(1 if k==i else 0 for k in range(3))


def material_ref(name):
    key = 'antengine:starter:'+name+'.antmat'
    return dict(Id=str(uuid.uuid5(uuid.NAMESPACE_URL,key)),Path='asset://Game/Starter/'+name+'.antmat',Type='Material')


def store(root, name, kind, data, materials=()):
    suffix = ".antmesh" if kind=="StaticMesh" else ".antmat"
    ident = uuid.uuid5(uuid.NAMESPACE_URL, "antengine:starter:"+name+suffix)
    if data is not None:
        (root/(name+suffix)).write_bytes(data)
    (root/(name+".antmeta")).write_text(json.dumps(dict(FileVersion=1,Id=str(ident),Type=kind,Dependencies=[material_ref(s)for s in materials if s]))+"\n",
                                       encoding="utf-8",newline="\n")


class Mesh:
    def __init__(self):
        self.vertices=[]
        self.groups={}
        self.bones=[]
        self.animations=[]
        self.uv=None

    def joint(self,name,parent,pos):
        self.bones.append((name,parent,pos))
        return len(self.bones)-1

    def grid(self,surface,u,v,mat,joint):
        start=len(self.vertices)
        for j in range(v+1):
            for i in range(u+1):
                pos,n,t = surface(i/u,j/v)
                t=unit(sub(t,mul(n,dot(n,t))))
                self.vertices.append((pos,self.uv(pos) if self.uv else (i/u,j/v),n,t,joint))
        indices=self.groups.setdefault(mat,[])
        for j in range(v):
            for i in range(u):
                a=start+j*(u+1)+i
                for tri in ((a,a+1,a+u+2),(a,a+u+2,a+u+1)):
                    x,y,z=[self.vertices[k][0] for k in tri]
                    normal=cross(sub(y,x),sub(z,x))
                    if dot(normal,normal)>1e-20:
                        indices.extend(tri if dot(normal,self.vertices[tri[0]][2])>0 else tri[::-1])

    def box(self,center,size,radius=0.,mat='',joint=0,tile=0.):
        half=mul(size,.5)
        r=min(radius,.94*min(half))
        for side in (-1,1):
            for k in range(3):
                a,b=(k+1)%3,(k+2)%3
                def offset(i,t):
                    if r==0: return (2*t-1)*half[i]
                    return (-half[i],-half[i]+r,half[i]-r,half[i])[round(t*3)]
                def face(u,v):
                    p=add(add(mul(axis(a),offset(a,u)),mul(axis(b),offset(b,v))),mul(axis(k),side*half[k]))
                    foot=tuple(max(-h+r,min(h-r,q))for q,h in zip(p,half))
                    n=unit(sub(p,foot)) if r else mul(axis(k),side)
                    return add(center,add(foot,mul(n,r))),n,axis(a)
                if tile:
                    self.uv=lambda p:(p[a]/tile+.5,p[b]*side/tile+.5)
                self.grid(face,3 if r else 1,3 if r else 1,mat,joint)
                self.uv=None

    def oval(self,center,size,mat='',joint=0,sides=12,bands=8):
        def surface(u,v):
            a,b=2*pi*u,pi*(v-.5)
            d=cos(a)*cos(b),sin(a)*cos(b),sin(b)
            p=tuple(r*x*.5 for r,x in zip(size,d))
            n=unit(tuple(x/r for r,x in zip(size,d)))
            return add(center,p),n,(-sin(a),cos(a),0)
        self.grid(surface,sides,bands,mat,joint)

    def cylinder(self,sides=32):
        def side(u,v):
            a=2*pi*u
            return (.5*cos(a),.5*sin(a),v-.5),(cos(a),sin(a),0),(-sin(a),cos(a),0)
        self.grid(side,sides,1,'',0)
        for sign in (-1,1):
            def cap(u,v):
                a=2*pi*u
                return (.5*v*cos(a),.5*v*sin(a),.5*sign),(0,0,sign),(1,0,0)
            self.grid(cap,sides,1,'',0)

    def save(self,root,name):
        with (root/(name+'.antmesh')).open('wb') as out:
            def emit(fmt,*fields): out.write(struct.pack('<'+fmt,*fields))
            def string(text):
                buf=text.encode('utf8')
                emit('I',len(buf));out.write(buf)
            out.write(b'ANTMESH 5\n' if self.bones else b'ANTMESH 4\n')
            emit('III',len(self.vertices),sum(map(len,self.groups.values())),len(self.groups))
            for p,uv,n,t,_ in self.vertices:emit('12d',*p,*uv,*n,*t,1)
            for indices in self.groups.values():emit(str(len(indices))+'I',*indices)
            offset=0
            for mat,indices in self.groups.items():
                emit('II',offset,len(indices))
                string('AssetRef(Id={Id}, Path={Path}, Type=Material)'.format(**material_ref(mat)) if mat else '')
                offset+=len(indices)
            if self.bones:
                for *_,bone in self.vertices:emit('4H4f',bone,0,0,0,1,0,0,0)
                emit('II',len(self.bones),len(self.animations))
                for label,parent,anchor in self.bones:
                    string(label)
                    local=sub(anchor,self.bones[parent][2]) if parent>=0 else anchor
                    emit('i26d',parent,*local,0,0,0,1,1,1,1,1,0,0,0,0,1,0,0,0,0,1,0,*mul(anchor,-1),1)
                for clip,duration,tracks in self.animations:
                    string(clip)
                    emit('dI',duration,len(tracks))
                    for (bone,path),keys in tracks.items():
                        emit('IIII',bone,path,0,len(keys))
                        for i,key in enumerate(keys):
                            emit('5d',duration*(i/(len(keys)-1)),*key)
        store(root,name,'StaticMesh',None,self.groups)
        if name in ('Deck','Viaduct','Crag'):
            path=root/(name+'.antmeta')
            doc=json.loads(path.read_text())
            doc['Tags']={'VirtualGeometry':'true'}
            path.write_text(json.dumps(doc)+'\n',encoding='utf8',newline='\n')


def courier():
    """Kestrel. Articulated field suit, contoured ceramic shells and independent hard joints."""
    from math import acos, atan2, degrees, hypot
    m=Mesh()
    b,o=m.box,m.oval
    pelvis=m.joint('Hips',-1,(0,0,.94))
    spine=m.joint('Spine',pelvis,(0,0,1.024))
    chest=m.joint('Chest',spine,(0,0,1.233))
    head=m.joint('Head',chest,(.01,0,1.578))

    def armour(joint,mat,sections,power=.83,sides=20,span=(0,360)):
        shell(m,sections,mat,joint,power,sides,span)

    def rim(joint,z,x,y,rx,ry,h,mat):
        armour(joint,mat,[(z-h/2,x,y,rx*.96,ry*.96),(z-h*.27,x,y,rx,ry),
                          (z+h*.27,x,y,rx,ry),(z+h/2,x,y,rx*.96,ry*.96)])

    # Flexible waist, articulated abdominal bands, pressure yoke and cuirass.
    armour(pelvis,'Graphite',[(.843,0,0,.076,.083),(.887,-.012,0,.105,.145),
        (.951,-.009,0,.119,.169),(1.025,0,0,.106,.142),(1.064,0,0,.083,.13)])
    armour(spine,'Rubber',[(.993,0,0,.083,.118),(1.051,0,0,.094,.132),
        (1.113,0,0,.094,.129),(1.221,0,0,.115,.157),(1.276,0,0,.107,.18)])
    for i in range(4):
        rim(spine,1.075+i*.038,-.003,0,.108+i*.004,.142+i*.004,.031,'Graphite' if i%2 else 'Slate')
    rim(pelvis,1.013,0,0,.124,.168,.055,'Rubber')
    rim(pelvis,1.034,0,0,.128,.168,.009,'Bronze')
    for s in (-1,1):
        o((-.039,s*.084,.921),(.213,.155,.184),'Graphite',pelvis,16,10)
        b((-.099,.10*s,.999),(.066,.083,.075),.011,'Nickel',pelvis)
        b((-.136,.10*s,.998),(.013,.052,.04),.006,'Ink',pelvis)
        b((.099,.092*s,.977),(.069,.058,.111),.012,'Rubber',pelvis)
        b((-.072,.154*s,.972),(.091,.066,.115),.016,'Steel',pelvis)
        b((-.078,.185*s,.99),(.068,.025,.045),.006,'Bronze',pelvis)
    b((-.134,0,1.02),(.032,.117,.059),.012,'Snow',pelvis)
    b((-.152,0,1.022),(.009,.072,.016),.002,'Beacon',pelvis)
    armour(chest,'Graphite',[(1.165,0,0,.091,.135),(1.247,0,0,.121,.164),
        (1.339,.006,0,.134,.191),(1.415,.014,0,.141,.201),
        (1.476,0,0,.123,.182),(1.52,0,0,.079,.104)])
    armour(chest,'Snow',[(1.257,.014,0,.11,.109),(1.31,.009,0,.127,.175),
        (1.399,.01,0,.159,.196),(1.45,.005,0,.148,.204),(1.483,0,0,.095,.125)],.64,24,(-87,87))
    b((.162,0,1.396),(.017,.038,.085),.005,'Graphite',chest)
    b((.173,0,1.399),(.008,.014,.062),.003,'Pulse',chest)
    for s in (-1,1):
        beam(m,(-.125,s*.074,1.198),(-.109,s*.168,1.398),.036,.054,'Steel',chest)
        beam(m,(-.117,.113*s,1.37),(-.038,.191*s,1.495),.077,.071,'Snow',chest)
        beam(m,(-.036,.167*s,1.492),(.104,.122*s,1.462),.066,.054,'Snow',chest)
        beam(m,(.148,.045*s,1.414),(.119,.16*s,1.446),.022,.024,'Orange',chest)
        beam(m,(-.103,.083*s,1.12),(-.15,.088*s,1.346),.016,.012,'Bronze',spine)
        for i in range(3):
            beam(m,(-.121,.052*s,1.07+.04*i),(-.073,.128*s,1.085+.04*i),.019,.022,'Nickel',spine)
    # Scapulae frame a stacked ceramic power unit. Cylinders and face lights are true geometry.
    armour(chest,'Graphite',[(1.157,-.125,0,.021,.043),(1.208,-.124,0,.047,.085),
        (1.351,-.14,0,.064,.133),(1.464,-.108,0,.048,.139),(1.493,-.071,0,.032,.064)],.52)
    for s in (-1,1):
        armour(chest,'Snow',[(1.18,-.147,.067*s,.024,.009),(1.223,-.151,.079*s,.033,.021),
            (1.354,-.16,.115*s,.049,.05),(1.446,-.128,.131*s,.052,.044),
            (1.488,-.091,.134*s,.029,.034)],.53,14)
        beam(m,(-.194,.084*s,1.235),(-.216,.133*s,1.355),.026,.018,'Orange',chest)
        beam(m,(-.19,.143*s,1.413),(-.164,.144*s,1.45),.026,.024,'Graphite',chest)
        tube(m,(-.14,.108*s,1.198),(-.188,.139*s,1.355),.012,'Nickel',chest)
        tube(m,(-.138,.078*s,1.178),(-.181,.104*s,1.238),.008,'Bronze',chest)
    b((-.157,0,1.187),(.062,.111,.118),.023,'Graphite',spine)
    for i in range(4):
        b((-.193,0,1.143+i*.026),(.015,.084,.013),.004,'Steel',spine)
    for radius,depth,material in [(.101,.209,'Ink'),(.088,.216,'Nickel'),(.079,.219,'Graphite'),(.044,.227,'Visor')]:
        tube(m,(-.157,0,1.362),(-depth,0,1.362),radius,material,chest,32)
    hoop(m,(-.221,0,1.362),.064,.009,'Pulse',chest,36,6)
    hoop(m,(-.219,0,1.362),.091,.005,'Bronze',chest,36,5)
    for k in range(3):
        turn(m,lambda:b((-.225,0,1.438),(.015,.021,.043),.004,'Ink',chest),
             120*k,pivot=(-.225,0,1.362))
    b((-.229,0,1.36),(.006,.033,.013),.002,'Pulse',chest)
    rim(chest,1.516,.002,0,.108,.122,.048,'Graphite')
    rim(chest,1.539,.002,0,.106,.116,.009,'Orange')
    tube(m,(0,0,1.507),(.014,0,1.644),.069,'Rubber',head,20)

    # Sloped visor, helmet crown, vent slots and ear seals.
    armour(head,'Ink',[(1.568,.037,0,.069,.064),(1.622,.018,0,.11,.093),
        (1.688,.014,0,.126,.11),(1.758,.008,0,.119,.107),
        (1.801,.009,0,.082,.081),(1.82,.008,0,.023,.025)],.82,26)
    armour(head,'Visor',[(1.635,.032,0,.113,.087),(1.66,.029,0,.13,.10),
        (1.731,.018,0,.139,.111),(1.749,.012,0,.13,.103)],.72,28,(-97,97))
    armour(head,'Snow',[(1.719,.007,0,.135,.107),(1.749,.009,0,.143,.118),
        (1.793,.002,0,.118,.108),(1.826,.001,0,.067,.074),(1.836,.001,0,.027,.034)],.86,24)
    armour(head,'Snow',[(1.619,-.038,0,.058,.074),(1.653,-.039,0,.081,.097),
        (1.702,-.016,0,.115,.111),(1.742,-.007,0,.139,.118)],.78,22,(85,275))
    rim(head,1.633,.016,0,.136,.102,.017,'Bronze')
    b((-.126,0,1.689),(.014,.118,.035),.009,'Rubber',head)
    b((-.136,0,1.688),(.008,.076,.009),.002,'Pulse',head)
    for s in [-1,1]:
        tube(m,(0,s*.091,1.671),(0,s*.124,1.671),.056,'Rubber',head,20)
        tube(m,(0,s*.122,1.671),(0,s*.13,1.671),.042,'Nickel',head,20)
        tube(m,(0,s*.128,1.671),(0,s*.133,1.671),.03,'Orange',head,16)
        beam(m,(.011,s*.106,1.66),(.09,s*.066,1.587),.029,.028,'Snow',head)
        beam(m,(-.12,s*.07,1.712),(-.104,s*.087,1.77),.018,.019,'Safety',head)
    b((.113,0,1.604),(.043,.089,.056),.014,'Graphite',head)

    limbs=[]
    for s in (-1,1):
        prefix='L' if s<0 else 'R'
        y=.099*s
        thigh=m.joint(prefix+'Thigh',pelvis,(0,y,.94))
        shin=m.joint(prefix+'Shin',thigh,(0,y,.52))
        shoe=m.joint(prefix+'Foot',shin,(0,y,.104))
        arm=m.joint(prefix+'Arm',chest,(0,.23*s,1.431))
        fore=m.joint(prefix+'Forearm',arm,(-.018,.271*s,1.125))
        hand=m.joint(prefix+'Hand',fore,(.035,.289*s,.876))
        limbs.append((s,thigh,shin,shoe,arm,fore,hand))

        # Lower limbs: the black load-bearing suit continues under the knee and boot.
        armour(thigh,'Rubber',[(.497,0,y,.058,.055),(.555,.003,y,.071,.061),
                (.65,.006,y,.078,.074),(.796,.012,y,.106,.09),(.886,-.003,y,.112,.095),
                (.94,-.012,y,.091,.084)])
        armour(thigh,'Snow',[(.57,.012,y,.063,.061),(.61,.009,y,.081,.071),
                (.72,.014,y,.096,.088),(.817,.009,y,.108,.092),(.852,.014,y,.081,.088)],
                .77,18,(-101,101))
        armour(thigh,'Slate',[(.605,-.024,y,.05,.066),(.69,-.016,y,.08,.077),
                (.785,-.025,y,.089,.081),(.849,-.023,y,.071,.083)],.86,16,(87,273))
        rim(thigh,.786,.002,y,.129,.102,.044,'Rubber')
        rim(thigh,.754,.002,y,.123,.099,.014,'Bronze')
        beam(m,(-.082,y+.042*s,.612),(-.115,y+.05*s,.755),.037,.03,'Snow',thigh)
        beam(m,(-.061,y+.067*s,.606),(-.073,y+.077*s,.762),.029,.025,'Orange',thigh)
        b((.002,.191*s,.715),(.076,.041,.178),.017,'Graphite',thigh)
        b((.001,.216*s,.737),(.048,.011,.076),.004,'Nickel',thigh)
        o((0,y,.521),(.157,.145,.166),'Rubber',shin,16,10)
        tube(m,(0,y+s*.059,.52),(0,y+s*.083,.52),.051,'Steel',shin)
        tube(m,(0,y+s*.083,.52),(0,y+s*.088,.52),.029,'Bronze',shin)
        armour(shin,'Snow',[(.431,.049,y,.03,.044),(.49,.062,y,.042,.067),
                (.541,.07,y,.046,.071),(.577,.056,y,.036,.054)],.63,14)
        armour(shin,'Graphite',[(.095,0,y,.054,.046),(.18,-.012,y,.057,.05),
                (.327,-.021,y,.078,.067),(.394,-.021,y,.088,.07),(.505,0,y,.057,.056)])
        armour(shin,'Snow',[(.171,.011,y,.059,.052),(.247,.002,y,.073,.062),
                (.358,-.008,y,.092,.073),(.417,-.009,y,.091,.079),(.458,0,y,.061,.055)],
                .76,22,(-142,142))
        armour(shin,'Slate',[(.21,-.032,y,.028,.039),(.338,-.057,y,.06,.061),
                (.41,-.06,y,.055,.063),(.455,-.045,y,.037,.046)],.64,12)
        beam(m,(-.097,y,.29),(-.119,y,.39),.044,.014,'Ink',shin)
        beam(m,(-.106,y,.32),(-.124,y,.39),.012,.008,'Pulse',shin)
        rim(shin,.18,-.002,y,.069,.061,.033,'Orange')
        rim(shin,.148,0,y,.065,.058,.027,'Steel')
        o((0,y,.105),(.134,.116,.131),'Graphite',shoe)
        # Soles and toes are pierced by the flex joints at the ball of the foot.
        armour(shoe,'Rubber',[(.003,.049,y,.146,.065),(.019,.045,y,.161,.075),
                (.052,.047,y,.16,.074),(.072,.04,y,.139,.064)],.56,20)
        armour(shoe,'Slate',[(.046,.052,y,.141,.068),(.074,.048,y,.145,.071),
                (.104,.04,y,.118,.063),(.15,-.002,y,.066,.054)],.65)
        b((.152,y,.074),(.109,.139,.058),.023,'Snow',shoe)
        b((-.082,y,.069),(.056,.143,.079),.017,'Bronze',shoe)
        b((-.111,y,.066),(.008,.086,.014),.003,'Beacon',shoe)
        # Shoulder seal, ceramic pauldron, articulated elbow, gauntlet and fingers.
        a=.232*s
        o((0,a,1.426),(.20,.158,.178),'Rubber',arm,18,10)
        armour(arm,'Graphite',[(1.103,-.017,.271*s,.044,.042),(1.173,-.026,.27*s,.062,.06),
                (1.30,-.004,.252*s,.077,.066),(1.412,.002,.233*s,.077,.066)])
        armour(arm,'Snow',[(1.329,-.002,.261*s,.082,.067),(1.379,0,.254*s,.109,.092),
                (1.447,-.005,.244*s,.111,.084),(1.496,-.008,.222*s,.075,.071),
                (1.506,-.016,.217*s,.051,.052)],.75,18)
        rim(arm,1.342,0,.261*s,.092,.074,.035,'Orange' if s<0 else 'Graphite')
        for j in range(2):
            b((-.108,.247*s,1.394+.024*j),(.019,.088,.012),.004,'Slate',arm)
        beam(m,(-.069,.29*s,1.178),(-.075,.28*s,1.331),.033,.033,'Steel',arm)
        beam(m,(-.08,.27*s,1.17),(-.099,.26*s,1.29),.037,.025,'Snow',arm)
        o((-.018,.273*s,1.125),(.128,.135,.132),'Rubber',fore)
        tube(m,(-.023,.316*s,1.124),(-.023,.35*s,1.124),.045,'Nickel',fore)
        armour(fore,'Graphite',[(.874,.036,.29*s,.045,.04),(.996,.009,.287*s,.067,.059),
                (1.067,-.018,.277*s,.068,.059),(1.13,-.019,.272*s,.045,.043)])
        armour(fore,'Snow' if s>0 else 'Orange',[(.917,.024,.292*s,.044,.046),
            (.974,.015,.291*s,.065,.06),(1.063,-.012,.285*s,.08,.074),
            (1.098,-.018,.282*s,.059,.061)],.74,16)
        beam(m,(-.024,.317*s,.945),(-.093,.306*s,1.082),.033,.022,'Steel',fore)
        rim(fore,.908,.028,.289*s,.054,.05,.032,'Rubber')
        rim(fore,.882,.035,.29*s,.051,.046,.013,'Nickel')
        o((.042,.291*s,.826),(.106,.081,.129),'Rubber',hand)
        b((.043,.323*s,.828),(.081,.025,.074),.011,'Graphite',hand)
        for digit in range(4):
            x=.009+digit*.023
            z=.737+abs(2-digit)*.009
            tube(m,(x,.292*s,.803),(x+.009,.28*s,z),.012,'Graphite',hand,8)
            tube(m,(x+.009,.28*s,z),(x+.004,.263*s,z-.013),.011,'Rubber',hand,8)
        tube(m,(.079,.279*s,.841),(.093,.255*s,.778),.019,'Rubber',hand)

    for label,duration,stride in [('Idle',3.0,0),('Walk',.74,.67),('Run',.53,1.),('Jump',1.09,0)]:
        tracks={}
        for i in range(33):
            phase=2*pi*i/32
            lift=sin(.5*phase)**.75 if label=='Jump' else 0
            def rotate(bone,pitch=0,roll=0,yaw=0):
                a,b,c=(radians(f)*.5 for f in (roll,pitch,yaw))
                x,y,z=sin(a),sin(b),sin(c)
                u,v,w=cos(a),cos(b),cos(c)
                q=(x*v*w-u*y*z,u*y*w+x*v*z,u*v*z-x*y*w,u*v*w+x*y*z)
                tracks.setdefault((bone,1),[]).append(q)
            bob=.917+.004*cos(phase)
            if stride:
                bob=.902-stride*.018+(.019+.022*stride)*cos(phase*2)
            tracks.setdefault((pelvis,0),[]).append((0,.016*stride*sin(phase),bob,0))
            twist=5.5*stride*cos(phase)
            rotate(pelvis,0,1.2*sin(phase)*stride,-twist)
            rotate(spine,2+stride*7+lift*11,.9*cos(phase),twist*.85)
            rotate(chest,1+stride*5+lift*4+1.1*sin(phase),-2*stride*sin(phase),1.34*twist)
            rotate(head,-stride*12-lift*10+.66*cos(phase),0,-twist+.98*sin(phase))
            for s,thigh,shin,shoe,arm,fore,hand in limbs:
                # Follow a planted stance and an elevated recovery arc. Solve a two-link leg
                # for each sample instead of rotating the knee independently of the ankle.
                progress=s*cos(phase)
                back=s*sin(phase)
                recovery=max(0,-back)
                x=.044*s if not stride else .455*stride*progress
                foot=.104+.31*stride**2*recovery**1.12
                if lift:
                    x+=lift*(.24 if s<0 else -.26)
                    foot+=lift*(.36 if s<0 else .20)
                z=bob-foot
                reach=min(.8359,hypot(x,z))
                knee=acos((reach*reach-.42**2-.416**2)/(2*.42*.416))
                hip=atan2(-x,z)-atan2(.416*sin(knee),.42+.416*cos(knee))
                hip,knee=degrees(hip),degrees(knee)
                rotate(thigh,hip,2*s+lift*s*4,twist*.5)
                rotate(shin,knee)
                rotate(shoe,-hip-knee+stride*recovery*42-9*progress*stride+lift*12,0,5*s)
                rotate(arm,4+stride*(progress*49-3)+lift*s*53+1.35*sin(phase),s*(2+lift*28),s*4)
                rotate(fore,-11-49*stride**2+14*stride*progress-28*lift)
                rotate(hand,3+5*stride*sin(phase),-4*s)
        m.animations.append((label,duration,tracks))
    return m


def surface_material(root,name,rgb,rough,metal):
    maps={'Asphalt':'Tread','Concrete':'Cast','Ridge':'Cast','Casing':'Alloy',
          'Safety':'Alloy','Bronze':'Alloy','Steel':'Alloy'}
    layers=[]
    coat=name in ('Snow','Visor','Orange','Lagoon','Nickel')
    version=6 if coat else 2
    text=f'AntMaterial {version}\nDebugName = "{name}"\nBaseColor = Color({rgb[0]}, {rgb[1]}, {rgb[2]}, 1)\n'
    for suffix,field in [('Color','Albedo'),('Normal','Normal'),('Masks','Orm')]:
        if name not in maps:break
        stem=maps[name]+suffix+'.anttex'
        ref=dict(Id=str(uuid.uuid5(uuid.NAMESPACE_URL,'antengine:starter:'+stem)),
                 Path='asset://Game/Starter/'+stem,Type='Texture')
        layers.append(ref)
        text+=field+'Texture = AssetRef(Id={Id}, Path={Path}, Type=Texture)\n'.format(**ref)
    text+=f'Metallic = {metal}\nRoughness = {rough}\n'
    if layers:text+='NormalScale = 0.84\n'
    if name=='Pulse':text+='Emissive = Color(0.12, 3.5, 5.1, 1)\n'
    if name=='Beacon':text+='Emissive = Color(6.4, 1.8, 0.16, 1)\n'
    if coat:text+='ClearcoatFactor = 0.58\nClearcoatRoughness = 0.18\n'
    store(root,name,'Material',text.encode())
    if layers:
        path=root/(name+'.antmeta')
        doc=json.loads(path.read_text())
        doc['Dependencies']=layers
        path.write_text(json.dumps(doc)+'\n',encoding='utf8',newline='\n')


def orient(m,first,rotation,origin=(0,0,0)):
    for i in range(first,len(m.vertices)):
        p,uv,n,t,j=m.vertices[i]
        m.vertices[i]=(add(origin,rotation(sub(p,origin))),uv,rotation(n),rotation(t),j)


def turn(m,build,angle,axis=0,pivot=(0,0,0)):
    start=len(m.vertices)
    build()
    c,s=cos(radians(angle)),sin(radians(angle))
    def rotate(p):
        a,b=(axis+1)%3,(axis+2)%3
        v=list(p)
        v[a],v[b]=p[a]*c-p[b]*s,p[b]*c+p[a]*s
        return tuple(v)
    orient(m,start,rotate,pivot)


def beam(m,a,b,width,depth,mat,bone=0,up=(0,0,1)):
    start=len(m.vertices)
    d=sub(b,a)
    mid=mul(add(a,b),.5)
    x=unit(d)
    if abs(dot(x,up))>.999:up=(1,0,0)
    y=unit(cross(up,x))
    z=cross(x,y)
    m.box(mid,(sqrt(dot(d,d)),width,depth),min(.018,.12*min(width,depth)),mat,bone)
    orient(m,start,lambda p:add(add(mul(x,p[0]),mul(y,p[1])),mul(z,p[2])),mid)


def tube(m,a,b,radius,mat,bone=0,sides=12):
    d=sub(b,a)
    w=unit(d)
    u=unit(cross(w,(1,0,0) if abs(w[2])>.9 else (0,0,1)))
    v=cross(w,u)
    def ring(t):
        alpha=t*2*pi
        return add(mul(u,cos(alpha)),mul(v,sin(alpha)))
    def wall(t,z):
        return add(add(a,mul(d,z)),mul(ring(t),radius)),ring(t),ring(t+.25)
    m.grid(wall,sides,1,mat,bone)
    for end,sign in [(a,-1),(b,1)]:
        m.grid(lambda t,s:(add(end,mul(ring(t),s*radius)),mul(w,sign),u),sides,1,mat,bone)


def hoop(m,c,rad,section,mat,bone=0,sides=44,segments=8,span=(0,360),axis=0):
    k,l=(axis+1)%3,(axis+2)%3
    def vertex(u,v):
        a=radians(span[0]+(span[1]-span[0])*u)
        b=2*pi*v
        angle=add(mul(globals_axis[k],cos(a)),mul(globals_axis[l],sin(a)))
        tangent=add(mul(globals_axis[k],-sin(a)),mul(globals_axis[l],cos(a)))
        n=add(mul(angle,cos(b)),mul(globals_axis[axis],sin(b)))
        return add(c,add(mul(angle,rad),mul(n,section))),n,tangent
    m.grid(vertex,sides,segments,mat,bone)


globals_axis=tuple(axis(k) for k in range(3))


def shell(m,rows,mat,bone=0,power=.8,sides=18,span=(0,360)):
    """Loft asymmetric armour sections. Each row gives z, centre x/y and fore/aft and lateral radii."""
    def signed(t):return math_sign(t)*abs(t)**power
    def math_sign(t):return -1 if t<0 else 1
    def point(row,t):
        z,x,y,rx,ry=rows[row]
        a=radians(span[0]+t*(span[1]-span[0]))
        return x+rx*signed(cos(a)),y+ry*signed(sin(a)),z
    def vertex(u,v):
        i=round(v*(len(rows)-1))
        p=point(i,u)
        t=unit(sub(point(i,u+.001),point(i,u-.001)))
        along=sub(point(min(i+1,len(rows)-1),u),point(max(0,i-1),u))
        return p,unit(cross(t,along)),t
    m.grid(vertex,sides,len(rows)-1,mat,bone)
    if span==(0,360):
        for i,sign in [(0,-1),(-1,1)]:
            z,x,y,rx,ry=rows[i]
            c=x,y,z
            m.grid(lambda t,s:(add(c,mul(sub(point(i,t),c),s)),(0,0,sign),(1,0,0)),sides,1,mat,bone)


def course(root):
    # Two metre modular slabs with real bevels, drainage joints and anti-slip strip.
    m=Mesh()
    for row in range(-5,6):
        for col in range(-6,8):
            x,y=2*col-1,2*row
            m.box((x,y,-.19),(1.982,1.982,.38),.019,'Concrete',tile=2)
    m.box((0,0,-.55),(28,22,.36),.04,'Graphite')
    for s in (-1,1):
        m.box((.4,s*1.71,.002),(20.8,.146,.012),.004,'Steel',tile=.75)
        m.box((.4,s*1.56,.002),(20.8,.063,.012),.004,'Safety',tile=.74)
        for i in range(11):
            x=2*i-9
            m.box((x,s*1.71,.009),(.48,.080,.009),.004,'Graphite')
            m.box((x,s*1.71,.014),(.31,.039,.005),.001,'Pulse')
        m.box((.10,s*3.6,.003),(21.8,.72,.014),.006,'Asphalt',tile=1.2)
    # A launch strip and chevrons point to the first jump.
    m.box((-6.02,0,.004),(3.91,2.73,.016),.007,'Asphalt',tile=1.2)
    for i in range(3):
        x=2.3+.34*i
        for s in (-1,1):
            beam(m,(x-.33,.69*s,.009),(x,0,.009),.144,.012,'Orange')
    m.save(root,'Deck')

    m=Mesh()
    b=m.box
    # The guards and straps are parts of one movable cargo container.
    b((0,0,0),(.842,.842,.84),.047,'Graphite')
    for s in (-1,1):
        b((0,0,s*.40),(.886,.886,.084),.022,'Steel',tile=.69)
        for k in range(2):
            def cover():
                b((s*.422,0,0),(.019,.767,.616),.008,'Safety',tile=1.)
                for y in (-.306,.306):
                    b((s*.435,y,0),(.027,.064,.864),.007,'Ink')
                    b((s*.438,y,.108),(.024,.08,.094),.007,'Nickel')
                b((s*.434,0,.18),(.02,.326,.101),.008,'Graphite')
                b((s*.449,0,.182),(.014,.185,.027),.004,'Beacon')
                for j in range(3):
                    b((s*.436,0,-.095-.067*j),(.02,.418,.023),.004,'Bronze')
                for y in (-.385,.385):
                    for z in (-.33,.33):
                        b((s*.405,y,z),(.093,.116,.238),.019,'Casing')
            turn(m,cover,k*90,axis=2)
    m.save(root,'Cargo')

    m=Mesh()
    def step_box(width,depth,height):
        b=m.box
        b((0,0,0),(depth,width,height),.044,'Graphite')
        b((0,0,height*.5-.045),(depth+.04,width+.025,.096),.019,'Asphalt',tile=1.2)
        for s in [-1,1]:
            b((0,s*(width*.5-.11),.012),(depth+.083,.20,height),.026,'Safety',tile=.9)
            b((s*depth*.5,0,.015),(.05,width-.43,height*.70),.011,'Casing',tile=1.)
            b((s*(depth*.5+.028),0,.021),(.026,width-.47,.095),.012,'Rubber')
            b((s*(depth*.5+.042),0,.02),(.014,width-.59,.024),.005,'Beacon')
            for j in range(-4,5):
                b((s*(depth*.5+.029),j*.25,-height*.18),(.009,.152,.022),.004,'Steel')
    step_box(2.92,1,.64)
    m.save(root,'Hurdle')
    m=Mesh()
    step_box(2.95,2.45,.88)
    m.save(root,'Landing')
    for label,length,h in [('Bank',6.56,.34),('Bay',8,2.52),('Ramp',6.2,.34)]:
        m=Mesh()
        width=3.4 if label=='Ramp' else 4.55
        body='Asphalt' if label=='Ramp' else 'Concrete'
        m.box((0,0,0),(length,width,h),.032,body,tile=1.25 if label=='Ramp' else 2.0)
        for s in (-1,1):
            m.box((0,s*(width*.5-.074),h*.5), (length,.132,.019),.008,'Steel',tile=.9)
            m.box((0,s*(width*.5-.204),h*.5+.005),(length,.055,.013),.005,'Safety',tile=.85)
        m.save(root,label)

    # A segmented scanner arch with a true open centre and glowing inner fibre.
    m=Mesh()
    b=m.box
    c=(0,0,1.46)
    for j in range(12):
        for radius,t,material in [(2.49,.234,'Casing'),(2.16,.081,'Steel'),(2.036,.034,'Pulse')]:
            hoop(m,c,radius,t,material,span=(j*30+1,j*30+29),sides=11,segments=10)
        def rib():
            b((0,2.29,1.46),(.74,.588,.157),.043,'Graphite')
            b((-.38,2.29,1.46),(.047,.371,.088),.016,'Safety')
        turn(m,rib,j*30,pivot=c)
    hoop(m,c,2.26,.095,'Graphite',sides=72)
    for s in [-1,1]:
        b((0,s*2.11,.83),(.85,.67,1.66),.065,'Steel',tile=.7)
        b((0,s*2.43,1.23),(.87,.31,2.46),.07,'Safety',tile=.93)
        b((-.44,s*2.19,.92),(.054,.131,1.52),.019,'Pulse')
        b((0,s*2.18,.17),(1.61,1.1,.34),.07,'Graphite')
    b((0,0,.008),(1.6,3.41,.02),.008,'Bronze',tile=1.)
    for j in [-1,1]:
        b((j*.69,0,.019),(.035,3.38,.009),.003,'Pulse')
    m.save(root,'Scanner')

    m=Mesh()
    b=m.box
    for side in [-1,1]:
        b((0,side*.042,.695),(3.97,.064,.076),.017,'Steel',tile=.84)
    b((0,0,.84),(4.01,.135,.095),.017,'Bronze',tile=.91)
    for z in [.24,.47]:
        tube(m,(-2,0,z),(2,0,z),.014,'Nickel',sides=8)
    for x in [-1,1]:
        b((x,0,.43),(.087,.085,.85),.016,'Ink')
        b((x,0,.086),(.21,.19,.172),.032,'Casing')
    m.save(root,'Guard')

    m=Mesh()
    b=m.box
    # Technical spines and express joints run along the retaining wall.
    b((0,0,1.18),(3.93,1.24,2.36),.05,'Concrete',tile=2)
    b((0,0,2.51),(4,1.37,.30),.04,'Graphite')
    b((0,0,2.76),(3.97,1.46,.23),.045,'Casing',tile=1.2)
    for s in [-1,1]:
        b((0,s*.695,2.49),(3.66,.027,.037),.007,'Pulse')
        b((0,s*.63,.41),(3.8,.06,.19),.011,'Steel',tile=.77)
        b((0,s*.64,1.28),(2.84,.063,.63),.014,'Graphite')
        for j in range(5):
            b((0,s*.704,1.04+j*.117),(2.59,.12,.055),.013,'Steel',tile=.84)
        b((1.61*s,s*.67,1.19),(.14,.134,2.36),.022,'Safety',tile=.71)
    m.save(root,'Parapet')

    m=Mesh()
    b=m.box
    # A pair of raked aluminium pylons. Construction panels, service loops and ceramic sun baffles.
    for s in [-1,1]:
        beam(m,(-1.62,s*.73,-1),(.78,s*.42,8.3),.58,.57,'Casing')
        beam(m,(-1.04,s*.78,-1),(1.27,s*.42,8.3),.30,.19,'Safety')
        beam(m,(1.5,s*.70,-1),(.78,s*.42,8.3),.52,.46,'Concrete')
        tube(m,(-1.98,s*.89,.08),(.14,s*.76,8.1),.047,'Steel')
        b((.77,s*.45,8.27),(1.16,.82,.16),.046,'Beacon')
        for i in range(13):
            z=.66+i*.53
            x=-1.27+z*.26
            b((x,s*(.85-.025*z),z),(.51,.32,.035),.007,'Nickel')
    b((0,0,2.4),(2.8,1.39,5.6),.09,'Graphite')
    b((.27,0,5.03),(1.26,1.42,5.04),.125,'Slate')
    b((.75,0,8.18),(1.29,1.5,.25),.044,'Steel')
    for i in range(18):
        b((.1,0,1.3+i*.303),(2.47-i*.061,1.71-i*.018,.104),.02,'Casing',tile=.67)
    m.save(root,'Pylon')

    m=Mesh()
    b=m.box
    # Curving suspended transit deck. Partitioned into streamable rigid clusters.
    def curve(t,z=0,offset=0):
        return (5.4*sin(t*.066)+offset,t,z+1.55*sin(t*.086))
    for i in range(-16,16):
        t=i*1.8
        for z,width,depth,material,offset in [
            (0,2.4,.47,'Concrete',0),(.29,2.51,.18,'Snow',0),(-.51,1.22,.58,'Slate',0),
            (-.126,.09,.125,'Safety',-1.35)]:
            beam(m,curve(t,z,offset),curve(t+1.82,z,offset),width,depth,material)
        if i%6==0:
            x,y,z=curve(t,-.3)
            b((x,y,z-6),(1.35,1,11.9),.1,'Concrete',tile=2)
            for sign in (-1,1):
                beam(m,(x,y,z-4.),curve(t+sign*3,-.4),.49,.54,'Casing')
    for side in (-1,1):
        x,y,z=curve(side*28.8)
        b((x,y,z-5),(5.42,4.9,11.0),.1,'Concrete',tile=2.)
        b((x,y,z+.46),(5.68,5.07,.42),.076,'Steel',tile=.88)
        b((x,y,z+.746),(5.64,5,.14),.047,'Safety',tile=.84)
        for s in (-1,1):
            b((x+s*2.07,y,z+2.01),(.39,4.68,3.37),.059,'Graphite')
        b((x,y,z+3.6),(5.19,4.89,.37),.074,'Snow')
    m.save(root,'Viaduct')

    # Surface normals for the close terrain come from the same height field as the mesh.
    m=Mesh()
    def rock(x,y):
        r=x*x+y*y
        p=sin(x*15+y*8)*cos(11*y-3*x)
        q=cos(39*y+8*x)*sin(x*28-13*y)
        return (1-r)*(.88+.19*p-.105*abs(q))-.17*abs(sin(8*x+2*p))+.035*cos(59*x+45*y)
    def terrain(u,v):
        x,y=u*2-1,v*2-1
        d=.003
        t=(2*d,0,rock(x+d,y)-rock(x-d,y))
        h=(0,2*d,rock(x,y+d)-rock(x,y-d))
        return (x,y,rock(x,y)),unit(cross(t,h)),t
    m.uv=lambda p:(p[0]*3,p[1]*3)
    m.grid(terrain,46,46,'Ridge',0)
    m.save(root,'Crag')

def main(root):
    root.mkdir(parents=True,exist_ok=True)
    for name,(rgb,rough,metal) in PALETTE.items():
        surface_material(root,name,rgb,rough,metal)
    course(root)
    m=Mesh()
    m.box((0,0,0),(1,1,1),.025)
    m.save(root,'Block')
    m=Mesh()
    m.oval((0,0,0),(1,1,1),sides=32,bands=20)
    m.save(root,'Sphere')
    m=Mesh()
    m.cylinder()
    m.save(root,'Cylinder')
    courier().save(root,'Kestrel')


if __name__=='__main__':
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--output',type=Path,default=Path(__file__).resolve().parents[1]/'Templates/Games/Content/Starter')
    main(parser.parse_args().output)
