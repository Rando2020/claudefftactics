"""Check all V3 exports including frame-by-frame floor contact."""
from aldric_motion import load,read,out,base,lengths,matrices,np
ref={}
for path in sorted(out.glob('*.glb')):
    g,d=load(path)
    old,od=load(base/path.name)
    if 'skins' not in g:
        assert path.read_bytes()==(base/path.name).read_bytes()
        continue
    assert g['nodes']==old['nodes'] and g['meshes']==old['meshes']
    start=g['bufferViews'][-sum(1+len(c['channels']) for c in g['animations'])]['byteOffset']
    assert d[:start]==od[:start]
    assert len(d)==g['buffers'][0]['byteLength']
    assert [c['name'] for c in g['animations']]==list(lengths)
    inv=read(g,d,g['skins'][0]['inverseBindMatrices']).reshape(-1,4,4).transpose(0,2,1)
    if path.stem=='Aldric':
        prim=[(m['name'],p['attributes']) for m in g['meshes'] for p in m['primitives']]
        P,J,W=[np.vstack([read(g,d,a[key]) for _,a in prim]) for key in ('POSITION','JOINTS_0','WEIGHTS_0')]
        P=np.c_[P,np.ones(len(P))]
        boots=np.concatenate([np.full(len(read(g,d,a['POSITION'])),m=='Boots') for m,a in prim])
    for clip in g['animations']:
        name=clip['name'];count=lengths[name]
        tracks={}
        for channel in clip['channels']:
            node=channel['target']['node'];kind=channel['target']['path']
            s=clip['samplers'][channel['sampler']]
            q=read(g,d,s['output'])
            assert np.allclose(read(g,d,s['input']).ravel(),np.arange(count+1)/30)
            assert len(q)==count+1 and np.isfinite(q).all()
            if kind=='rotation':
                assert np.allclose(np.linalg.norm(q,axis=1),1)
                assert np.all((q[:-1]*q[1:]).sum(1)>0)
            if name!='Death':assert np.allclose(q[0],q[-1],atol=1e-6),name
            key=(name,node,kind)
            assert np.array_equal(ref.setdefault(key,q),q)
            tracks[node,kind]=q
        if path.stem!='Aldric':continue
        heights=[]
        for i in range(count+1):
            M=matrices(g,dict(tracks,_inv=inv),i)
            Y=np.einsum('ni,ni->n',P,np.einsum('nij,ni->nj',M[J,1,:],W))
            assert Y.min()>=-1e-5,(name,i,Y.min())
            heights.append(Y[boots].min())
        if name not in ('Jump','Run'):assert max(heights)<.0021,name
        if name=='Jump':assert max(heights)>.45 and heights[-1]<.0021
        print(name,count+1,'keys, boot height range',np.round([min(heights),max(heights)],4))
    print(path.name,'PASS')
assert len(list(out.glob('*.glb')))==9
