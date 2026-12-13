#!/usr/bin/env python3
"""Build the six career GLBs from CC0 HM08 geometry and its official system pack.

Usage: prepare_career_heads.py BASE_DIRECTORY SYSTEM_DIRECTORY OUTPUT_DIRECTORY.
BASE_DIRECTORY contains base.obj and the named MakeHuman macrodetails .target files.
SYSTEM_DIRECTORY contains the skins and hair directories from the official CC0 ZIP.
"""

import argparse
import io
import json
from pathlib import Path
import struct

import numpy as np
from PIL import Image


# Gender/ethnicity weights vary the anatomical topology while preserving hair binds.
ACTORS = (
    ('mira', {'african-female-young':.35,'caucasian-female-young':.65}, 'young_african_female','bob02',(61,42,30),(86,61,36),.40),
    ('jonah', {'caucasian-male-young':1.}, 'young_caucasian_male','short03',(112,76,45),(90,112,123),1.),
    ('nadia', {'asian-female-young':1.}, 'young_asian_female','bob01',(44,35,29),(66,48,29),1.),
    ('elias', {'african-male-young':1.}, 'young_african_male','afro01',(40,34,32),(62,42,27),1.),
    ('tessa', {'caucasian-female-young':1.}, 'young_caucasian_female','ponytail01',(113,50,31),(94,113,83),1.),
    ('owen', {'asian-male-young':.46,'caucasian-male-young':.54}, 'young_asian_male','short04',(56,44,37),(82,56,31),.82),
)


def obj(path):
    """Return the mesh and numbered OBJ polygon corners without dropping UV seams."""
    positions, uv, groups = [], [], {}
    group = 'default'
    for line in path.read_text().splitlines():
        parts = line.split()
        if not parts:
            continue
        key, *value = parts
        if key == 'v':
            positions.append([float(number) for number in value[:3]])
        elif key == 'vt':
            uv.append([float(number) for number in value[:2]])
        elif key == 'g':
            group = value[0]
        elif key == 'f':
            groups.setdefault(group, []).append([(int(i)-1,int(j)-1) for i,j,*_ in (corner.split('/') for corner in value)])
    return np.array(positions), np.array(uv), groups


def morphed(base, weights, directory):
    result=base.copy()
    for key,strength in weights.items():
        target=np.loadtxt(directory/(key+'.target'))
        result[target[:,0].astype(int)]+=target[:,1:]*strength
    return result


def group_indices(faces):
    return sorted({vertex for face in faces for vertex,_ in face})


def proxy_positions(path, positions):
    scales=np.ones(3)
    bind=[]
    reading=False
    for line in path.read_text().splitlines():
        tokens=line.split()
        if not tokens or tokens[0].startswith('#'):
            continue
        key=tokens[0]
        if key in ['x_scale','y_scale','z_scale']:
            axis='xyz'.index(key[0]);left,right=map(int,tokens[1:3])
            scales[axis]=abs(positions[left,axis]-positions[right,axis])/float(tokens[3])
        elif key=='verts':
            reading=True
        elif reading and key.lstrip('-').isdigit():
            if len(tokens)==1:
                bind.append(positions[int(key)])
            elif len(tokens)==9:
                indices=list(map(int,tokens[:3]))
                weights=np.array(tokens[3:6],dtype=float)
                bind.append(weights@positions[indices]+np.array(tokens[6:9],dtype=float)*scales)
    return np.array(bind)


def mesh(positions,uv,polygons):
    """Compute shared smooth normals, then split individual UV-seam corners."""
    triangles=[(face[0],face[i],face[i+1]) for face in polygons for i in range(1,len(face)-1)]
    groups=np.array([[point for point,_ in face] for face in triangles])
    normals=np.zeros_like(positions)
    a,b,c=np.moveaxis(positions[groups],1,0)
    area=np.cross(b-a,c-a)
    # Polar rows and coincident OBJ corners have no surface normal. Abstract them
    # out of the triangle list before making indexed seam vertices.
    keep=np.linalg.norm(area,axis=1)>1.e-11
    triangles=[face for face,valid in zip(triangles,keep) if valid]
    groups,area=groups[keep],area[keep]
    for j in range(3):
        np.add.at(normals,groups[:,j],area)
    normals/=np.maximum(np.linalg.norm(normals,axis=1,keepdims=True),1.e-10)
    corners={}
    indices=[]
    for triangle in triangles:
        indices.extend(corners.setdefault(corner,len(corners)) for corner in triangle)
    vertex,tex=np.array(list(corners)).T
    return positions[vertex],normals[vertex],uv[tex],indices


