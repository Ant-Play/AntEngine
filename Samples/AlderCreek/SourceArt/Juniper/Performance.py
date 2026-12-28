"""Bake facial controls, hand contact and service beats into the exported skin."""
from pathlib import Path
from math import sin,cos,pi,tau,exp,atan2
import bpy
from mathutils import Vector,Matrix,Quaternion
from PeopleMesh import select
from PeoplePose import bend_chain
from Grip import frame as basis_frame
from ResidentFeatures import smooth
from PortraitSculpt import MOUTH
from PrepareArt import write_json
import Service
import FootPlant

FACIAL = ('jaw','smile_l','smile_r','brow_l','brow_r')


def install(person):
    rig=person.rig
    select(rig)
    bpy.ops.object.mode_set(mode='EDIT')
    bones=rig.data.edit_bones
    eye=person.centers['l']
    for key in (*FACIAL,*(('service_tray',) if person.name=='Nora' else ())):
        if key in bones:raise ValueError(key)
        b=bones.new(key)
        if key=='service_tray':
            b.parent=bones['Root']
            b.head=Service.HOME
        else:
            b.parent=bones['head']
            sign=1 if key.endswith('l') else -1
            if key=='jaw':b.head=(0,eye.y+.049,eye.z-.019)
            elif key.startswith('smile'):b.head=(.021*sign,eye.y-.019,eye.z-MOUTH[person.name])
            else:b.head=(eye.x*sign,eye.y-.012,eye.z+.017)
        b.tail=b.head+Vector((0,.015,0));b.roll=0
    bpy.ops.object.mode_set(mode='OBJECT')
    if person.name=='Nora':Service.rebuild(person)
    assert len(rig.data.bones)<=63
    # Split only existing head influence. Retain original eyelid and neck weights.
    for key in ('skin','eyebrows','brow-fibers','brow-grain'):
        if key not in person.parts:continue
        part=person.parts[key]
        head=part.vertex_groups['head']
        targets={k:part.vertex_groups.new(name=k) for k in FACIAL}
        for v in part.data.vertices:
            p=v.co; h=p.z-eye.z; x=abs(p.x)
            if not (-.137<h<.058 and x<.083 and p.y<eye.y+.056):continue
            available=next((i.weight for i in v.groups if i.group==head.index),0)
            if available<.001:continue
            side='l' if p.x>0 else 'r'
            mouth=h+MOUTH[person.name]-.002*(x/.026)**2
            face=1-smooth(.009,.055,p.y-eye.y)
            jaw=(1-smooth(-.006,.002,mouth))*(1-smooth(.03,.067,x))*.92*face
            smile=(.82*exp(-((x-.020)/.011)**2-(mouth/.008)**2)+.18*exp(-((x-.034)/.017)**2-((h+.038)/.021)**2))*face
            brow=(1-smooth(.016,.033,abs(x-eye.x)))*smooth(.005,.014,h)*(1-smooth(.024,.048,h))*face*.91
            if key!='skin':brow=.91
            if max(jaw,smile,brow)<.001:continue
            # The wrist and jaw operate on disjoint islands, and the jaw and lip
            # corner share the available weight to avoid collapsing the mouth.
            additions={'jaw':jaw*(1-smile),'smile_'+side:smile,'brow_'+side:brow}
            retained=sum(1 for g in v.groups if g.group!=head.index and g.weight>.0001)
            extras=sorted([(a,k) for k,a in additions.items() if a>.00025],reverse=True)[:max(0,3-retained)]
            share=sum(a for a,k in extras)
            head.add([v.index],available*(1-min(share,1)),'REPLACE')
            for a,k in extras:targets[k].add([v.index],a*available/max(share,1),'REPLACE')


