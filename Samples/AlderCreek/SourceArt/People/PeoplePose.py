"""Hand-directed pose authoring and the original Alder Creek action clips."""

import math

import bpy
from mathutils import Quaternion, Vector


FPS = 30
CLIPS = {"Idle": 60, "WalkInPlace": 36, "ServeTray": 60, "FramePhotograph": 60, "Welcome": 60}


def reset_pose(rig):
    for bone in rig.pose.bones:
        bone.location = (0, 0, 0)
        bone.rotation_quaternion = (1, 0, 0, 0)
        bone.scale = (1, 1, 1)
    bpy.context.view_layer.update()


def aim(bone, direction, roll=0.0):
    direction = direction.normalized()
    matrix = bone.matrix.copy()
    forwards = (bone.tail - bone.head).normalized()
    rotation = forwards.rotation_difference(direction)
    if roll:
        rotation = Quaternion(direction, roll) @ rotation
    result = (rotation.to_matrix() @ matrix.to_3x3()).to_4x4()
    result.translation = matrix.translation
    bone.matrix = result
    bpy.context.view_layer.update()


def bend_chain(upper, lower, destination, pole):
    center = upper.head.copy()
    distance_vector = destination - center
    unit = distance_vector.normalized()
    a, b = upper.length, lower.length
    distance = max(abs(a - b) + 0.001, min(distance_vector.length, a + b - 0.001))
    projected = (a * a - b * b + distance * distance) / (2 * distance)
    perpendicular = (pole - unit * pole.dot(unit)).normalized()
    elbow = center + unit * projected + perpendicular * math.sqrt(max(0, a * a - projected * projected))
    aim(upper, elbow - center)
    aim(lower, center + unit * distance - lower.head)


def curl_fingers(rig, side, strength):
    for finger in ("index", "middle", "ring", "pinky", "thumb"):
        for part in range(1, 4):
            bone = rig.pose.bones.get(f"{finger}_{part:02}_{side}")
            if bone:
                amount = strength * (0.32 if finger == "thumb" else 1.0) * (0.8 if part == 1 else 1.0)
                bone.rotation_quaternion = Quaternion((1, 0, 0), amount)


def arm(rig, side, wrist, fingers, roll=0.0, curl=0.0, tuck=0.0):
    suffix = "_" + side
    sign = 1 if side == "l" else -1
    upper = rig.pose.bones["upperarm" + suffix]
    lower = rig.pose.bones["lowerarm" + suffix]
    bend_chain(upper, lower, wrist, Vector((sign * (0.73 - 0.50 * tuck), 0.53 - 0.12 * tuck, -0.47 - 0.65 * tuck)))
    aim(rig.pose.bones["hand" + suffix], Vector(fingers), roll)
    curl_fingers(rig, side, curl)


def level_held_prop(rig):
    rotation = rig.get("RoleGripRotation")
    if rotation is None:
        return
    hand = rig.pose.bones["hand_r"]
    matrix = Quaternion(rotation).to_matrix().to_4x4()
    matrix.translation = hand.head
    hand.matrix = matrix
    bpy.context.view_layer.update()


def leg(rig, side, phase, strength, offset=0.0, width=0.92):
    suffix = "_" + side
    upper = rig.pose.bones["thigh" + suffix]
    lower = rig.pose.bones["calf" + suffix]
    foot = rig.pose.bones["foot" + suffix]
    rest = foot.bone.head_local
    stride = math.cos(phase) * strength
    lift = max(0.0, math.sin(phase)) ** 1.4 * strength * 0.44
    target = Vector((rest.x * width, rest.y + stride + offset, rest.z + lift - 0.001))
    bend_chain(upper, lower, target, Vector((0, -1, 0)))
    foot_direction = foot.bone.tail_local - foot.bone.head_local
    foot_direction.rotate(Quaternion((1, 0, 0), math.sin(phase) * strength * 1.1))
    aim(foot, foot_direction)