def skin_image(image,uv,light):
    skin=Image.open(image).convert('RGB')
    if light!=1. and 'african' in image.parent.name:
        c=np.asarray(skin,dtype=float)/255.
        skin=Image.fromarray(np.uint8(np.clip(c**(.68+.32*light),0.,1.)*255.))
    elif light!=1.:
        c=np.asarray(skin,dtype=float)
        skin=Image.fromarray(np.uint8(np.clip(c*light+np.array((19.,7.,0.))*(1.-light),0.,255.)))
    w,h=skin.size
    edge=5
    xy1=np.maximum(0,(np.min(uv,axis=0)*(w,h)).astype(int)-edge)
    xy2=np.minimum((w,h),np.ceil(np.max(uv,axis=0)*(w,h)).astype(int)+edge)
    remap=(uv*(w,h)-xy1)/(xy2-xy1)
    skin=skin.crop((*xy1,*xy2))
    skin.thumbnail((768,768),Image.Resampling.LANCZOS)
    return skin,remap


def iris_texture(color):
    axis=np.linspace(-1.,1.,400)
    x,y=np.meshgrid(axis,axis)
    radius=np.sqrt(x*x+y*y)
    angle=np.arctan2(y,x)
    radial=(.15*np.sin(71.*angle+31.*radius)+.13*np.cos(163.*angle-47.*radius)+
            .10*np.sin(263.*angle+62.*radius))
    iris=np.array(color,dtype=float)*(1.+radial[:,:,None]+.15*np.exp(-((radius-.42)/.10)**2)[:,:,None])
    ring=np.exp(-((radius-.93)/.048)**2)*.44
    iris*=1-ring[:,:,None]
    white=np.array((221.,214.,209.))[None,None,:]-np.maximum(0.,radius-1.)[:,:,None]*8.
    mix=np.clip((radius-.955)/.055,0.,1.)[:,:,None]
    iris=iris*(1.-mix)+white*mix
    pupil=np.clip((radius-.33)/.050,0.,1.)[:,:,None]
    return Image.fromarray(np.uint8(np.clip(iris*pupil+16.*(1.-pupil),0.,255.)))


def eyes(positions,groups,adjust):
    vertices, uv, faces = [], [], []
    for name in ('helper-l-eye','helper-r-eye'):
        loc=positions[group_indices(groups[name])]
        center=(loc.min(axis=0)+loc.max(axis=0))*.5
        radius=((loc.max(axis=0)-loc.min(axis=0))*.5)*np.array((1.,1.,.945))
        start=len(vertices)
        for row in range(25):
            latitude=np.pi*row/24.
            for col in range(41):
                azimuth=2.*np.pi*col/40.
                sphere=np.array((np.sin(latitude)*np.sin(azimuth),np.cos(latitude),np.sin(latitude)*np.cos(azimuth)))
                vertices.append(adjust(center+radius*sphere))
                uv.append(np.clip(np.array((sphere[0],-sphere[1]))*.91+.5,0.,1.) if sphere[2]>0 else (0.,0.))
        for row in range(24):
            for col in range(40):
                a=start+row*41+col
                faces.append([(i,i) for i in (a,a+41,a+42,a+1)])
    return mesh(np.array(vertices),np.array(uv),faces)