def smile(person,clip,t,frame):
    p=person.rig.pose.bones
    walk=clip=='WalkInPlace'; talk=clip=='Talk'
    progress=sin(pi*t)**2
    beat=sin(2*pi*t)**2
    happy=progress*(.21 if walk else .47 if clip=='Idle' else .94)
    if talk:happy=progress*(.75+.23*sin(3*tau*t))
    speech=0
    if talk:
        for when,width,gain in ((.12,.049,.66),(.202,.05,.39),(.32,.042,.88),(.47,.06,.69),
            (.559,.044,.31),(.688,.058,.79),(.756,.031,.21),(.839,.063,.66)):
            speech+=gain*exp(-((t-when)/width)**2)
        speech*=smooth(.01,.08,t)*(1-smooth(.91,.996,t))
    jaw=p['jaw']
    jaw.rotation_mode='QUATERNION'
    jaw.rotation_quaternion=Quaternion((1,0,0),.006*progress + .007*happy+.061*speech)
    jaw.keyframe_insert('rotation_quaternion',frame=frame,group=jaw.name)
    for sign,side in ((1,'l'),(-1,'r')):
        inc=happy*(1+sign*.105)
        cheek=p['smile_'+side]
        cheek.location=(sign*(.00265*inc-.00096*speech),.0019*inc,.00335*inc-.0005*speech)
        brow=p['brow_'+side]
        height=.00155*happy+.00065*beat*(1+.39*sign)+speech*.0011
        if clip=='FramePhotograph' and side=='r':height-=progress*.00328
        brow.location=(.00043*sign*progress,0,height)
        for bone in (cheek,brow):bone.keyframe_insert('location',frame=frame,group=bone.name)
        if not walk:
            b=p['blink_'+side]
            close=0
            beats=[.315,.818]if clip=='ServeTray'else[.63 if talk else {'Nora':.716,'June':.66,'Tess':.56}[person.name]]
            for mid in beats:
                n=frame/30-mid*(5 if clip=='ServeTray'else 2)-(.009 if sign>0 else 0)
                close=max(close,smooth(-.094,0,n)*(1-smooth(.027,.161,n)))
            b.location=(0,-.00205*close,-{'Nora':.0105,'June':.0095,'Tess':.0116}[person.name]*close)
            b.keyframe_insert('location',frame=frame,group=b.name)
        if talk or clip=='ServeTray':
            gaze=p['gaze_'+side]
            down=smooth(.053,.159,t)*(1-smooth(.383,.493,t))+.6*smooth(.64,.744,t)*(1-smooth(.82,.905,t)) if not talk else 0
            gaze.rotation_mode='QUATERNION'
            gaze.rotation_quaternion=Quaternion((0,0,1),-sign*(.024+.031*down)+.032*sin(tau*t*2)*progress) @ Quaternion(
                (1,0,0),.162*down-.013*happy)
            gaze.keyframe_insert('rotation_quaternion',frame=frame,group=gaze.name)


def key_pose(pose,frame,last):
    for bone in pose:
        q=bone.rotation_quaternion
        if bone.name in last and last[bone.name].dot(q)<0:q.negate()
        last[bone.name]=q.copy()
        for channel in ('rotation_quaternion','location'):
            bone.keyframe_insert(channel,frame=frame,group=bone.name)


def current(anim,strip):
    anim.action=strip.action
    anim.action_slot=strip.action_slot


def new_track(anim,name,action):
    anim.action=action
    slot=anim.action_slot
    anim.action=None
    track=anim.nla_tracks.new();track.name=name
    strip=track.strips.new(name,0,action)
    strip.action_slot=slot
    track.mute=True
    return strip


