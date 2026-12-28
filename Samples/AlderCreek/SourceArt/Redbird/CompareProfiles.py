"""Verify a controlled GPU comparison with seven serialized response weights at zero."""
from pathlib import Path
import json,sys
from Revision import read,digest,sample
sys.path.insert(0,str(sample))
from VerifyTown import ppm

def compare(work):
    left=work/'without/Stage'
    right=work/'delivery/PortableStage'
    shader='Shaders/AntBuiltin.ashlib'
    assert digest(left/shader)==digest(right/shader)
    assert digest(left/'AntRuntime.exe')==digest(right/'AntRuntime.exe')
    def listing(stage):
        return {a['LogicalPath']:a['File']['Sha256']for a in read(stage/'Manifest.json')['Assets']}
    original,new=listing(left),listing(right)
    assert original.keys()==new.keys()
    differences=[k for k in original if original[k]!=new[k]]
    changed=read(work/'without/off.json')['materials']
    assert sorted(differences)==sorted('asset://Game/Imported/Nora/'+k for k in changed)
    assert len(differences)==7
    dirs=[work/'screens'/p/'nora' for p in ('without','delivered')]
    meta=[read(d/'captures.json')for d in dirs]
    assert all(meta[0][k]==meta[1][k]for k in ('route','actor','preset','player'))
    pixels=[]
    for d,m,stage in zip(dirs,meta,[left,right]):
        assert m['source']==digest(stage/'Manifest.json')
        shot=m['shots']['front']
        assert shot['tick']==449 and shot['clip']=='Idle'
        path=d/shot['file']
        assert digest(path)==shot['sha256']
        w,h,p=ppm(path)
        assert (w,h)==(1920,1080)
        pixels.append(p)
    def region(x,y,w,h):
        diff=[]
        for v in range(y,y+h):
            i=3*(1920*v+x)
            diff.extend(abs(j-k)for j,k in zip(pixels[0][i:i+3*w],pixels[1][i:i+3*w]))
        return {'rect':[x,y,w,h],'meanAbs8bit':round(sum(diff)/len(diff),4),
            'maxAbs8bit':max(diff),'fractionOver3':round(sum(t>3 for t in diff)/len(diff),6)}
    # Fixed regions on the exported portrait cameras. A stationary background provides a noise control.
    values={'forehead':region(910,300,118,94),'hair':region(894,143,183,63),
            'leftEye':region(844,465,77,37),'rightEye':region(1040,465,78,37),
            'face':region(856,339,238,351),'control':region(237,368,187,164)}
    if max(values[t]['meanAbs8bit'] for t in ('hair','forehead','face'))<=values['control']['meanAbs8bit']+.25:
        raise ValueError(('No measurable response beyond control',values))
    # Small smooth regions crossing the old shadow-lookup cutoff. A discontinuity
    # here produces a long, high-contrast contour while the light stays occluded.
    # Bind these bounds to this route, not to arbitrary faces or camera offsets.
    def jumps(image,x,y,width,height):
        return sum(max(abs(image[i+c]-image[i-3+c])for c in range(3))>12
            for row in range(y,y+height)
            for i in range(3*(1920*row+x),3*(1920*row+x+width),3))
    continuity={}
    if meta[0]['route']=='80832f4b8f343ac46b1e05458f30e3c66b7cf343447f35de6dc87cfd9f0c6a93':
        for key,rect in [('neck',(836,837,221,53)),('cheek',(783,523,83,100))]:
            off,on=(jumps(buf,*rect)for buf in pixels)
            if on>off+max(8,rect[2]*rect[3]//500):
                raise ValueError(('Abrupt occluded backlighting',key,off,on))
            continuity[key]=dict(rect=rect,adjacentJumpsOver12=[off,on])
    return dict(profileOff=digest(left/'Manifest.json'),profileOn=digest(right/'Manifest.json'),
        shadowContinuity=continuity,shader=digest(right/shader),changedMaterials=differences,route=meta[0]['route'],regions=values)

if __name__=='__main__':
    root=Path(sys.argv[1])
    data=compare(root)
    (root/'checked/profile-diff.json').write_text(json.dumps(data,indent=2),encoding='utf8')
    print(data['regions'])
