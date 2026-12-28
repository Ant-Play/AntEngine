"""Encode the verified 30 Hz frame sequence without overlays, retiming or sound."""
from pathlib import Path
import bpy,json,sys

base=Path(sys.argv[sys.argv.index('--')+1]).resolve()
files=json.loads((base/'frames.json').read_bytes())
assert len(files)==432 and len(set(files))==432
bpy.ops.wm.read_factory_settings(use_empty=True)
s=bpy.context.scene
s.view_settings.view_transform='Standard'
s.view_settings.look='None'
s.render.fps=30
s.render.fps_base=1
s.render.resolution_x=1920
s.render.resolution_y=1080
s.render.resolution_percentage=100
s.render.use_sequencer=True
s.render.dither_intensity=0
sequencer=s.sequence_editor_create()
track=sequencer.strips.new_image('Game',str(base/files[0]),channel=1,frame_start=1)
for file in files[1:]:
    track.elements.append(file)
track.frame_final_duration=len(files)
s.frame_start=1
s.frame_end=len(files)
s.render.image_settings.media_type='VIDEO'
s.render.image_settings.file_format='FFMPEG'
video=s.render.ffmpeg
video.format='MPEG4'
video.codec='H264'
video.constant_rate_factor='HIGH'
video.ffmpeg_preset='GOOD'
video.gopsize=18
video.audio_codec='NONE'
s.render.filepath=str(base.parent/'Redbird-R18.mp4')
s.render.use_file_extension=False
bpy.ops.render.render(animation=True)
review=sequencer.strips.new_movie('Review',s.render.filepath,channel=3,frame_start=1)
if review.frame_duration!=len(files):
    raise ValueError('Incomplete sequence')
s.render.image_settings.media_type='IMAGE'
s.render.image_settings.file_format='PNG'
for n in [1,69,130,218,390,432]:
    s.frame_set(n)
    s.render.filepath=str(base/('decoded-'+str(n)+'.png'))
    bpy.ops.render.render(write_still=True)
(base.parent/'decoded.json').write_text(json.dumps(dict(frames=len(files),fps=30,seconds=len(files)/30,
    verified=[1,69,130,218,390,432],source='AntRuntime D3D12 1920x1080 fixed simulation steps 2:1',audio=False)))
