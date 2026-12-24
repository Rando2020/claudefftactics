"""Aldric. Run from project root with Python 3.10+, numpy, Pillow and the LFS turnaround."""
import io
from PIL import Image
import json, struct, sys, hashlib
from pathlib import Path
import numpy as np
from math import sin,cos,pi
art=Path(sys.argv[1] if len(sys.argv)>1 else 'RawAssets/Concepts/knight_turnaround.png').read_bytes()
assert hashlib.sha256(art).hexdigest()=='3a973b7bbf40186bee8958f27c20ce0e37f0dd7fd5825d1e34ffe86885bf94ab'
out=Path('Saved/AldricV2')
out.mkdir(parents=True,exist_ok=True)
bones={}
def bone(name,parent,x,y,z=0):
    bones[name]=(parent,np.array([x-304,1005-y,z])*.0019)
bone('root',None,304,1005)
bone('hips','root',304,493)
bone('spine','hips',304,436)
bone('chest','spine',304,340)
bone('neck','chest',304,264)
bone('head','neck',304,221)
bone('helm','head',304,147)
bone('visor','helm',304,155)
bone('crest','helm',304,70,-8)
bone('tip','crest',304,50,-92)
for s,k in [(-1,'R'),(1,'L')]:
    def link(n,p,x,y,z=0):
        bone(n+k,p if p in ('chest','hips') else p+k,304+s*x,y,z)
    link('clavicle','chest',42,283)
    link('upper','clavicle',85,307)
    link('fore','upper',113,429,6)
    link('hand','fore',140,531,23)
    link('grip','hand',143,565,34)
    for j in range(5):
        link('digit'+str(j),'hand',132+5*j,558,32)
    link('thigh','hips',45,499)
    link('shin','thigh',62,742,10)
    link('foot','shin',78,935)
    link('toe','foot',78,976,45)
    link('skirt','hips',50,461)
    link('hem','skirt',66,580)
bone('beltTail','hips',346,452,71)
parts={}
pixels=np.asarray(Image.open(io.BytesIO(art)).convert('RGB'))
def safe_uv(u,v,center):
    # Keep UV seam vertices inside the ink line on the original sheet.
    for _ in range(65):
        if np.min(pixels[int(v)-1:int(v)+2,int(u)-1:int(u)+2],axis=2).max()<239:break
        u+=np.sign(center-u)
    return u,v
def mesh(slot,mat,pts,uv,faces,weights):
    p=np.array(pts,float)
    p[:,0]-=304
    p[:,1]=1005-p[:,1]
    p*=.0019
    f=np.array(faces,int)
    # Omit original UV vertices that are no longer referenced after splitting.
    used,remap=np.unique(f.ravel(),return_inverse=True)
    f=remap.reshape(-1,3)
    p=p[used]
    uv=np.array(uv)[used]
    weights=[weights[i] for i in used]
    n=np.zeros_like(p)
    a,b,c=p[f].transpose(1,0,2)
    for i in range(3):
        np.add.at(n,f[:,i],np.cross(b-a,c-a))
    n/=np.maximum(np.linalg.norm(n,axis=1,keepdims=True),1e-12)
    parts.setdefault((slot,mat),[]).append((p,n,np.array(uv)/[1536,1024],f,weights))
def wt(j,y):
    if isinstance(j,str): return {j:1}
    a,b,y0,y1=j
    v=float(np.clip((y-y0)/(y1-y0),0,1))
    return {a:1-v,b:v}
