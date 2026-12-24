import numpy as np,struct,json,pathlib,io
from PIL import Image
def maximum_filter(d,k):return np.maximum.reduce([np.roll(d,i,a) for a in [0,1] for i in [-1,1]])
from math import sin,cos

def draw(img,depth,p,n,uv,tri,tex,col,paint):
 for ia,ib,ic in tri:
    a,b,c=p[ia],p[ib],p[ic]
    x1,y1=b[0]-a[0],b[1]-a[1];x2,y2=c[0]-a[0],c[1]-a[1]
    det=x1*y2-x2*y1
    if abs(det)<1e-6:continue
    if min(a[0],b[0],c[0])>=img.shape[1] or max(a[0],b[0],c[0])<0:continue
    y,x=np.mgrid[max(0,int(min(a[1],b[1],c[1]))):min(len(img),int(max(a[1],b[1],c[1]))+1),max(0,int(min(a[0],b[0],c[0]))):min(img.shape[1],int(max(a[0],b[0],c[0]))+1)]
    j=((x-a[0])*y2-(y-a[1])*x2)/det;k=(x1*(y-a[1])-y1*(x-a[0]))/det;i=1-k-j
    z=i*a[2]+j*b[2]+k*c[2]
    mask=(i>=-1e-6)&(j>=-1e-6)&(k>=-1e-6)&(z>depth[y,x])
    if not mask.any():continue
    x=x[mask];y=y[mask];depth[y,x]=z[mask]
    w=np.stack((i[mask],j[mask],k[mask]),axis=1)
    light=.77+.34*np.maximum(-.5,w@(n[[ia,ib,ic]]@[-.41,.65,.56]))
    if paint:
        u,v=(w@uv[[ia,ib,ic]]*[1536,1024]).astype(int).T
        col=tex[v,u]
    img[y,x]=np.minimum(255,light[:,None]*col)
def render(file,t,tilt=0,pose=None,key=2):
 b=pathlib.Path('Saved/AldricV2/'+file+'.glb').read_bytes()
 end=20+struct.unpack_from('<I',b,12)[0];g=json.loads(b[20:end]);d=b[end+8:]
 def view(i):
    a=g['bufferViews'][i];return d[a['byteOffset']:a['byteOffset']+a['byteLength']]
 def read(i):
    a=g['accessors'][i];return np.frombuffer(view(a['bufferView']),'<f4' if a['componentType']==5126 else '<u2').reshape(a['count'],-1).astype(float)
 tex=np.asarray(Image.open(io.BytesIO(view(g["images"][0]["bufferView"]))).convert("RGB"))
 R=np.array([[1,0,0],[0,cos(tilt),-sin(tilt)],[0,sin(tilt),cos(tilt)]])@np.array([[cos(t),0,sin(t)],[0,1,0],[-sin(t),0,cos(t)]])
 img=np.full((1100,600,3),(26,33,46),np.uint8);dep=np.full(img.shape[:2],-1e6)
 bones=np.zeros((43,4,4))
 if pose:
    clip=next(c for c in g['animations'] if c['name']==pose)
    local={}
    for c in clip['channels']:
        x,y,z,w=read(clip['samplers'][c['sampler']]['output'])[key]
        local[c['target']['node']]=np.array([[1-2*(y*y+z*z),2*(x*y-z*w),2*(x*z+y*w)],[2*(x*y+z*w),1-2*(x*x+z*z),2*(y*z-x*w)],[2*(x*z-y*w),2*(y*z+x*w),1-2*(x*x+y*y)]])
    inv=read(g['skins'][0]['inverseBindMatrices']).reshape(-1,4,4)
    def walk(j,parent):
        n=g['nodes'][j];M=np.eye(4);M[:3,3]=n['translation'];M[:3,:3]=local.get(j,np.eye(3))
        world=parent@M;bones[j]=world@inv[j].T
        for k in n.get('children',[]):walk(k,world)
    walk(0,np.eye(4))
 for m in g['meshes']:
    for prim in m['primitives']:
        at=prim['attributes'];p=read(at['POSITION']);n=read(at['NORMAL'])
        if pose:
            T=(bones[read(at['JOINTS_0']).astype(int)]*read(at['WEIGHTS_0'])[:,:,None,None]).sum(1)
            p=np.einsum('nij,nj->ni',T[:,:3,:3],p)+T[:,:3,3]
            n=np.einsum('nij,nj->ni',T[:,:3,:3],n)
        p=p@R.T
        p[:,1]-=.95*cos(tilt);p*=np.array([525,-525,525])*(.76 if pose else (.88 if file=='Aldric' else 1));p+=np.array([300,550,0])
        n=n@R.T
        tri=read(prim['indices']).astype(np.int32).reshape(-1,3)
        paint='TEXCOORD_0' in at
        uv=read(at['TEXCOORD_0']) if paint else np.zeros((len(p),2))
        color=np.array(g['materials'][prim['material']]['pbrMetallicRoughness']['baseColorFactor'][:3])**(1/2.2)*255
        draw(img,dep,p,n,uv,tri,tex,color,paint)
 edge=maximum_filter(dep,3)-dep>30
 img[edge]=(31,22,24)
 return img
arr=np.hstack([render('Aldric_Body',0),render('Aldric',-.13,.08),render('Aldric_Body',1.47),render('Aldric',.38,.18,'ShieldBash'),render('Aldric',.18,.18,'Cut')])
for f,w in [('Aldric-V2',3000),('small2',1500)]:Image.fromarray(arr).resize((w,w*11//30)).save(f+'.png')