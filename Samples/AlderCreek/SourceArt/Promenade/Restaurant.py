"""Counter service, built-in coffee machines and a sheltered Redbird entrance."""
from math import sin, cos, pi, tau
import bpy

def coffee_urn(p,k,x,y,z,r):
    # Insulated boiler, knurled lid, three feet, spigot and a separate drip pan.
    for a in (.35,2.44,4.54):
        p.turned((x+r*.76*cos(a),y+r*.76*sin(a),z),[(.025,0),(.023,.011),(.016,.028),(.016,.061)],k.dark,16)
    p.turned((x,y,z),[(r*.87,.052),(r,.063),(r,.093),(r*.975,.103),(r*.975,.415),
                      (r,.434),(r,.456),(r*.881,.461)],k.steel,48)
    for h in (.103,.406):
        p.turned((x,y,z+h),[(r*.971,0),(r*1.003,.004),(r*1.003,.016),(r*.975,.021)],k.brass,44)
    p.turned((x,y,z+.463),[(r,.0),(r*1.047,.006),(r*1.054,.014),(r*.912,.023),
                           (r*.772,.049),(r*.409,.061),(.019,.065)],k.steel,52)
    p.turned((x,y,z+.524),[(.019,0),(.019,.016),(.032,.026),(.032,.041),(.026,.047)],k.dark,22)
    for s in (-1,1):
        p.sweep([(x+s*.91*r,y,z+.371),(x+s*(r+.046),y,z+.371),
                 (x+s*(r+.057),y,z+.358),(x+s*(r+.057),y,z+.291),(x+s*.93*r,y,z+.284)],.011,k.dark,10)
    p.roll((x,y-r*.888,z+.209),(0,-1,0),[(0,.031),(.038,.033),(.045,.014),(.117,.017)],k.brass,20,True)
    a=y-r*.888-.099
    p.turned((x,a,z+.168),[(.018,0),(.022,.005),(.019,.053),(.025,.077),(.012,.084)],k.steel,16)
    p.sweep([(x,a,z+.25),(x,a-.025,z+.301)],.007,k.brass,9)
    p.roll((x,a-.029,z+.304),(1,0,0),[(-.04,.009),(-.034,.014),(.032,.014),(.04,.009)],k.red,18,True)
    p.turned((x,a+.025,z),[(.102,.001),(.108,.009),(.103,.022)],k.dark,32)
    for i in range(-4,5):
        h=(.0093-(i*.021)**2)**.5
        p.box((x+i*.021,a+.025,z+.024),(.012,2*h,.006),k.steel)
    for mat,offset,rad in ((k.dark,.0,.049),(k.ivory,.011,.042)):
        p.roll((x,y-r-.003,z+.345),(0,-1,0),[(offset-.008,rad),(offset,rad)],mat,32,True)
    for j in range(9):
        a0=pi*.12+j*pi*.095
        p.sweep([(x+.029*cos(a0),y-r-.016,z+.345+.029*sin(a0)),
                 (x+.037*cos(a0),y-r-.016,z+.345+.037*sin(a0))],.0014,k.dark,5)
    p.sweep([(x,y-r-.018,z+.343),(x-.013,y-r-.018,z+.369)],.0023,k.red,7)

def mug(p,k,x,y,z,sign):
    p.turned((x,y,z),[(.032,.0),(.034,.007),(.039,.012),(.044,.069),(.043,.079),
                      (.039,.081),(.036,.078),(.033,.056),(.029,.02)],k.ivory,24)
    p.turned((x,y,z+.065),[(.044,0),(.0445,.006)],k.red,24)
    p.sweep([(x+sign*(.041+.024*sin(pi*j/12)),y,z+.042+.024*cos(pi*j/12))for j in range(13)],.005,k.ivory,7)

def wall_station(p,k):
    x,y=-.591,7.407
    # All solid cabinets share the same game collider.
    k.sill(p,x,y,.093,3.415,.534,.172,k.dark)
    k.sill(p,x,y,.484,3.48,.602,.733,k.green)
    k.sill(p,x,y,.879,3.572,.678,.078,k.steel)
    k.sill(p,x,y,.918,3.548,.661,.021,k.ivory)
    p.box((x,y-.34,.875),(3.439,.014,.017),k.red)
    for col in range(6):
        a=x+(col-2.5)*.56
        p.box((a,7.096,.497),(.542,.034,.663),k.dark)
        p.box((a,7.072,.494),(.526,.026,.639),k.green if col%3 else k.steel)
        k.trim(p,a,7.055,.494,.476,.597,.032,k.steel,.005)
        if col in (0,3):
            for j in range(11):
                p.box((a,7.044,.292+j*.032),(.392,.021,.013),k.dark)
                p.sweep([(a-.195,7.028,.301+j*.032),(a+.195,7.028,.301+j*.032)],.004,k.steel,7)
        else:
            p.box((a,7.048,.679),(.393,.021,.108),k.ivory)
            k.sign(p,(512*((col+3)%4),600,512,182),a,7.034,.679,.282,.1)
        b=a+(-.187 if col%2 else .187)
        p.sweep([(b,7.058,.709),(b,7.007,.692),(b,7.007,.518),(b,7.058,.495)],.012,k.brass,10)
        for z in (.516,.685):k.button(p,a-.19 if col%2==0 else a+.19,7.043,z,.009)
    for j in (0,1):coffee_urn(p,k,.353+j*.462,7.401,.931,.151)
    # Coffee tins, a napkin dispenser and service crockery, all below the menu.
    for j in range(4):
        a=-2.049+j*.211
        p.turned((a,7.46,.93),[(.078,0),(.091,.008),(.09,.175),(.092,.193),(.077,.198)],k.red if j%2 else k.green,28)
        for z in (.948,1.112):
            p.turned((a,7.46,z),[(.09,0),(.092,.003),(.092,.009)],k.brass,24)
        for l in range(10):
            def loc(t,z):
                b=(t-.5)*1.907
                return (a+.092*sin(b),7.46-.092*cos(b),z)
            a0=l/10;a1=(l+1)/10
            k.quad(p,(j*512+51.2*l,600,51.2,182),[loc(a0,.997),loc(a1,.997),loc(a1,1.053),loc(a0,1.053)])
    for j in range(3):
        for h in range(7-j):
            p.turned((-1.059+j*.249,7.421,.93+h*.016),[(.062,0),(.071,.005),(.112,.014),(.112,.019)],k.ivory,28)
    for row in range(2):
        for j in range(9):mug(p,k,-2.069+j*.219,7.165+.119*row,.93,1 if j%2 else -1)
    b=-.147
    k.sill(p,b,7.431,1.04,.226,.171,.219,k.steel)
    k.sill(p,b,7.431,1.147,.211,.156,.027,k.dark)
    for j in range(7):
        p.box((b+.003*j,7.419+j*.009,1.168+.005*j),(.158,.008,.053+.003*j),k.paper)
    # Short printed header, deliberately clear of the clock and existing exit sign.
    p.box((.634,7.732,1.657),(.824,.126,.218),k.red)
    k.sign(p,(0,782,512,242),.634,7.665,1.657,.745,.186)
    k.trim(p,.634,7.65,1.657,.785,.203,.024,k.brass,.006)
    for q in (.261,1.007):k.button(p,q,7.645,1.657,.009)