# Rows are height, center, half width, depth, forward offset, optional paint coordinates.
def loft(slot,j,rows,mat='paint',back=True,shape=None,N=20,span=(-pi/2,pi/2)):
    for side in ([1,-1] if back is not None else [1]):
        pts=[];uv=[];faces=[];weights=[];profile=[]
        for i,row in enumerate(rows):
            y,x,r,d,z=row[:5]
            v,u,w=row[5:] or (y,x,r*.91)
            for h in range(N+1):
                t=span[0]+(span[1]-span[0])*h/N
                a,b=sin(t),cos(t)
                X,Y,Z=x+r*a,y,z+side*d*b
                if shape:X,Y,Z=shape(X,Y,Z,a,b,side,i)
                pts.append((X,Y,Z))
                U=u+w*a
                if side<0 and back:U=1216+304-U
                V=v
                if mat=='paint':
                    center=1520-u if side<0 and back else u
                    if slot=='Visor':
                        U=304+58*a
                        V=[66,71,94,102,105][i]+[52,48,36,35,34][i]*abs(a)**1.45
                    if slot=='Helmet' and (r>30 or y==74):
                        U=787+9*a
                        V=[106,108,111,116,121,126][i]
                        center=788
                    if slot in ('Spaulders','Boots','Bracers') or (slot=='Body' and y>300):U=center+(U-center)*.8
                    if slot=='Tabard' and i>3:
                        V+=max(0,1-abs(a)*2.1)*[0,0,0,0,6,13,24][i]
                    U,V=safe_uv(U,V,center)
                    # Profile strip from the central view. Meet at z=0 with shared UVs.
                    blend=min(1,max(0,(abs(a)-.65)/.30))
                    if slot=='Spaulders':
                        U2,V2=765-(Z*.81),max(269,min(350,Y))
                        if i==0:U2=765
                        U2,V2=safe_uv(U2,V2,765)
                    elif slot=='Bracers':
                        U2,V2=safe_uv(757-(Z-z)*.72,max(431,min(Y,522)),757)
                    elif slot=='Boots':
                        U2,V2=safe_uv(752-Z*.79,max(791,min(Y,993)),752)
                    elif slot=='Tabard':
                        U2,V2=1216-Z*.36,min(678,max(472,Y))
                    elif slot=='Helmet' and r<30 and y>130:
                        U2,V2=742-Z*.19,min(205,max(Y,179))
                    else:blend=0
                    profile.append((U2,V2) if blend else None)
                uv.append((U,V))
                weights.append(wt(j,Y))
                q=len(pts)-1
                if h and i:
                    for f in [(q-N-2,q-1,q),(q-N-2,q,q-N-1)]:
                        faces.append(f if side>0 else f[::-1])
        # Keep UV islands separate so no triangle crosses white gutters.
        if profile and any(profile):
            copies={}
            def seam(idx):
                if idx not in copies:
                    copies[idx]=len(pts)
                    pts.append(pts[idx]);uv.append(profile[idx]);weights.append(weights[idx])
                return copies[idx]
            faces=[tuple(seam(k) for k in f) if all(profile[k] for k in f) else f for f in faces]
        mesh(slot,mat,pts,uv,faces,weights)
def oval(slot,j,x,y,z,r,h,d,mat):
    loft(slot,j,[(y-h*cos(t),x,r*sin(t),d*sin(t),z) for t in np.linspace(.01,pi-.01,9)],mat,False,N=10)
# Padded doublet and heraldic surcoat
loft('Body',('spine','chest',418,321),[(257,304,14,18,0,290,304,10),(279,304,65,51,0,301,304,42),(310,304,81,66,0,314,304,59),(349,304,77,73,0,349,304,65),(399,304,67,64,0,399,304,61),(422,304,71,69,0,420,304,62),(452,304,60,58,0,428,304,55),(484,304,10,10,0,420,304,8)])
loft('Body','neck',[(197,304,26,25,0),(252,304,30,30,0),(280,304,29,28,0)],'skin')
loft('Gorget','chest',[(234,304,32,35,0,237,304,29),(238,304,45,46,0),(255,304,48,47,0),(265,304,55,53,0),(281,304,76,66,0,281,304,46),(294,304,72,67,0,295,304,44),(300,304,61,59,0,298,304,39)],shape=lambda x,y,z,a,b,s,i:(x,y-(abs(a)*17 if i>2 else 0),z))
loft('Belt','hips',[(429,304,64,62,0,436,304,61),(434,304,71,71,0,437,304,63),(457,304,72,71,0,456,304,63),(463,304,66,65,0,458,304,60)])
loft('Belt','beltTail',[(447,346,13,8,62,452,346,10),(469,346,15,9,72,469,346,11),(550,347,12,5,96,550,347,10),(570,347,11,5,101,570,347,9),(584,347,1,1,104,581,347,1)],back=False)
def folds(x,y,z,a,b,s,i):
    scale=(y-450)/250
    return x,y+scale*(18*(1-abs(a)*2) if s==1 else 8*b),z+s*scale*5*cos(a*14)*b
