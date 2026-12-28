"""Pose the palms around each prop while preserving its world orientation and the original footwork."""
import bpy
from mathutils import Matrix, Quaternion, Vector
from PeoplePose import bend_chain

UP = Vector((0, 0, 1))


def frame(axis, radial):
    y = axis.normalized()
    z = y.cross(radial).normalized()
    x = y.cross(z)
    return Matrix((x,y,z)).transposed().to_quaternion()


def grip(rig, hand, side, tray):
    sign = 1 if side=='l' else -1
    b = rig.data.bones
    def root(finger):
        return b[finger+'_01_'+side].head_local
    axis = (root('middle')+root('ring'))*.5-hand.bone.head_local
    natural = frame(axis, root('index')-root('pinky'))
    if tray:
        aim = Vector((-.39*sign, -1, .119))
        across = UP.cross(aim)*sign
    elif side=='l':
        aim = Vector((-.97, -.37, .137))
        across = UP.cross(aim)
    else:
        aim = Vector((-.085, -.96, .35))
        across = UP
    delta = frame(aim, across) @ natural.inverted()
    world = delta @ hand.bone.matrix_local.to_quaternion()
    # Solve each finger in model space. Convert through its parent's target
    # deformation to local rotations. This works with mirrored bone rolls.
    locals_by_name = {}
    for index, finger in enumerate(('index','middle','ring','pinky','thumb')):
        parent = delta
        for part in range(1,4):
            name = f'{finger}_{part:02}_{side}'
            bone = b[name]
            original = bone.tail_local-bone.head_local
            if tray:
                target = Vector((-sign*(.52-.112*index), -1, (.104,.043,.016)[part-1]))
                if index==4:
                    target = Vector((sign*(.66-.096*part), -.737, (.15,.08,.056)[part-1]))
            elif side=='l':
                target = Vector((-.94,.056*index-.31,(.12,.181,.29)[part-1]))
                if index==4:
                    target = Vector((-.41,-.74,.44*part))
            elif index==4:
                target = Vector((.85,-.41,.44-.084*part))
            elif index==0:
                target = Vector(((.151,.88,.71)[part-1],(-.41,-.44,-.053)[part-1],(.91,.524,-.31)[part-1]))
            else:
                target = Vector(((.023,.79,.92)[part-1],(-.98,-.679,-.107)[part-1],.063-.059*index))
            goal = (delta @ original).rotation_difference(target.normalized()) @ delta
            basis = bone.matrix_local.to_quaternion()
            locals_by_name[name] = basis.inverted() @ parent.inverted() @ goal @ basis
            parent = goal
    return world, locals_by_name


def fit(person):
    if person.name=='Tess':
        return
    tray = person.name=='Nora'
    rig = person.rig
    pose = rig.pose.bones
    poses = {side:grip(rig,pose['hand_'+side],side,tray) for side in ('r','l')}
    right = pose['hand_r']
    # The prop is entirely hand_r weighted. Move its bind vertices by the
    # inverse rotation change so the saucers and viewfinder keep their axes.
    old = Quaternion(rig['RoleGripRotation']).to_matrix().to_4x4()
    new = poses['r'][0].to_matrix().to_4x4()
    offset = Vector((0,0,.00545)) if tray else Vector((.039,-.002,-.006))
    bind = right.bone.matrix_local
    prop = person.parts['job-prop']
    prop.data.transform(bind @ new.inverted() @ Matrix.Translation(offset) @ old @ bind.inverted())
    prop.data.update()
    if not tray:
        rangefinder(person, bind @ new.inverted(), Vector((.051,-.080,.039))+offset)
    else:
        badge = person.parts['shirt-badge']
        for v in badge.data.vertices:
            v.co.y -= .0074
    rig['RoleGripRotation'] = tuple(poses['r'][0])
    anim = rig.animation_data
    old_action = anim.action
    scene = bpy.context.scene
    for track in anim.nla_tracks:
        strip = track.strips[0]
        anim.action = strip.action
        anim.action_slot = strip.action_slot
        count = round(strip.action_frame_end)
        last = {}
        for n in range(count+1):
            scene.frame_set(n)
            # Follow the right wrist so the supporting hand does not lose
            # contact at full reach, when the elbow has almost straightened.
            delta = Vector((.254,.001,0)) if tray else Vector((.194,-.061,-.05))
            dest = right.head+delta
            bend_chain(pose['upperarm_l'],pose['lowerarm_l'],dest,Vector((.58,.44,-.74)))
            changed = ['upperarm_l','lowerarm_l']
            for side,(world,rotations) in poses.items():
                hand = pose['hand_'+side]
                m=world.to_matrix().to_4x4()
                m.translation=hand.head.copy()
                hand.matrix=m
                changed.append(hand.name)
                for name,q in rotations.items():
                    pose[name].rotation_quaternion=q
                    changed.append(name)
            for name in changed:
                bone=pose[name]
                q=bone.rotation_quaternion
                if name in last and last[name].dot(q)<0:
                    q.negate()
                last[name]=q.copy()
                bone.keyframe_insert('rotation_quaternion',frame=n,group=name)
        for layer in strip.action.layers:
            for lane in layer.strips:
                for bag in lane.channelbags:
                    for curve in bag.fcurves:
                        for point in curve.keyframe_points:
                            point.interpolation='LINEAR'
    anim.action=old_action
    scene.frame_set(0)