def pose_character(rig, person, clip, progress):
    reset_pose(rig)
    root, hips, chest, head = (rig.pose.bones[name] for name in ("Root", "pelvis", "spine_03", "head"))
    cycle = progress * math.tau
    breathe = math.sin(cycle)
    is_walk = clip == "WalkInPlace"
    weight_shift = (0.038 + 0.008 * breathe) if person == "Tess" and not is_walk else 0.0
    bob = (0.019 - abs(math.cos(cycle)) * 0.017) if is_walk else 0.003 * breathe
    root.location = root.bone.matrix_local.to_3x3().inverted() @ Vector((weight_shift, 0, bob))
    if is_walk:
        hips.rotation_quaternion = Quaternion((0, 1, 0), 0.07 * math.cos(cycle))
    elif person == "Tess":
        hips.rotation_quaternion = Quaternion((0.0, 0.82, 0.57), -0.113)
    chest.rotation_quaternion = Quaternion((0, 1, 0), -0.035 + (0.07 * math.cos(cycle) if is_walk else 0.014 * breathe))
    head.rotation_quaternion = Quaternion((0.22, 0.90, 0.22), 0.065 + 0.038 * breathe)
    bpy.context.view_layer.update()
    stride = {"Nora": 0.18, "June": 0.19, "Tess": 0.12}[person] if is_walk else 0.0
    if person == "Tess" and not is_walk:
        leg(rig, "l", cycle, stride, 0.043, 0.88)
        leg(rig, "r", cycle + math.pi, stride, -0.10, 0.79)
    else:
        leg(rig, "l", cycle, stride)
        leg(rig, "r", cycle + math.pi, stride)
    shoulders = (rig.pose.bones["upperarm_l"].head.z + rig.pose.bones["upperarm_r"].head.z) / 2
    eyes = head.bone.tail_local.z - 0.083
    action_blend = math.sin(math.pi * progress) ** 2
    swing = math.cos(cycle) if is_walk else 0.0

    if person == "Nora":
        reach = action_blend if clip == "ServeTray" else 0.0
        y = -0.329 - 0.11 * reach
        z = shoulders - 0.226 - 0.035 * reach + bob
        arm(rig, "r", Vector((-0.129, y, z)), (0.14, -1, 0.15), -0.95, 0.10)
        arm(rig, "l", Vector((0.130, y + 0.006, z + 0.002)), (-0.14, -1, 0.15), 0.97, 0.10)
        level_held_prop(rig)
        if reach:
            aim(head, Vector((0.04, -0.12 * reach, 1)))
    elif person == "June":
        raise_lens = action_blend if clip == "FramePhotograph" else 0.0
        y = -0.342 + 0.239 * raise_lens
        z = (1 - raise_lens) * (shoulders - 0.215) + raise_lens * (eyes - 0.071) + bob
        arm(rig, "r", Vector((-0.105, y, z)), (0.34, -1, 0.35), -0.26, 0.44, raise_lens)
        arm(rig, "l", Vector((0.087, y - 0.064, z - 0.031 + 0.026 * raise_lens)), (-0.78, -0.9, 0.19), 0.38, 0.43, raise_lens)
        level_held_prop(rig)
        if raise_lens:
            aim(head, Vector((-0.04 * raise_lens, -0.085 * raise_lens, 1)))
    else:
        wave = action_blend if clip == "Welcome" else 0.0
        turn = math.sin(5 * math.pi * progress)
        right_wrist = Vector((-0.200 - 0.110 * wave, -0.127 - 0.055 * wave + 0.126 * swing,
                              shoulders - 0.455 + 0.471 * wave + 0.039 * wave * turn))
        fingers = (-0.06 - 0.40 * wave * turn, -0.09 - 0.22 * wave, -1 + 1.98 * wave)
        arm(rig, "r", right_wrist, fingers, -0.52 * wave, 0.23 * (1 - wave))
        left_wrist = Vector((0.201, -0.100 - 0.10 * swing - 0.049 * wave, shoulders - 0.428 + 0.03 * wave))
        arm(rig, "l", left_wrist, (0.08, -0.22, -1), 0.0, 0.22)
        if wave:
            aim(head, Vector((-0.12 * wave, 0, 1)))


def author_actions(rig, person, role_clip):
    scene = bpy.context.scene
    scene.render.fps = FPS
    rig.animation_data_create()
    rig.animation_data.use_nla = False
    actions = {}
    for name in ("Idle", "WalkInPlace", role_clip):
        action = bpy.data.actions.new(name)
        action.use_fake_user = True
        rig.animation_data.action = action
        duration = CLIPS[name]
        for frame in range(duration + 1):
            scene.frame_set(frame)
            pose_character(rig, person, name, frame / duration)
            for bone in rig.pose.bones:
                bone.keyframe_insert("rotation_quaternion", frame=frame, group=bone.name)
            rig.pose.bones["Root"].keyframe_insert("location", frame=frame, group="Root")
        for layer in action.layers:
            for strip in layer.strips:
                for bag in strip.channelbags:
                    for curve in bag.fcurves:
                        for key in curve.keyframe_points:
                            key.interpolation = "LINEAR"
        actions[name] = action
        slot = rig.animation_data.action_slot
        rig.animation_data.action = None
        track = rig.animation_data.nla_tracks.new()
        track.name = name
        strip = track.strips.new(name, 0, action)
        strip.action_slot = slot
        track.mute = True
    rig.animation_data.action = actions["Idle"]
    scene.frame_start, scene.frame_end = 0, CLIPS["Idle"]
    scene.frame_set(0)
    return actions