loft('Tabard','hips',[(450,304,64,63,0,465,304,60),(475,304,78,74,0),(539,304,94,87,0),(600,304,111,100,0,597,304,104),(654,304,123,108,0,650,304,117),(674,304,127,111,0,669,304,120),(685,304,127,112,0,675,304,118)],shape=folds,N=32)
for p,n,u,f,w in parts['Tabard','paint']:
    for i,(x,y,z) in enumerate(p/.0019):
        k='L' if x>0 else 'R'
        w[i]=wt(('skirt'+k,'hem'+k,520,640),1005-y)
        if abs(x)<15:w[i]={a[:-1]+b:v*.5 for a,v in w[i].items() for b in 'LR'}
# Face profile with cheek, nose and chin relief
def face(x,y,z,a,b,s,i):
    relief=np.exp(-(a/.16)**2)*[0,0,0,1,4,9,5,2,1,0,0][i]
    cheek=np.exp(-((abs(a)-.46)/.27)**2)*[0,0,1,2,-1,3,3,1,0,0,0][i]
    return x,y,z+(s>0)*(relief+cheek)
loft('Body','head',[(99,304,8,10,0,144,304,6),(127,304,47,46,1,144,304,30),(151,304,54,53,1,151,304,41),(164,304,53,56,1,164,304,43),(177,304,50,55,2,177,304,41),(194,304,45,52,3,194,304,35),(199,304,43,51,3,199,304,34),(210,304,38,47,5,210,304,33),(221,304,24,37,12,221,304,20),(230,304,8,18,24,228,304,6),(231,304,1,1,24,228,304,1)],back=False,shape=face,N=32)
loft('Hair','head',[(89,304,1,1,-8),(98,304,38,38,-8),(126,304,58,59,-7),(150,304,57,58,-10),(179,304,54,48,-17),(218,304,43,27,-33),(229,304,24,10,-34)],'hair')
# Layered locks sweep in opposing directions under the brow.
for i,(dx,tip,length) in enumerate([(-45,-48,179),(-36,-43,164),(-27,-37,158),(-12,-21,154),(0,7,171),(13,10,154),(22,34,158),(34,45,171),(44,47,185)]):
    rows=[]
    for t,r in [(0,8),(.32,12),(.6,9),(.84,5),(1,.25)]:
        x=dx+(tip-dx)*t+sin(t*pi)*(3 if i%2 else -3)
        rows.append((119+(length-119)*t,304+x,r,7*r/10,57-(x/46)**2*26+sin(t*pi)*4-8*(1-t)**3))
    loft('Hair','head',rows,['hair','auburn','copper'][i%3],N=9)
for i in range(-4,5):
    x=i*10
    loft('Hair','head',[(192,304+x,12,15,-41),(213,304+x,10,13,-45),(228+abs(i)%3*4,307+x,1,1,-50)],'auburn' if i%2 else 'hair',N=7)