def rangefinder(person,to_rest,c):
    from CoachSurface import Shell
    from Coupe import typesetter
    from PeopleMesh import bind_skin
    from math import sin, cos, tau
    obj=person.parts['job-prop']
    for face in obj.data.polygons:
        if face.material_index in (0,1):
            face.use_smooth=False
    leather,metal,glass,rubber,cream=list(obj.data.materials)
    dark=person.paint('Lens interior',(.003,.004,.006),.26)
    glass.node_tree.nodes.get('Principled BSDF').inputs['Coat Weight'].default_value=1.
    glass.node_tree.nodes.get('Principled BSDF').inputs['Coat Roughness'].default_value=.057
    p=Shell('Alder 35 camera detail',person.stable+'.rangefinder',.11)
    axis=(0,-1,0)
    lens=c+Vector((.014,-.027,-.007))
    # Front retaining rings, stepped barrel, shutter, iris, lens and scalloped knurl.
    p.roll(lens,axis,[(.006,.04),(.008,.041),(.009,.04),(.013,.04),(.014,.039)],metal,48)
    p.roll(lens,axis,[(.047,.0374),(.051,.0376),(.061,.037),(.072,.033),(.074,.032),
                      (.074,.022),(.071,.021)],rubber,64)
    p.roll(lens,axis,[(.071,.0329),(.073,.033),(.0744,.0323),(.0744,.0319)],metal,64)
    p.roll(lens,axis,[(.071,.023),(.0743,.022),(.0743,.019),(.071,.018)],dark,52)
    p.roll(lens,axis,[(.071,.0181),(.072,.016),(.0727,.013),(.073,.008),(.0733,.0001)],glass,64)
    for i in range(10):
        a=i*tau/10
        def iris(u,b):
            return lens+Vector((u*cos(a+b),-.07355,-u*sin(a+b)))
        p.panel([iris(.007,0),iris(.009,-.25),iris(.016,-.11),iris(.016,.493),iris(.007,.62)],rubber)
    p.roll(lens,axis,[(.0731,.0077),(.0738,.0079)],dark,38,True)
    for i in range(88):
        a=tau*i/88
        for d,span,width,r,m in ((.019,.013,.00084,.0366,rubber),(.053,.007,.00066,.0374,metal)):
            p.roll(lens+Vector((r*cos(a),-d,r*sin(a))),axis,[(0,width),(span,width)],m,5,True)
    text=typesetter(p)
    for i,t in enumerate(('ALDER OPTICAL','50 mm   1:1.8')):
        def ring(u,v):
            angle=u/.027+(i*tau*.5)
            return lens+Vector(((.027+v)*sin(angle),-.07428,(.027+v)*cos(angle)))
        text(t,.045,ring,cream)
    text('ALDER  35',.038,lambda u,v:c+Vector((u-.031,-.0348,.045+v)),dark)
    for x in (.046,.018,-.048):
        base=c+Vector((x,.003,.0523))
        p.roll(base,(0,0,1),[(0,.0128),(.001,.0137),(.007,.0137),(.008,.0125)],metal,28,True)
        p.roll(base,(0,0,1),[(.008,.0107),(.0085,.01065)],rubber,28,True)
        for i in range(20):
            a=tau*i/20
            p.turned(base+Vector((.0137*cos(a),.0137*sin(a),.001)),[(.00067,0),(.00067,.006)],rubber,5)
    for s in (-1,1):
        p.box(c+Vector((.069*s,0,.018)),(.007,.025,.01),metal)
        p.hose([c+Vector(((.071+.006*sin(tau*i/12))*s,.0054*cos(tau*i/12),.018)) for i in range(13)],.0013,metal,6)
        for z in (-.041,.046):
            p.roll(c+Vector((.065*s,-.034,z)),axis,[(0,.002),(.001,.002)],metal,7,True)
    detail=p.finish(person.export)
    detail.data.transform(to_rest)
    detail.data.uv_layers.active.name=person.uv
    bind_skin(detail,person.rig,[{'hand_r':1.}]*len(detail.data.vertices))