def build(k):
    k.printed('diner')
    p=k.panel('Coffee station')
    wall_station(p,k)
    k.finish('redbird.menu',p)
    p=k.panel('Cove')
    # Linear ceiling returns, perforated zinc vent grilles and conduit.
    for side in (-1,1):
        x=side*5.052
        for z,w,d,m in ((3.311,.119,.064,k.green),(3.374,.237,.077,k.ivory),(3.421,.316,.023,k.brass)):
            p.box((x,3.942,z),(w,7.524,d),m)
        p.box((x-side*.095,3.95,3.344),(.042,7.463,.024),k.lit)
    for x in (-2.384,.626,3.47):
        p.box((x,7.749,3.142),(.847,.149,.221),k.dark)
        for i in range(6):
            p.box((x,7.656,3.063+.03*i),(.792,.062,.011),k.steel)
        k.trim(p,x,7.641,3.138,.823,.205,.022,k.steel,.007)
        for s in (-1,1):k.button(p,x+s*.399,7.623,3.139,.01)
    for z in (2.995,3.292):
        p.sweep([(-5.094,7.701,z),(5.094,7.701,z)],.015,k.brass,10)
    # Windowed pickup shelf over the existing counter. Suspend it from the ceiling.
    for y in (2.06,4.08,6.1):
        for y0 in (y-.442,y+.442):
            p.sweep([(3.915,y0,2.361),(3.915,y0,3.472)],.012,k.brass,10)
            p.turned((3.915,y0,3.409),[(.026,0),(.061,.029),(.063,.051)],k.green,16)
        p.box((3.914,y,2.519),(.066,1.109,.34),k.red)
        j=0 if y<3 else 1 if y<5 else 3
        # Viewed from the central aisle, right is negative Y.
        k.quad(p,(512*j,782,512,242),[(3.879,y+.521,2.367),(3.879,y-.521,2.367),
                                       (3.879,y-.521,2.671),(3.879,y+.521,2.671)])
        for z in (2.361,2.677):p.sweep([(3.87,y-.548,z),(3.87,y+.548,z)],.009,k.brass,10)
    k.finish('redbird.bar',p)
    p=k.panel('Fascia returns')
    # Matching finned kickplates on the pair of entry jambs, with an entry grille.
    for s in (-1,1):
        x=s*.876
        for z,mat in ((.164,k.dark),(.205,k.brass),(.684,k.green),(.855,k.brass)):
            p.box((x,-.193,z),(.189,.057,.033),mat)
        for j in range(6):
            a=x-.067+.0268*j
            p.sweep([(a,-.215,.214),(a,-.23,.264),(a,-.23,.761),(a,-.209,.847)],.0066,k.steel,9)
        for z in (1.31,2.32):
            p.roll((x,-.19,z),(0,-1,0),[(0,.049),(.037,.058),(.051,.035)],k.brass,22,True)
        p.turned((x,-.229,1.349),[(.024,0),(.035,.021),(.033,.893),(.022,.926)],k.lit,28)
        for h in (1.396,1.743,2.192):
            p.turned((x,-.229,h),[(.035,0),(.038,.005),(.038,.018),(.035,.027)],k.brass,24)
    # Exterior mat is recessed well below the moving door.
    p.box((0,-.704,.028),(1.306,.772,.009),k.dark)
    for i in range(24):
        y=-1.066+i*.0313
        p.box((0,y,.034),(1.269,.011,.0045),k.steel)
    for x in (-.644,.644):p.box((x,-.704,.034),(.013,.768,.007),k.brass)
    # Enamel end panels on the side elevations.
    for side in (-1,1):
        for j,y in enumerate((2.55,5.77)):
            x=side*5.433
            p.box((x,y,1.823),(.056,1.136,1.455),k.dark)
            def xyz(u,v):return (x+side*.031,y+side*u,1.823+v)
            k.quad(p,(512*(j+(0 if side>0 else 2)),0,512,600),[xyz(-.537,-.701),xyz(.537,-.701),xyz(.537,.701),xyz(-.537,.701)])
            for dz in (-.703,.703):
                p.sweep([xyz(-.541,dz),xyz(.541,dz)],.008,k.brass,9)
    k.finish('redbird.shell',p)