loft('Helmet','helm',[(74,304,1,1,-5,114,304,1),(81,304,33,35,-5,115,304,28),(101,304,57,57,-5,116,304,47),(132,304,68,72,-4,121,304,57),(149,304,68,71,-5,130,304,56),(156,304,64,66,-6,133,304,52)],shape=lambda x,y,z,a,b,s,i:(x,y-(22*b if s>0 and i>2 else 0),z))
loft('Helmet','helm',[(144,304,66,72,-6),(179,304,61,67,-7),(209,304,64,69,-8),(218,304,67,71,-8),(223,304,64,67,-8)],back=None,span=(pi/2,1.5*pi),shape=lambda x,y,z,a,b,s,i:(x,y,z),mat='steel')
for y,r in [(150,69),(155,70),(210,68),(216,69)]:
    loft('Helmet','helm',[(y,304,r,74,-7),(y+5,304,r+1,75,-7)],'light' if y in (155,216) else 'dark',None,span=(pi/2,1.5*pi))
def peak(x,y,z,a,b,s,i):
    return x,y+abs(a)**1.65*[67,62,48,44,40][i],z
loft('Visor','visor',[(61,304,66,92,0,65,304,4),(68,304,69,99,0,75,304,18),(90,304,70,101,0,93,304,43),(104,304,69,100,0,104,304,53),(110,304,66,92,0,109,304,54)],back=None,shape=peak,N=40)
oval('Plume','crest',304,74,-9,17,13,17,'gold')
# Overlapping tapered feather spines follow a cubic curve, with offset vanes.
for strand in range(-5,6):
    pts=[];uv=[];fs=[];ws=[]
    side=strand/5
    def curve(t):
        path=np.array([[75,-8],[-19,-55],[39,-199],[197-abs(side)*68,-123-27*abs(side)]])
        return np.array([(1-t)**3,3*t*(1-t)**2,3*t*t*(1-t),t**3])@path
    for i in range(21):
        t=i/20
        y,z=curve(t)
        dy,dz=curve(t+.001)-curve(t-.001)
        norm=np.hypot(dy,dz)
        width=(.26+sin(t*pi)**.65)*(1-.52*t)
        for h in range(9):
            a=h*pi/4
            vane=width*(sin(a)*17+(strand%3-1)*13+sin(t*8+strand)*5)
            pts.append((304+width*(side*29+cos(a)*8)+t*10,y+vane*dz/norm,z-vane*dy/norm))
            uv.append((800,40));ws.append(wt(('crest','tip',48,130),y))
            q=len(pts)-1
            if h and i:fs.extend([(q-10,q-1,q),(q-10,q,q-9)])
    mesh('Plume',['wine','red','scarlet','red','crimson'][strand%5],pts,uv,fs,ws)
