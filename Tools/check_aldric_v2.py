import numpy as np,json,struct,pathlib
def open_model(name):
 b=pathlib.Path('Saved/AldricV2/'+name+'.glb').read_bytes()
 assert struct.unpack_from('<I',b,8)[0]==len(b)
 end=20+struct.unpack_from('<I',b,12)[0];g=json.loads(b[20:end]);d=b[end+8:]
 def read(i):
    a=g['accessors'][i];v=g['bufferViews'][a['bufferView']]
    x=np.frombuffer(d[v['byteOffset']:v['byteOffset']+v['byteLength']],'<f4' if a['componentType']==5126 else '<u2').reshape(a['count'],-1).astype(float)
    assert np.isfinite(x).all()
    return x
 for m in g['meshes']:
    for prim in m['primitives']:
        a=prim['attributes']
        assert read(prim['indices']).max()<len(read(a['POSITION']))
        n=read(a['NORMAL'])
        assert np.allclose(np.linalg.norm(n,axis=1),1),m['name']
        if 'skins' in g:
            assert np.allclose(read(a['WEIGHTS_0']).sum(1),1)
            assert read(a['JOINTS_0']).max()<43
 return g,read
for file in ['Aldric_Body','Aldric']:
 g,r=open_model(file)
 inv=r(g['skins'][0]['inverseBindMatrices'])[:,12:15]
 def check(j,p):
    node=g['nodes'][j];p=p+node['translation'];assert np.allclose(p,-inv[j],atol=1e-6)
    for k in node.get('children',[]):check(k,p)
 check(0,np.zeros(3))
 for c in g['animations']:
    for s in c['samplers']:
        assert np.all(np.diff(r(s['input']).flatten())>0)
        assert np.allclose(np.linalg.norm(r(s['output']),axis=1),1)
 print(file,'PASS')
for gear,j in [('Sword','gripR'),('Shield','gripL')]:
 h,t=open_model(gear)
 pos=-inv[[n['name'] for n in g['nodes']].index(j)]
 full=next(m for m in g['meshes'] if m['name']==gear)
 for a,b in zip(full['primitives'],h['meshes'][0]['primitives']):
    assert np.allclose(r(a['attributes']['POSITION']),t(b['attributes']['POSITION'])+pos,atol=1e-6)
 print(gear,'PASS')
g,r=open_model('Aldric_Body')
pieces=[open_model('Part_'+k) for k in ['Base','Headgear','Shoulders','Arms','Feet']]
for h,t in pieces:
 assert h['nodes'][:43]==g['nodes'][:43]
 for m in h['meshes']:
    ref=next(x for x in g['meshes'] if x['name']==m['name'])
    for a,b in zip(m['primitives'],ref['primitives']):
        for key,v in a['attributes'].items():
            assert np.array_equal(t(v),r(b['attributes'][key]))
assert sorted(m['name'] for h,t in pieces for m in h['meshes'])==sorted(m['name'] for m in g['meshes'])
print('Five modular sections PASS')


g,r=open_model('Aldric')
assert {c['name'] for c in g['animations']}=={'Cut','Guard','Breathe','Stride','Recoil','ShieldBash'}
for c in g['animations']:
    keys=set()
    for ch in c['channels']:
        target=ch['target']['node']
        assert target in g['skins'][0]['joints'] and target not in keys
        keys.add(target)
        sampler=c['samplers'][ch['sampler']]
        q=r(sampler['output'])
        assert len(q)==len(r(sampler['input']))
        assert np.allclose(q[0],q[-1])
        assert np.all((q[:-1]*q[1:]).sum(1)>0)
for m in g['meshes']:
    for pr in m['primitives']:
        a=pr['attributes']
        if 'TEXCOORD_0' in a:
            uv=r(a['TEXCOORD_0'])
            assert uv.min()>=0 and uv.max()<=1
        if m['name'] in ('Sword','Shield'):
            grip='gripR' if m['name']=='Sword' else 'gripL'
            assert np.all(r(a['WEIGHTS_0'])[:,0]==1)
            assert np.all(r(a['JOINTS_0'])[:,0]==[n['name'] for n in g['nodes']].index(grip))
print('Animation channels, endpoints, texture bounds and grip weights PASS')
