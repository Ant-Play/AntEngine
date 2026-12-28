"""Complete undefined Blender corner tangents on UV-degenerate bevels before publishing a GLB."""

import json
import struct

import numpy as np


def complete_frames(path):
    data=bytearray(path.read_bytes())
    json_size=struct.unpack_from("<I",data,12)[0]
    doc=json.loads(data[20:20+json_size])
    binary_offset=28+json_size

    def accessor(i):
        a=doc["accessors"][i]; view=doc["bufferViews"][a["bufferView"]]
        width={"SCALAR":1,"VEC2":2,"VEC3":3,"VEC4":4}[a["type"]]
        dtype=np.dtype({5121:"u1",5123:"<u2",5125:"<u4",5126:"<f4"}[a["componentType"]])
        offset=binary_offset+view.get("byteOffset",0)+a.get("byteOffset",0)
        return np.ndarray((a["count"],width),dtype,buffer=data,offset=offset,
                          strides=(view.get("byteStride",width*dtype.itemsize),dtype.itemsize))

    streams={}
    for mesh in doc.get("meshes",[]):
        for prim in mesh["primitives"]:
            attrs=prim["attributes"]
            if "TANGENT" not in attrs: continue
            ids=(attrs["POSITION"],attrs["NORMAL"],attrs["TANGENT"],attrs.get("TEXCOORD_0"))
            indices=accessor(prim["indices"]).ravel() if "indices" in prim else np.arange(doc["accessors"][ids[0]]["count"])
            streams.setdefault(ids,[]).append(indices)
    repaired=0; uv_frames=0; geometric_frames=0
    for (position_id,normal_id,tangent_id,uv_id),index_lists in streams.items():
        packed=accessor(tangent_id)
        normals=accessor(normal_id).astype(float)
        tangent=packed[:,:3].astype(float)
        if not np.isfinite(packed).all() or not np.all(np.abs(packed[:,3])==1):
            raise ValueError("GLB tangent contains a nonfinite value or an invalid orientation")
        lengths=np.linalg.norm(normals,axis=1)
        if not np.isfinite(lengths).all() or np.any(lengths<1e-6):
            raise ValueError("Cannot complete a tangent frame without a finite normal")
        normals/=lengths[:,None]
        tangent-=normals*np.sum(normals*tangent,axis=1)[:,None]
        bad=np.linalg.norm(tangent,axis=1)<1e-6
        if not bad.any(): continue
        repaired+=int(bad.sum())
        triangles=np.concatenate(index_lists).reshape(-1,3)
        triangles=triangles[bad[triangles].any(axis=1)]
        coords=accessor(position_id).astype(float)[triangles]
        e1,e2=coords[:,1]-coords[:,0],coords[:,2]-coords[:,0]
        area=np.linalg.norm(np.cross(e1,e2),axis=1)
        hints=np.zeros_like(normals); bitangents=np.zeros_like(normals)
        if uv_id is not None:
            uv=accessor(uv_id).astype(float)[triangles]
            d1,d2=uv[:,1]-uv[:,0],uv[:,2]-uv[:,0]
            det=d1[:,0]*d2[:,1]-d2[:,0]*d1[:,1]
            usable=(np.abs(det)>1e-14)&(area>1e-14)
            weight=(area[usable]/det[usable])[:,None]
            du=(e1[usable]*d2[usable,1:2]-e2[usable]*d1[usable,1:2])*weight
            dv=(e2[usable]*d1[usable,0:1]-e1[usable]*d2[usable,0:1])*weight
            for corner in triangles[usable].T:
                np.add.at(hints,corner,du); np.add.at(bitangents,corner,dv)
        # Preserve an authored UV direction whenever the adjacent finite-area triangles define one.
        hints-=normals*np.sum(normals*hints,axis=1)[:,None]
        norms=np.linalg.norm(hints,axis=1)
        from_uv=bad&(norms>1e-12)
        if from_uv.any():
            resolved=hints[from_uv]/norms[from_uv,None]
            packed[from_uv,:3]=resolved
            # glTF stores top-down texture V. A +green tangent-space normal points
            # towards the source UV's up direction, the negative exported dP/dV.
            orientation=np.sum(np.cross(normals[from_uv],resolved)*(-bitangents[from_uv]),axis=1)
            packed[from_uv,3]=np.where(orientation<0,-1,1)
            uv_frames+=int(from_uv.sum())
        remaining=bad&~from_uv
        if remaining.any():
            # A collapsed UV chart has no texture gradient. Choose a repeatable tangent in the
            # geometric normal plane and keep Blender's original handedness on that corner.
            n=normals[remaining]
            least_parallel=np.eye(3)[np.argmin(np.abs(n),axis=1)]
            resolved=np.cross(least_parallel,n)
            packed[remaining,:3]=resolved/np.linalg.norm(resolved,axis=1)[:,None]
            geometric_frames+=int(remaining.sum())
    if repaired: path.write_bytes(data)
    return {"Completed":repaired,"FromAdjacentUVs":uv_frames,"UndefinedUVBasis":geometric_frames}