def hold(person,target,hand_rot,home_hands,clear=0,withdraw=0):
    p=person.rig.pose.bones
    residual=[]
    for side,sign in [('l',1),('r',-1)]:
        goal=target+home_hands[side]-Service.HOME
        # Keep palms under the two raised handles during transport and set-down.
        # On release the wrists clear the rail horizontally before lifting.
        goal.x+=sign*((.123 if side=='l' else .116)+.085*clear-.122*withdraw)
        goal.y+=.01+.174*withdraw
        goal.z+=.0495+.149*withdraw
        arm,forearm=p['upperarm_'+side],p['lowerarm_'+side]
        bend_chain(arm,forearm,goal,Vector((.66*sign,.36,-.82)))
        hand=p['hand_'+side]
        rot=(Matrix.Rotation(sign*.50,4,'Z')@hand_rot[side]).to_quaternion()
        root=lambda finger:p[finger+'_01_'+side].bone.head_local
        axis=(root('middle')+root('ring'))*.5-hand.bone.head_local
        natural=basis_frame(axis,root('index')-root('pinky'))
        fore=(forearm.tail-forearm.head).normalized()
        # Relax the unloaded palm down and in, keeping the wrist aligned with
        # the forearm. Roll the forearm itself so the wrist skin does not twist.
        if withdraw>0:
            direction=fore.lerp(Vector((-.35*sign,-.8,-.42)),.56).normalized()
            free=basis_frame(direction,Vector((-.33*sign,-.46,.86)))@natural.inverted()@hand.bone.matrix_local.to_quaternion()
            rot=rot.slerp(free,smooth(.13,.994,withdraw))
        goal_delta=rot@hand.bone.matrix_local.to_quaternion().inverted()
        forearm_target=(goal_delta@forearm.bone.matrix_local.to_quaternion()).to_matrix()
        old=forearm.matrix.copy()
        ref=old.to_3x3().col[0].normalized()
        axis_x=forearm_target.col[0]-fore*fore.dot(forearm_target.col[0])
        if axis_x.length>.13:
            axis_x.normalize()
            twist=atan2(fore.dot(ref.cross(axis_x)),ref.dot(axis_x))
            updated=Matrix.Rotation(.66*twist,4,fore)@old
            updated.translation=old.translation
            forearm.matrix=updated
            bpy.context.view_layer.update()
        world=rot.to_matrix().to_4x4()
        world.translation=hand.head.copy();hand.matrix=world
        if withdraw>0:
            for i,finger in enumerate(('index','middle','ring','pinky','thumb')):
                for part in (1,2,3):
                    bone=p[f'{finger}_{part:02}_{side}']
                    curl=(.124+.039*i)*(.64 if part==1 else 1)*withdraw
                    bone.rotation_quaternion=bone.rotation_quaternion@Quaternion((1,0,0),curl)
        residual.append((hand.head-goal).length)
    bpy.context.view_layer.update()
    return max(residual)


def place(person,frame,hand_rot,home_hands):
    rig=person.rig
    p=rig.pose.bones
    t=frame/150
    # The three overlaps are intentional. Brace before extending and look up
    # during the pause, while the carrier remains independently fixed in world.
    lean=smooth(.07,.298,t)*(1-smooth(.378,.518,t)) + smooth(.536,.661,t)*(1-smooth(.862,.987,t))
    reach=smooth(.062,.272,t)*(1-smooth(.805,.97,t))
    lower=smooth(.114,.319,t)*(1-smooth(.743,.913,t))
    final=smooth(.293,.366,t)*(1-smooth(.684,.755,t))
    withdraw=smooth(.374,.521,t)*(1-smooth(.529,.676,t))
    clear=smooth(.365,.409,t)*(1-smooth(.639,.68,t))
    target=Service.HOME.lerp(Service.TABLE,reach)
    target.z=Service.HOME.z-.008*sin(pi*reach)-(.211*lower)-(.078*final)
    if final>=.99999:target=Service.TABLE.copy()
    head=p['head'];chest=p['spine_01']
    # Anchor the two feet. Lean through the spine before solving each elbow.
    p['Root'].location=(0,0,0)
    bpy.context.view_layer.update()
    start=chest.matrix.copy()
    bend=Matrix.Rotation(.668*lean,4,'X') @ start
    bend.translation=start.translation
    chest.matrix=bend
    bpy.context.view_layer.update()
    rotation=Matrix.Rotation(-.346*lean+.026*sin(tau*t*2),4,'X') @ head.matrix
    rotation.translation=head.head.copy();head.matrix=rotation
    bpy.context.view_layer.update()
    residual=hold(person,target,hand_rot,home_hands,clear,withdraw)
    b=p['service_tray']
    b.matrix=Matrix.Translation(target-Service.HOME)@b.bone.matrix_local
    bpy.context.view_layer.update()
    return residual,list(target)


