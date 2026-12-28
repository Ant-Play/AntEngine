"""Analytic two-bone stepping in the player's forward direction (-Y in Blender)."""
import bpy
import math
from mathutils import Vector, Quaternion
from ResidentFeatures import smooth
from PeoplePose import bend_chain


def plan(person,speed=1.05):
    # The contact patch moves backwards in local space at exactly route speed.
    # Roll about the ball of the shoe on push-off, then swing to heel contact.
    pose=person.rig.pose.bones
    sole=person.parts['leather-footwear'].data
    half_cycle=18/30
    stride=speed*half_cycle
    trajectories={}
    for side,sign in [('l',1),('r',-1)]:
        foot=pose['foot_'+side]
        ankle=foot.bone.head_local
        shoe=[v.co-ankle for v in sole.vertices if v.co.x*sign>0 and v.co.z<ankle.z]
        steps=[]
        for key in range(36):
            u=((key+(18 if sign>0 else 0))%36)/18
            if u<=1:
                pitch=-.18*(1-smooth(0,.18,u))+.39*smooth(.73,1,u)
                along=stride*(u-.5)
                lift=0.
            else:
                s=u-1
                pitch=.39-.57*smooth(.17,.89,s)+.076*math.sin(math.tau*s)
                along=stride*(.5+s-2*smooth(0,1,s))
                lift=.080*math.sin(math.pi*s)**1.5
            rotation=Quaternion((1,0,0),pitch)
            support=min((rotation@q).z for q in shoe)
            # Pivot about the heel or the toe, keeping the planted point fixed.
            anchor=min(shoe,key=lambda q:(rotation@q).z)
            point=Vector((sign*.094,ankle.y+.051+along+anchor.y-(rotation@anchor).y,lift-support))
            steps.append((point,rotation,along,lift))
        trajectories[side]=steps
    return trajectories


def step(person,targets,key):
    p=person.rig.pose.bones
    root=p['Root']
    convert=root.bone.matrix_local.to_3x3().inverted()
    root.location=(0,0,0)
    bpy.context.view_layer.update()
    limit=0.
    legs=[]
    for side in ('l','r'):
        upper,lower,foot=(p[b+'_'+side]for b in ('thigh','calf','foot'))
        target,rot,_,_=targets[side][key%36]
        # Keep some bend in both knees; don't let an unreachable swing pull
        # the planted foot off the ground. The ankle follows the sole profile.
        d=target-upper.head
        limit=min(limit,d.z+math.sqrt((upper.length+lower.length-.004)**2-d.x**2-d.y**2))
        legs.append((upper,lower,foot,target,rot))
    bob=-.052-.019*math.cos(math.tau*(key+1)/18)
    height=min(bob,limit)
    root.location=convert@Vector((0,0,height))
    bpy.context.view_layer.update()
    for upper,lower,foot,target,rot in legs:
        bend_chain(upper,lower,target,Vector((0,-1,0)))
        orient=(rot@foot.bone.matrix_local.to_quaternion()).to_matrix().to_4x4()
        orient.translation=foot.head.copy()
        foot.matrix=orient
        for bone in (upper,lower,foot):
            bone.keyframe_insert('rotation_quaternion',frame=key,group=bone.name)
    bpy.context.view_layer.update()
    mesh=person.parts['leather-footwear'].evaluated_get(bpy.context.evaluated_depsgraph_get()).data
    ground=min(v.co.z for v in mesh.vertices)
    root.location=convert@Vector((0,0,height-ground))
    root.keyframe_insert('location',frame=key,group=root.name)
    bpy.context.view_layer.update()
    return height-ground

