"""Prop placements in Redbird-local metres. All parts in a glTF set retain their relative transforms."""
from math import cos,sin,pi
import bpy
from Buildings import prune, extend
from Stock import Stock
from Panels import Panel
from Coupe import typesetter
from Seating import seats


def appliances(o, f):
    stock = Stock(f.palette,f.maps,f.sources,thin_panes=('CashRegister_01','vintage_electric_kettle'))
    # Clear the china and service rack at the cashier's station, including handles and labels.
    removed = prune(o['silver.counter.place'],lambda mat,a,b: a.x>2.90 and 2.65<a.y and b.y<3.32)
    if not removed:
        raise ValueError('Expected a place setting')
    table = 1.117
    key = 'prep'
    stock.place(key,'CashRegister_01',(3.237,2.767,table),.493,-1.154)
    stock.place(key,'vintage_electric_kettle',(3.455,4.185,table),.308,2.54)
    h = stock.place(key,'wooden_cutting_board',(3.475,4.848,table),.436,-.194)[2]
    for x,y,tilt,yaw in ((3.398,4.886,(.41,.17),1.2),(3.491,4.878,(1.2,.27),-.29),
                         (3.429,4.797,(.37,.89),-.75)):
        stock.place(key,'food_lime_01',(x,y,table+h-.001),.064,yaw,tilt=tilt)
    # Join directly in Blender. bmesh cannot preserve imported split normals on an added mesh.
    target = o['silver.counter.rail']
    tmp = stock.flush(target.users_collection[0],key,'Countertop appliances',vg=False)
    tmp.data.uv_layers.active.name = target.data.uv_layers.active.name
    bpy.ops.object.select_all(action='DESELECT')
    target.select_set(True)
    tmp.select_set(True)
    bpy.context.view_layer.objects.active = target
    bpy.ops.object.join()
    assert len(target.data.uv_layers)==1


def pantry(o,f):
    bottles = o['silver.counter.syrup']
    # Keep the existing crowns and printed labels of retained bottles. Remove complete
    # stations including tiny, disconnected islands around the glass.
    def replace(mat,a,b):
        if a.z < 2.5:
            return b.y < 2.43 or a.y > 5.05
        return b.y < 2.42 or a.y > 5.45
    if not prune(bottles,replace):
        raise ValueError('Missing backbar bottles')
    p = Panel('Roastery stock', 'bar.stock', .61)
    mark = typesetter(p)
    cream = f.plain('Coffee label',(.745,.584,.324),.524)
    dark = f.plain('Green tin',(.021,.088,.067),.315,.33)
    red = f.plain('Roasters red',(.357,.040,.022),.30,.16)
    kraft = f.plain('Kraft',(.337,.167,.064),.66)
    for j,(y,z,count) in enumerate(((1.364,2.016,4),(5.162,2.016,3),(5.712,2.519,3),(1.372,2.519,3))):
        for i in range(count):
            x = 4.946+.043*cos(j+2*i)
            start = len(p.vertices)
            radius = .104 if j==3 else .083
            height = .244 + (.068 if j==3 else 0)
            color = red if (j+i//3)%2 else dark
            p.turned((0,0,0),[(radius,0),(radius,height)],color,48)
            for h in (.002,height-.007):
                p.turned((0,0,h),[(radius,0),(radius+.002,.001),(radius+.002,.004),
                          (radius+.001,.006),(radius-.009,.0065)],f.steel,48)
            for h in (.031,.039,height-.033,height-.041):
                p.turned((0,0,h),[(radius+.00042,0),(radius+.00042,.0023)],cream,48)
            for text,v,w in (('ALDER',.726,.087),('Coffee',.52,.155),('FINE GRIND',.289,.093)):
                def at(a,b):
                    return (-(radius+.001)*cos(a/radius),-(radius+.001)*sin(a/radius),v*height+b)
                mark(text,w,at,cream,text=='Coffee')
            p.pose(start,x,y+i*(.246 if j==3 else .211),z,.184+.31*sin(3*i+j))
    for i in range(5):
        start = len(p.vertices)
        h=.228+.027*sin(i*7.93)
        p.press([(0,0,0,.058,.071,.013),(.011,0,0,.062,.077,.014),(.147,.003,0,.06,.074,.016),
                 (h-.027,.008,0,.026,.079,.014),(h,.012,0,.004,.077,.003)],kraft)
        p.box((.012,0,h),(.016,.153,.026),cream if i<2 else red)
        p.box((-.062,0,.087),(.004,.103,.109),cream)
        mark('MALT',.082,lambda a,b:(-.0645,-a,.097+b),red)
        mark('PURE BARLEY',.082,lambda a,b:(-.0645,-a,.059+b),dark)
        p.pose(start,4.96+.035*cos(i*4),5.88+.192*i,2.016,.11+.157*sin(i))
    extend(bottles,p)


def furnish(o,f):
    from Coffee import barista
    from Place import set_places
    target = o['silver.counter.seams']
    extend(target,seats(f),replace=True)
    target['antVirtualGeometry'] = True
    appliances(o,f)
    pantry(o,f)
    barista(o,f)
    set_places(o,f)