for s,k in [(-1,'R'),(1,'L')]:
    def limb(slot,j,rows,mat='paint',back=True,**kwargs):
        loft(slot,j if j=='helm' else j+k,[(y,304+s*x,r,d,z,v,304+s*u,w) for y,x,r,d,z,v,u,w in rows],mat,back,**kwargs)
    limb('Helmet','helm',[(143,58,10,22,6,150,58,6),(165,57,12,36,6,166,57,8),(187,51,11,43,3,187,51,9),(212,51,13,43,2,212,51,10),(225,46,8,35,8,223,47,6)],back=False)
    for r,x,m in [(17,68,'dark'),(14,73,'gold'),(10,77,'light')]:
        oval('Visor','visor',304+s*x,155,0,5,r,r,m)
    limb('Body','upper',[(284,79,12,20,0,305,81,10),(337,92,31,36,0,375,109,16),(372,102,28,31,0,378,111,19),(405,111,37,37,4,405,113,28),(416,115,33,34,5,416,113,23),(437,115,20,23,6,427,111,11)])
    limb('Spaulders','upper',[(308,95,28,32,0,307,95,21),(338,107,28,43,0,341,116,18),(354,110,34,49,0,353,117,22),(363,111,36,50,0,361,122,18),(369,112,31,46,0,363,125,12)])
    limb('Spaulders','upper',[(248,72,4,6,0,252,72,3),(260,82,25,32,0,267,81,15),(275,89,38,48,0,276,88,28),(299,96,43,55,0,294,93,39),(315,99,45,57,0,310,106,27),(323,100,47,58,0,322,112,24),(328,100,43,55,0,324,113,21)],shape=lambda x,y,z,a,b,side,i:(x,y+min(1,i/4)*(s*a*12-6*b),z))
    # Overlapping rolled rims, shoulder lames and etched vambrace cuffs.
    for y,x,r,d,j,slant in [(318,100,48,59,'upper',12),(359,110,37,51,'upper',5),(440,125,29,31,'fore',-10),(519,141,25,27,'fore',2)]:
        for off,material,thickness in [(0,'dark',7),(1,'light',4),(4,'gold',2)]:
            zz=0 if j=='upper' else (11 if y<500 else 22)
            loft('Spaulders' if j=='upper' else 'Bracers',j+k,
                 [(y+off+v,304+s*x,r+dr,d+dr,zz) for v,dr in [(0,0),(thickness*.5,1),(thickness,0)]],
                 material,shape=lambda X,Y,Z,a,b,side,i:(X,Y+slant*s*a-5*b,Z),N=14)
    for dx,y,z in [(67,299,39),(109,343,45),(124,452,44)]:
        oval('Spaulders' if y<400 else 'Bracers',('upper' if y<400 else 'fore')+k,304+s*dx,y,z,5,5,4,'gold')
    oval('Body','fore'+k,304+s*117,435,9,25,28,25,'dark')
    limb('Body','fore',[(433,116,19,22,8,437,115,12),(476,132,20,21,15,476,132,12),(542,141,17,16,26,524,141,12)],'leather')
    limb('Bracers','fore',[(424,126,14,18,10,429,130,8),(441,124,27,29,10,443,128,17),(456,126,30,32,13,456,129,22),(479,133,26,28,17,479,134,22),(514,141,19,22,21,514,141,15),(521,141,24,26,22,522,141,18),(531,141,23,25,24,528,141,18),(535,141,17,20,24,529,141,12)])
    oval('Body','hand'+k,304+s*143,554,30,20,27,17,'skin')
    for j in range(5):
        x=304+s*(128+8*j)
        oval('Body','digit'+str(j)+k,x,563 if not j else 573,45 if not j else 39,6,14 if not j else 17-abs(j-2)*2,9,'skin')
    limb('Body','thigh',[(478,43,30,37,0,689,51,24),(555,45,45,52,0,691,51,29),(679,56,42,46,8,693,56,32),(716,58,40,45,10,715,59,34),(740,63,46,49,10,740,63,39),(759,64,38,40,7,756,62,34),(770,65,22,28,4,764,64,19)])
    limb('Body','shin',[(730,62,34,37,8,738,62,29),(760,64,38,39,7,760,64,32),(789,67,32,37,5,775,65,25),(926,77,19,21,0,775,66,16)])
    limb('Boots','shin',[(778,67,37,43,4,783,67,30),(786,68,43,47,4,789,68,35),(822,70,46,48,3,821,70,37),(830,71,38,40,3,827,71,32),(835,71,35,39,3,836,71,28),(886,76,25,28,0,886,76,21),(902,78,31,34,0,902,78,25),(921,78,25,28,0,920,78,21),(936,78,29,33,0,935,78,22),(953,78,24,25,0,950,78,20)])
    limb('Body','foot',[(925,78,19,22,0,930,78,15),(986,79,25,48,19,983,83,19)],'dark')
    loft('Boots',('foot'+k,'toe'+k,955,987),[(y,304+s*x,r,d,z,y,304+s*x,r*.65) for y,x,r,d,z in [(925,78,23,26,0),(942,79,29,38,5),(960,81,32,53,18),(974,84,34,68,30),(989,85,35,70,30),(993,85,36,71,30),(1002,85,36,71,30),(1004,85,1,1,30)]])