def animate(person,work):
    install(person)
    rig=person.rig
    anim=rig.animation_data
    anim.use_nla=False
    p=rig.pose.bones
    scene=bpy.context.scene
    tracks={tr.name:tr for tr in anim.nla_tracks}
    def use(name):current(anim,tracks[name].strips[0])
    use('Idle')
    scene.frame_set(0)
    idle_pose={b.name:b.matrix_basis.copy()for b in p}
    home={s:p['hand_'+s].head.copy() for s in ('l','r')}
    home_rot={s:p['hand_'+s].matrix.copy()for s in ('l','r')}
    idle=anim.action
    stride=FootPlant.plan(person)
    heights=[]
    for label,tr in tracks.items():
        strip=tr.strips[0]
        if label=='ServeTray':continue
        current(anim,strip)
        count=round(strip.action_frame_end)
        for frame in range(count+1):
            scene.frame_set(frame)
            if label=='WalkInPlace':heights.append(FootPlant.step(person,stride,frame))
            smile(person,label,frame/count,frame)
            if person.name=='Nora':
                # Both hands were solved in the original shot. Keep the carrier
                # level relative to the right-hand anchor throughout each stride.
                delta=p['hand_r'].head-home['r']
                hold(person, Service.HOME+delta,home_rot,home)
                for name in ('upperarm_l','upperarm_r','lowerarm_l','lowerarm_r','hand_l','hand_r'):
                    p[name].keyframe_insert('rotation_quaternion',frame=frame,group=name)
                tray=p['service_tray']
                tray.matrix=Matrix.Translation(delta)@tray.bone.matrix_local
                tray.keyframe_insert('location',frame=frame,group=tray.name)
                tray.keyframe_insert('rotation_quaternion',frame=frame,group=tray.name)
    print('WALK',person.name, [round(v*1000,2)for v in heights],flush=True)
    # Clone the resident's own idle shoulder rhythm for the dialogue clip.
    talk=idle.copy();talk.name='Talk';talk.use_fake_user=True
    new_track(anim,'Talk',talk)
    anim.action=talk
    for frame in range(61):
        scene.frame_set(frame)
        t=frame/60
        head=p['head']
        head.rotation_quaternion=head.rotation_quaternion @ Quaternion((0,1,0),.038*sin(tau*t)*sin(pi*t)) @ Quaternion(
            (1,0,0),.033*sin(5*pi*t)*sin(pi*t))
        head.keyframe_insert('rotation_quaternion',frame=frame,group=head.name)
        smile(person,'Talk',t,frame)
    if person.name=='Nora':
        old=tracks['ServeTray'].strips[0].action
        old.name='Retired service study'
        anim.nla_tracks.remove(tracks['ServeTray'])
        old.use_fake_user=False
        serve=bpy.data.actions.new('ServeTray')
        serve.use_fake_user=True
        anim.action=serve
        residual=[];last={};targets=[]
        for frame in range(151):
            scene.frame_set(frame)
            for b in p:b.matrix_basis=idle_pose[b.name]
            bpy.context.view_layer.update()
            gap,position=place(person,frame,home_rot,home)
            residual.append(gap);targets.append(position)
            smile(person,'ServeTray',frame/150,frame)
            key_pose(p,frame,last)
        new_track(anim,'ServeTray',serve)
        write_json(work/'wrists.json',dict(residual=residual,targets=targets))
        print('WRIST_ERROR',max(residual),flush=True)
    for tr in anim.nla_tracks:
        for layer in tr.strips[0].action.layers:
            for strip in layer.strips:
                for bag in strip.channelbags:
                    for fc in bag.fcurves:
                        for k in fc.keyframe_points:k.interpolation='LINEAR'
    anim.action=idle;scene.frame_set(0)
    bpy.context.view_layer.update()
