"""Bake Aldric movement onto the existing V2 skeleton. Requires numpy."""
from pathlib import Path
import json, struct, shutil
from math import sin,cos,pi,acos,atan2,hypot,degrees,radians
import numpy as np
base=Path('Saved/AldricV2')
out=Path('Saved/AldricV3')
fps=30

def load(path):
    b=path.read_bytes()
    end=20+struct.unpack_from('<I',b,12)[0]
    return json.loads(b[20:end]),bytearray(b[end+8:])

def read(g,d,i):
    a=g['accessors'][i]
    v=g['bufferViews'][a['bufferView']]
    return np.frombuffer(d,'<f4' if a['componentType']==5126 else '<u2',
        offset=v['byteOffset'],count=v['byteLength']//(4 if a['componentType']==5126 else 2)).reshape(a['count'],-1)

def quat(x=0,y=0,z=0):
    a,b,c=np.radians([x,y,z])*.5
    A,B,C=cos(a),cos(b),cos(c)
    a,b,c=sin(a),sin(b),sin(c)
    return [a*B*C-A*b*c,A*b*C+a*B*c,A*B*c-a*b*C,A*B*C+a*b*c]

def matrices(g,tracks,frame):
    inv=tracks['_inv']
    M=np.zeros_like(inv)
    def walk(j,parent):
        n=g['nodes'][j]
        q=tracks.get((j,'rotation'))
        p=tracks.get((j,'translation'))
        m=np.eye(4)
        if q is not None:
            x,y,z,w=q[frame]
            m[:3,:3]=[[1-2*(y*y+z*z),2*(x*y-z*w),2*(x*z+y*w)],
                       [2*(x*y+z*w),1-2*(x*x+z*z),2*(y*z-x*w)],
                       [2*(x*z-y*w),2*(y*z+x*w),1-2*(x*x+y*y)]]
        m[:3,3]=p[frame] if p is not None else n['translation']
        world=parent@m
        M[j]=world@inv[j]
        for c in n.get('children',[]):walk(c,world)
    walk(0,np.eye(4))
    return M

def animate(name,t):
    # local +Z is forward, Y is up. Offsets below are in metres.
    R={}
    def rot(b,x=0,y=0,z=0): R[b]=quat(x,y,z)
    def curve(*v):
        u=t*(len(v)-1)
        i=min(int(u),len(v)-2)
        a=u-i
        def at(k):return v[max(0,min(len(v)-1,k))]
        p,q,r,s=[at(k) for k in range(i-1,i+3)]
        return q+.5*a*(r-p+a*(2*p-5*q+4*r-s+a*(3*(q-r)+s-p)))
    def pulse(a,b,c,d):
        def ease(x):
            x=max(0,min(x,1))
            return x*x*(3-2*x)
        return ease((t-a)/(b-a))*(1-ease((t-c)/(d-c)))
    def arms(u,f,w,l,e,h,spread=0):
        rot('upperR',u,0,-spread)
        rot('foreR',f)
        rot('gripR',w)
        rot('upperL',l,0,spread*.45)
        rot('foreL',e)
        rot('gripL',h)
    drop=lean=air=0
    feet=[(0,0),(0,0)]
    if name=='Breathe':
        a=(1-cos(2*pi*t))*.5
        drop=.009*a
        rot('chest',-2*a);rot('head',2*a)
        arms(0,-6*a,4*a,0,-3*a,3*a)
        rot('tip',5*a)
    if name in ('Stride','Run'):
        run=name=='Run'
        dur=.38 if run else .60
        reach=.31 if run else .21
        drop=(.086 if run else .041)+(.048 if run else .018)*cos(4*pi*(t-dur/2))
        feet=[]
        for k in range(2):
            ph=(t+.5*k)%1
            if ph<=dur:
                feet.append((reach*(1-2*ph/dur),0))
            else:
                v=(ph-dur)/(1-dur)
                feet.append((-reach*cos(pi*v)-reach*(1-dur)/dur/pi*sin(2*pi*v)*.42,
                            (.245 if run else .105)*sin(pi*v)**2))
        a=cos(2*pi*(t-dur/2+.25))
        rot('spine',12 if run else 4)
        rot('chest',0,10*a);rot('head',-8 if run else -3,-7*a)
        arms(29*a,-31 if run else -13,38-20*a,-21*a,-24,24+16*a,6)
        rot('tip',12*sin(4*pi*t))
        rot('beltTail',-18+13*sin(4*pi*t))
    if name in ('Guard','ShieldBash'):
        a=pulse(0,.28,.64,1)
        b=pulse(.25,.45,.49,.85) if name=='ShieldBash' else 0
        lean=-.075*a+.24*b
        drop=.095*a+.045*b
        rot('spine',8*a+8*b)
        rot('chest',0,12*a-31*b);rot('head',-7*a,-10*a+22*b)
        arms(-14*a+26*b,-35*a,66*a-20*b,-18*a-41*b,-42*a+26*b,51*a+8*b,8*a)
        rot('tip',-14*a+25*b)
    if name=='Cut':
        wind=pulse(0,.28,.31,.51)
        hit=pulse(.285,.495,.535,.95)
        finish=pulse(.44,.62,.66,1)
        lean=-.105*wind+.19*hit+.024*finish
        drop=.078*wind+.135*hit+.046*finish
        rot('spine',-6*wind+18*hit)
        rot('chest',0,-36*wind+39*hit+10*finish)
        rot('head',-11*hit,27*wind-31*hit)
        arms(-64*wind-78*hit+15*finish,-41*wind-6*hit,
             74*wind+156*hit+59*finish,-17*wind+5*hit,-24*wind-10*hit,
             34*wind+8*hit,21*wind+7*hit)
        rot('tip',-22*wind+16*finish)
        rot('beltTail',-26*hit)
    if name=='Recoil':
        a=pulse(0,.23,.26,1)
        lean=-.13*a;drop=.086*a
        rot('spine',-18*a);rot('head',curve(0,-14,9,4,0))
        arms(18*a,-11*a,2*a,-21*a,-16*a,43*a,14*a)
        rot('tip',curve(0,22,-15,7,0))
    if name=='Heal':
        kneel=pulse(0,.26,.57,1)
        rise=pulse(.26,.55,.63,.95)
        drop=.18*kneel-.14*rise
        rot('chest',16*kneel-23*rise)
        rot('head',15*kneel-31*rise)
        arms(-19*kneel-71*rise,-27*kneel+16*rise,49*kneel+54*rise,
             -8*kneel,-17*kneel,24*kneel,8*kneel+12*rise)
        rot('tip',18*rise)
    if name=='Jump':
        prep=pulse(0,.17,.19,.29)
        land=pulse(.69,.79,.81,1)
        tuck=pulse(.28,.48,.51,.74)
        a=prep+land
        drop=.22*a+.065*tuck
        v=max(0,min(1,(t-.28)/.44))
        air=4*.46*v*(1-v)
        feet=[(.17*tuck,.26*tuck),(-.32*tuck,.19*tuck)]
        rot('spine',24*a+8*tuck);rot('head',-18*a-5*tuck)
        arms(19*a-43*tuck,-20*tuck,55*tuck,-15*tuck,-20*a,18*tuck+14*a,17*tuck)
        rot('tip',-18*a+34*tuck)
    if name=='Death':
        hit=pulse(0,.13,.16,.37)
        fall=pulse(.22,.64,1,1.5)
        settle=pulse(.58,.77,1,1.5)
        # Knees buckle, hips roll backwards, then the torso settles onto the ground.
        drop=.12*hit+.53*fall+.22*settle
        lean=-.095*hit-.51*fall-.24*settle
        rot('spine',-19*hit-79*fall-19*settle)
        rot('chest',0,4*fall)
        rot('head',-12*hit+14*fall,-23*settle)
        arms(12*hit+5*fall,-8*fall,0,-8*hit,-9*fall,0,38*fall)
        rot('tip',-55*fall)
        rot('crest',-48*fall)
        rot('gripR',0,0,48*fall)
        rot('upperL',30*settle-8*hit,0,60*fall)
        rot('upperR',29*settle+12*hit,0,-51*fall)
    for side,(z,y) in zip('RL',feet):
        # Inverse kinematics in the sagittal plane with the original knee offset.
        a,b=243*.0019,193*.0019
        L1,L2=hypot(a,.019),hypot(b,.019)
        dy=a+b-drop-y
        dz=z-lean
        length=min(L1+L2,max(abs(L1-L2)+1e-6,hypot(dy,dz)))
        delta=acos(max(-1,min(1,(length*length-L1*L1-L2*L2)/(2*L1*L2))))
        thigh=degrees(atan2(.019,a)-atan2(dz,dy)-atan2(L2*sin(delta),L1+L2*cos(delta)))
        shin=degrees(delta-atan2(.019,a)-atan2(.019,b))
        if name=='Death':
            thigh+=( -102-thigh)*settle
            shin+=( 35-shin)*settle
        rot('thigh'+side,thigh)
        rot('shin'+side,shin)
        rot('foot'+side,-thigh-shin+(-8*settle if name=='Death' else 0))
        rot('skirt'+side,.79*thigh-(13*settle if name=='Death' else 0))
        rot('hem'+side,.28*shin-(10*settle if name=='Death' else 0))
    R['hips_offset']=[0,air-drop,lean]
    return R

lengths=dict(Breathe=72,Stride=36,Run=22,Guard=42,Cut=30,ShieldBash=24,Recoil=16,Jump=33,Heal=60,Death=48)

def bake():
    out.mkdir(parents=True,exist_ok=True)
    source,data=load(base/'Aldric.glb')
    nodes=source['nodes'][:43]
    ids={n['name']:i for i,n in enumerate(nodes)}
    inv=read(source,data,source['skins'][0]['inverseBindMatrices']).reshape(-1,4,4).transpose(0,2,1)
    # All modules use the same clip data, including floor corrections.
    poses={}
    for label,count in lengths.items():
        frames=[animate(label,i/count) for i in range(count+1)]
        tracks={}
        for name in frames[0]:
            if name=='hips_offset':
                tracks[(1,'translation')]=np.array([f[name] for f in frames])+nodes[1]['translation']
            else:
                q=np.array([f[name] for f in frames])
                for i in range(1,len(q)):
                    if q[i]@q[i-1]<0:q[i]*=-1
                tracks[(ids[name],'rotation')]=q
        if label=='Death':
            shapes=[]
            for m in source['meshes']:
                for p in m['primitives']:
                    a=p['attributes']
                    shapes.append(tuple(read(source,data,a[k]) for k in ('POSITION','JOINTS_0','WEIGHTS_0')))
            points,joints,weights=[np.vstack(x) for x in zip(*shapes)]
            for i in range(count+1):
                T=matrices(source,dict(tracks,_inv=inv),i)
                Y=T[joints,1,:]
                floor=np.min(np.einsum('ni,ni->n',np.c_[points,np.ones(len(points))],np.einsum('nij,ni->nj',Y,weights)))
                tracks[(1,'translation')][i,1]-=floor-.0019
        poses[label]=tracks
    for file in base.glob('*.glb'):
        g,d=load(file)
        if not g.get('skins'):
            shutil.copyfile(file,out/file.name)
            continue
        assert g['nodes'][:43]==nodes
        start=min(s['input'] for c in g['animations'] for s in c['samplers'])
        v=g['accessors'][start]['bufferView']
        d=d[:g['bufferViews'][v]['byteOffset']]
        g['accessors']=g['accessors'][:start]
        g['bufferViews']=g['bufferViews'][:v]
        g['animations']=[]
        def add(a,kind):
            a=np.array(a,dtype='<f4')
            vi=len(g['bufferViews'])
            g['bufferViews'].append(dict(buffer=0,byteOffset=len(d),byteLength=a.nbytes))
            d.extend(a.tobytes())
            acc=dict(bufferView=vi,count=len(a),type=kind,componentType=5126)
            if kind=='SCALAR':acc.update(min=[0],max=[float(a[-1])])
            g['accessors'].append(acc)
            return len(g['accessors'])-1
        for label,tracks in poses.items():
            sam=[];channels=[]
            time=add(np.arange(lengths[label]+1)/fps,'SCALAR')
            for (idx,path),values in tracks.items():
                channels.append(dict(sampler=len(sam),target=dict(node=idx,path=path)))
                sam.append(dict(input=time,output=add(values,'VEC3' if path=='translation' else 'VEC4')))
            g['animations'].append(dict(name=label,samplers=sam,channels=channels))
        g['buffers'][0]['byteLength']=len(d)
        js=json.dumps(g,separators=(',',':')).encode()
        js+=b' '*(-len(js)%4)
        payload=struct.pack('<I4s',len(js),b'JSON')+js+struct.pack('<I4s',len(d),b'BIN\0')+d
        (out/file.name).write_bytes(struct.pack('<4sII',b'glTF',2,len(payload)+12)+payload)
if __name__=='__main__':bake()