# Armament, generated in socket space then placed into the reference pose
def gear(slot,j,rows,mat,N=12):
    loft(slot,j,[(y,x,r,d,z) for y,x,r,d,z in rows],mat,False,N=N)
gear('Sword','gripR',[(485,161,9,9,35),(644,161,9,9,35)],'leather')
for y in range(509,635,15):
    gear('Sword','gripR',[(y,161,10,10,35),(y+3,161,10,10,35)],'gold')
oval('Sword','gripR',161,645,35,16,17,16,'gold')
gear('Sword','gripR',[(76,161,.1,.1,35),(139,161,21,7,35),(437,161,26,9,35),(506,161,29,10,35)],'light',2)
gear('Sword','gripR',[(144,161,.1,.1,43),(440,161,5,2,44),(492,161,6,2,45)],'steel',2)
gear('Sword','gripR',[(476,161,83,5,35),(494,161,76,14,35),(508,161,30,15,35),(519,161,9,8,35)],'gold',8)
oval('Sword','gripR',161,493,50,17,17,8,'dark')
oval('Sword','gripR',161,493,57,11,11,6,'ruby')
# Curved kite shield with raised double rim and painted lion field.
gear('Shield','gripL',[(510,447,13,39,60),(619,447,13,39,60)],'leather')
for scale,z,m in [(1,89,'dark'),(.985,100,'gold'),(.935,106,'dark'),(.906,111,'gold')]:
    rows=[(-175,1),(-135,133),(-106,142),(8,135),(77,115),(130,69),(193,1)]
    gear('Shield','gripL',[(565+y*scale,447,r*scale,r*.19+.1,z) for y,r in rows],m,10)
# Paint the entire inset as one curved surface, tapering just outside the crest.
p=[];f=[];uv=[]
for i,(y,r,v) in enumerate([(411,1,304),(446,115,306),(475,123,319),(505,122,337),
                             (547,121,364),(585,115,388),(624,105,412),(647,84,423),
                             (680,60,426),(712,24,427),(731,1,428)]):
    for h in range(21):
        a=(h-10)/10
        p.append((447+r*a,y,119+r*.206*(1-a*a)**.5))
        uv.append((304+min(57,r*.55)*a,v))
        q=len(p)-1
        if i and h:f.extend([(q-22,q-1,q),(q-22,q,q-21)])
mesh('Shield','paint',p,uv,f,[{'gripL':1}]*len(p))
for y,r in [(454,107),(516,113),(579,110),(637,90),(683,54)]:
    for s in [-1,1]:
        oval('Shield','gripL',447+s*r,y,119,5,5,7,'gold')
for y in [430,690]:
    gear('Shield','gripL',[(y-18,447,.1,1,128),(y,447,13,7,146),(y+18,447,.1,1,128)],'gold',2)
palette=dict(copper='a04c2d',crimson='9e2d24',paint='ffffff',steel='89766c',hair='542823',auburn='8d4026',skin='efb780',light='ddd3bd',gold='dca754',dark='493432',leather='723f2c',red='b43824',wine='78221f',scarlet='db4d32',blue='353668',ruby='b52027')
# Angle blade outwards and cant shield away from elbow.
for (slot,m),items in parts.items():
    if slot in ('Sword','Shield'):
        center=bones['gripR' if slot=='Sword' else 'gripL'][1]
        a=.31 if slot=='Sword' else .26
        R=np.array([[cos(a),-sin(a),0],[sin(a),cos(a),0],[0,0,1]]) if slot=='Sword' else np.array([[cos(a),0,sin(a)],[0,1,0],[-sin(a),0,cos(a)]])
        for p,n,*_ in items:
            p[:]=(p-center)@R.T+center
            n[:]=n@R.T