class Glb:
    def __init__(self):
        self.data=bytearray()
        self.tree={'asset':{'version':'2.0','generator':'Apex Relay CC0 character authoring'}, 'scene':0,
                   'scenes':[{'nodes':[0]}],'nodes':[{'name':'Career driver','mesh':0}],
                   'meshes':[{'name':'Career driver', 'primitives':[]}],
                   'materials':[],'textures':[],'images':[],'accessors':[],'bufferViews':[]}

    def view(self,data):
        while len(self.data)%4:
            self.data.append(0)
        view=self.tree['bufferViews']
        view.append({'buffer':0,'byteOffset':len(self.data),'byteLength':len(data)})
        self.data.extend(data)
        return len(view)-1

    def accessor(self,data,dtype,mode,ctype,bounds=False):
        accessors=self.tree['accessors']
        data=np.asarray(data,dtype=dtype)
        row={'bufferView':self.view(data.tobytes()),'componentType':ctype,'count':len(data),'type':mode}
        if bounds:
            row.update(min=[float(x) for x in data.min(axis=0)],max=[float(x) for x in data.max(axis=0)])
        accessors.append(row)
        return len(accessors)-1

    def add(self,name,model,image,roughness,alpha=False):
        jpeg=not alpha
        stream=io.BytesIO()
        image.save(stream,format='JPEG' if jpeg else 'PNG',quality=92,optimize=True)
        images=self.tree['images']; textures=self.tree['textures']; materials=self.tree['materials']
        images.append({'mimeType':'image/jpeg' if jpeg else 'image/png','bufferView':self.view(stream.getvalue())})
        textures.append({'source':len(images)-1})
        material={'name':name,'pbrMetallicRoughness':{'baseColorTexture':{'index':len(textures)-1},
                                                   'roughnessFactor':roughness,'metallicFactor':0.}}
        if alpha:
            material.update(alphaMode='MASK',alphaCutoff=.40,doubleSided=True)
        materials.append(material)
        p,n,t,ix=model
        self.tree['meshes'][0]['primitives'].append({'mode':4,'material':len(materials)-1,
            'attributes':{'POSITION':self.accessor(p,'<f4','VEC3',5126,True),
                'NORMAL':self.accessor(n,'<f4','VEC3',5126),'TEXCOORD_0':self.accessor(t,'<f4','VEC2',5126)},
            'indices':self.accessor(ix,'<u2','SCALAR',5123)})

    def write(self,path):
        self.data.extend(b'\0'*(-len(self.data)%4))
        self.tree['buffers']=[{'byteLength':len(self.data)}]
        doc=json.dumps(self.tree,separators=(',',':')).encode()
        doc+=b' '*(-len(doc)%4)
        end=12+8+len(doc)+8+len(self.data)
        path.write_bytes(struct.pack('<III',0x46546c67,2,end)+struct.pack('<I4s',len(doc),b'JSON')+doc+
                         struct.pack('<I4s',len(self.data),b'BIN\0')+self.data)


def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('base',type=Path);parser.add_argument('system',type=Path);parser.add_argument('output',type=Path)
    args=parser.parse_args()
    args.output.mkdir(parents=True,exist_ok=True)
    base,base_uv,groups=obj(args.base/'base.obj')
    base_uv[:,1]=1.-base_uv[:,1]
    head_polygons=[quad for quad in groups['body'] if min(base[i,1] for i,_ in quad)>6.02]
    eyes_ids=group_indices(groups['joint-l-eye']+groups['joint-r-eye'])
    for name,weights,skin,hair,hair_tint,iris,light in ACTORS:
        positions=morphed(base,weights,args.base)
        anchor=np.average(positions[eyes_ids],axis=0)
        def adjust(p):
            return (p-anchor)*.1+(.0,.023,.067)
        glb=Glb()
        head=mesh(adjust(positions),base_uv,head_polygons)
        texture=head[2]
        source=next((args.system/'skins'/skin).glob('*diffuse*.png'))
        image,crop=skin_image(source,texture,light)
        glb.add('Skin',(head[0],head[1],crop,head[3]),image,.53)
        directory=args.system/'hair'/hair
        hair_geometry,hair_uv,hair_groups=obj(directory/(hair+'.obj'))
        hair_uv[:,1]=1.-hair_uv[:,1]
        hair_vertices=proxy_positions(directory/(hair+'.mhclo'),positions)
        if len(hair_geometry)!=len(hair_vertices):
            raise ValueError(f'{hair} expected {len(hair_geometry)} bindings, got {len(hair_vertices)}')
        hair_vertices=adjust(hair_vertices)
        if hair in ('bob01','bob02','short03'):
            # Lift the central fringe out of the pupils while leaving the side
            # locks and feathered transition along the temple in their authored place.
            across=np.clip((.063-np.abs(hair_vertices[:,0]))/.026,0.,1.)
            forward=np.clip((hair_vertices[:,2]-.083)/.016,0.,1.)
            weight=across*forward
            hair_vertices[:,1]+=.93*weight*weight*(3.-2.*weight)*np.maximum(0.,.058-hair_vertices[:,1])
        hair_surface=Image.open(next(directory.glob('*diffuse*.png'))).convert('RGBA')
        hair_surface.thumbnail((640,640),Image.Resampling.LANCZOS)
        rgba=np.array(hair_surface)
        luma=(rgba[:,:,:3].astype(float)/255.).mean(axis=2)
        strand=8.+luma[:,:,None]*1.55*np.array(hair_tint)
        rgba[:,:,:3]=np.uint8(np.clip(strand,0,255))
        glb.add('Hair',mesh(hair_vertices,hair_uv,[f for fs in hair_groups.values() for f in fs]),
                Image.fromarray(rgba),.63,True)
        glb.add('Eyes',eyes(positions,groups,adjust),iris_texture(iris),.32)
        glb.write(args.output/(name+'.glb'))
        print(name, len(head_polygons),len(hair_vertices),(args.output/(name+'.glb')).stat().st_size)


if __name__=='__main__':
    main()
