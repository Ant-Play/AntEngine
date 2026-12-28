"""Shared metalwork and atlas layout for the shopping street. Distances in metres."""
from math import pi, cos, sin, tau
from pathlib import Path
import bpy
from mathutils import Vector
from Panels import Panel
from Buildings import extend

class Kit:
    def __init__(self, work, name, catalog, maps):
        self.work, self.group, self.objects, self.maps = work, name, catalog, maps
        self.stats = {}
        self.materials = {}
        self.ink = None
        self.steel = self.paint('brushed nickel',(.465,.429,.376), .324, .88)
        self.brass = self.paint('aged brass',(.576,.291,.088), .326, .86)
        self.dark = self.paint('blackened metal',(.041,.052,.051),.414,.61)
        self.ivory = self.paint('oat enamel',(.824,.681,.442),.329,.12)
        self.green = self.paint('teal enamel',(.021,.107,.094),.317,.15)
        self.red = self.paint('cherry enamel',(.473,.049,.021),.329,.09)
        self.lit = self.paint('opal diffuser',(.842,.696,.445),.32,0,(3.54,2.58,1.36))
        self.wood = self.paint('oak',(.277,.13,.06),.597)
        self.paper = self.paint('paper',(.739,.632,.446),.797)
        self.inkblue = self.paint('ink blue',(.024,.073,.096),.42,.08)

    def paint(self, key, color, width=.6, metal=0., emission=None):
        if key in self.materials:
            return self.materials[key]
        m=bpy.data.materials.new('Promenade '+key)
        m['antId']='promenade.'+self.group.lower()+'.'+key.replace(' ','.')
        m.diffuse_color=(*color,1)
        m.roughness=width
        m.metallic=metal
        p=m.node_tree.nodes['Principled BSDF']
        p.inputs['Base Color'].default_value=(*color,1.)
        p.inputs['Roughness'].default_value=width
        p.inputs['Metallic'].default_value=metal
        if emission:
            p.inputs['Emission Color'].default_value=(*emission,1.)
            p.inputs['Emission Strength'].default_value=1.
        self.materials[key]=m
        return m

    def printed(self,name):
        self.ink=self.paint('screen print',(1.,1.,1.),.631)
        tree=self.ink.node_tree
        picture=bpy.data.images.load(str(self.work/'press'/(name+'.png')),check_existing=False)
        picture.name='Promenade '+name+' printing'
        picture['antId']='promenade.letterpress.'+name
        picture.pack()
        picture.filepath_raw='//Promenade/'+name+'.png'
        self.size=tuple(picture.size)
        node=tree.nodes.new('ShaderNodeTexImage')
        node.image=picture
        node.location=(-510,320)
        tree.links.new(node.outputs[0],tree.nodes['Principled BSDF'].inputs['Base Color'])

    def quad(self,p,patch,corners):
        x,y,w,h=patch
        u0,u1=(x+3)/self.size[0],(x+w-3)/self.size[0]
        v0,v1=1-(y+h-3)/self.size[1],1-(y+3)/self.size[1]
        p.panel(corners,self.ink,[(u0,v0),(u1,v0),(u1,v1),(u0,v1)])

    def sign(self,p,patch,x,y,z,w,h,side=-1):
        # side points towards the observer; the lettering must also read correctly from the south row.
        a,b=x+side*w*.5,x-side*w*.5
        self.quad(p,patch,[(a,y,z-h*.5),(b,y,z-h*.5),(b,y,z+h*.5),(a,y,z+h*.5)])

    def panel(self,key,period=.68):
        return Panel('Promenade detail',key,period)

    def finish(self,key,p,replace=False):
        obj=self.objects[key]
        if not p.faces:raise ValueError(key)
        if obj.modifiers and not replace:
            # The original large bevels must not eat the new sub-centimetre inlays.
            bpy.context.view_layer.update()
            dg=bpy.context.evaluated_depsgraph_get()
            obj.data=bpy.data.meshes.new_from_object(obj.evaluated_get(dg),preserve_all_data_layers=True,depsgraph=dg)
        obj.modifiers.clear()
        inv=obj.matrix_world.inverted()
        p.vertices=[tuple(inv@Vector(v)) for v in p.vertices]
        extend(obj,p,replace=replace)
        obj['antPromenade']=True
        self.stats[key]={'faces':len(p.faces),'vertices':len(p.vertices),'replace':replace}

    def trim(self,p,x,y,z,w,h,r,m,depth=.005):
        pts=[]
        for j,(sx,sz) in enumerate(((1,1),(-1,1),(-1,-1),(1,-1))):
            for i in range(8):
                t=(j+i/7)*pi*.5
                pts.append((x+sx*(w/2-r)+r*cos(t),y,z+sz*(h/2-r)+r*sin(t)))
        p.sweep(pts+pts[:1],depth,m,8)

    def button(self,p,x,y,z,r,side=-1):
        p.roll((x,y,z),(0,side,0),[(0,r),(.002,r),(.004,.79*r),(.005,.42*r)],self.brass,12,True)
        p.box((x,y+.005*side,z),(1.1*r,.0008,.175*r),self.dark)

    def sill(self,p,x,y,z,width,depth,thick,mat):
        r=min(depth*.25,.032,width*.19)
        lip=min(thick*.14,.003)
        w=width*.5
        d=depth*.5
        p.press([(z-thick*.5,x,y,w-lip,d-lip,r-lip),
                 (z-thick*.5+lip,x,y,w,d,r),
                 (z+thick*.5-lip,x,y,w,d,r),
                 (z+thick*.5,x,y,w-lip,d-lip,r-lip)],mat,steps=4)

    def sconce(self,p,x,y,z,side=-1):
        # A fluted bracket, a stepped shade and a ring under the opal glass.
        p.roll((x,y,z+.271),(0,side,0),[(0,.116),(.026,.117),(.037,.099),(.041,.061)],self.dark,24,True)
        p.sweep([(x,y+side*.033,z+.271),(x,y+side*.23,z+.271),
                 (x,y+side*.271,z+.252),(x,y+side*.287,z+.207),(x,y+side*.287,z+.161)],.017,self.brass,12)
        c=y+side*.287
        p.turned((x,c,z),[(.174,.024),(.179,.031),(.178,.045),(.113,.087),
                        (.089,.125),(.054,.138),(.052,.163),(.039,.184)],self.green,36)
        p.turned((x,c,z),[(.173,.022),(.181,.024),(.181,.031),(.173,.032)],self.brass,36)
        p.turned((x,c,z),[(.045,-.016),(.098,-.006),(.134,.011),(.141,.022)],self.lit,32)