def export(name,slots,socket=None):
    nodes=[];acc=[];views=[];meshes=[];data=bytearray();clips=[]
    def view(b):
        views.append(dict(buffer=0,byteOffset=len(data),byteLength=len(b)))
        data.extend(b);data.extend(bytes(-len(data)%4))
        return len(views)-1
    def add(arr,t,integer=False):
        a=np.array(arr,dtype='<u2' if integer else '<f4')
        assert np.isfinite(a).all()
        r=dict(bufferView=view(a.tobytes()),count=len(a),componentType=5123 if integer else 5126,type=t)
        if t in ('VEC3','SCALAR'):r.update(min=a.min(0).tolist(),max=a.max(0).tolist())
        acc.append(r)
        return len(acc)-1
    names=list(bones)
    roots=[]
    if not socket:
        roots.append(0)
        inv=[]
        for key,(parent,pos) in bones.items():
            if parent:nodes[names.index(parent)].setdefault('children',[]).append(len(nodes))
            nodes.append(dict(name=key,translation=(pos-bones[parent][1] if parent else pos).tolist()))
            a=np.eye(4);a[:3,3]=-pos;inv.append(a.T.flatten())
        skin=dict(skeleton=0,joints=list(range(len(nodes))),inverseBindMatrices=add(inv,'MAT4'))
    materials=[]
    for slot in slots:
        prims=[]
        for (part,m),items in parts.items():
            if part!=slot:continue
            p,n,u=[np.vstack([item[i] for item in items]) for i in range(3)]
            faces=[];idx=[];weight=[];count=0
            for v,_,_,f,w in items:
                faces.extend(f+count);count+=len(v)
                for weights in w:
                    idx.append([names.index(i) for i in weights]+[0]*(4-len(weights)))
                    weight.append(list(weights.values())+[0]*(4-len(weights)))
            assert count<65536 and np.allclose(np.sum(weight,1),1)
            # Curl fingers around the grip in the assembled preview only.
            if name=='Aldric' and slot=='Body' and m=='skin':
                ids=np.array(idx)[:,0]
                for side,k in [(-1,'R'),(1,'L')]:
                    for finger in range(5):
                        mask=ids==names.index('digit'+str(finger)+k)
                        center=p[mask].mean(0)
                        rot=np.array([[0,-side,0],[side,0,0],[0,0,1]])
                        offset=np.array([side*(139 if not finger else 144),1005-(554 if not finger else 548+finger*9),55 if not finger else 46])*.0019
                        p[mask]=(p[mask]-center)@rot.T+offset
                        n[mask]=n[mask]@rot.T
            if socket:p-=bones[socket][1]
            attr=dict(POSITION=add(p,'VEC3'),NORMAL=add(n,'VEC3'))
            if m=='paint':attr['TEXCOORD_0']=add(u,'VEC2')
            if not socket:attr.update(JOINTS_0=add(idx,'VEC4',True),WEIGHTS_0=add(weight,'VEC4'))
            if m not in materials:materials.append(m)
            prims.append(dict(attributes=attr,indices=add(np.array(faces).reshape(-1,1),'SCALAR',True),material=materials.index(m)))
        roots.append(len(nodes))
        nodes.append(dict(name=slot,mesh=len(meshes)))
        if not socket:nodes[-1]['skin']=0
        meshes.append(dict(name=slot,primitives=prims))
    doc=dict(asset=dict(version='2.0'),scene=0,scenes=[dict(nodes=roots)],nodes=nodes,meshes=meshes,materials=[],accessors=acc,bufferViews=views)
    if 'paint' in materials:
        doc.update(images=[dict(bufferView=view(art),mimeType='image/png')],textures=[dict(source=0)])
    for m in materials:
        pbr=dict(baseColorFactor=[(c/255)**2.2 for c in bytes.fromhex(palette[m])]+[1],metallicFactor=.42 if m in ('gold','light','steel') else 0,roughnessFactor=.53 if m!='paint' else .87)
        if m=='paint':pbr.update(baseColorTexture=dict(index=0))
        doc['materials'].append(dict(name='Aldric_'+m,pbrMetallicRoughness=pbr,doubleSided=True))
    def motion(label,time,**tracks):
        channels=[];samplers=[]
        for key,(axis,*values) in tracks.items():
            a=np.radians(values)/2
            q=np.zeros((len(a),4));q[:,axis]=np.sin(a);q[:,3]=np.cos(a)
            channels.append(dict(sampler=len(samplers),target=dict(node=names.index(key),path='rotation')))
            samplers.append(dict(input=add(np.linspace(0,time,len(a))[:,None],'SCALAR'),output=add(q,'VEC4')))
        clips.append(dict(name=label,channels=channels,samplers=samplers))
    if not socket:
        motion('Breathe',2.6,chest=[0,0,-1.8,0],head=[0,0,2,0],foreR=[0,0,-5,0],tip=[0,0,6,0],beltTail=[0,0,-4,0])
        motion('Guard',1.2,upperL=[0,0,-15,-15,0],foreL=[0,0,-27,-27,0],gripL=[0,0,42,42,0],foreR=[0,0,-19,-19,0],gripR=[0,0,26,26,0],chest=[1,0,-12,-12,0])
        motion('Cut',.84,upperR=[0,0,-62,-83,-34,0],foreR=[0,0,-31,-12,-8,0],gripR=[0,0,62,162,134,0],chest=[1,0,-21,26,12,0],head=[1,0,18,-22,-9,0],tip=[0,0,12,-19,-6,0])
        motion('Stride',1,thighR=[0,0,-23,0,23,0],thighL=[0,0,23,0,-23,0],shinR=[0,24,0,0,8,24],shinL=[0,0,8,24,0,0],skirtR=[0,0,-20,0,13,0],skirtL=[0,0,13,0,-20,0],hemR=[0,5,0,1,4,5],hemL=[0,1,4,5,0,1],upperR=[0,0,12,0,-12,0],upperL=[0,0,-12,0,12,0])
        motion('ShieldBash',.72,chest=[1,0,16,-23,-10,0],upperL=[0,0,-14,-63,-40,0],foreL=[0,0,-42,-18,-27,0],gripL=[0,0,56,81,67,0],upperR=[0,0,-17,14,7,0],head=[1,0,-12,18,8,0],tip=[0,0,8,-17,7,0])
        motion('Recoil',.52,spine=[0,0,-14,-8,2,0],head=[0,0,-9,8,4,0],upperR=[0,0,13,5,-3,0],upperL=[0,0,-22,-15,-7,0],tip=[0,0,21,-11,3,0])
        doc.update(skins=[skin],animations=clips)
    doc['buffers']=[dict(byteLength=len(data))]
    js=json.dumps(doc,separators=(',',':')).encode()
    body=struct.pack('<I4s',(len(js)+3)//4*4,b'JSON')+js+b' '*(-len(js)%4)+struct.pack('<I4s',len(data),b'BIN\0')+data
    (out/(name+'.glb')).write_bytes(struct.pack('<4sII',b'glTF',2,len(body)+12)+body)
    print(name,len(body)+12)
slots=list(dict.fromkeys(k for k,m in parts))
export('Aldric',slots)
export('Aldric_Body',[s for s in slots if s not in ('Sword','Shield')])
for slot,j in [('Sword','gripR'),('Shield','gripL')]:export(slot,[slot],j)
print(len(bones),sum(len(v[3]) for items in parts.values() for v in items))

modules={'Base':['Body','Hair','Tabard','Belt'],'Headgear':['Helmet','Visor','Plume'],
         'Shoulders':['Spaulders','Gorget'],'Arms':['Bracers'],'Feet':['Boots']}
for label,group in modules.items():
    export('Part_'+label,group)

