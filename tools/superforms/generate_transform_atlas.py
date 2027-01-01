#!/usr/bin/env python3
"""Build a private, offline atlas of the original Rush emerald geometry.

Only reads fourteen small standalone game models from the owner's USA ROM.
No BPS, network, audio, third-party art or embedded model data. This script
references the already-vendored MIT Nitro model parser and only generates a
private derived atlas beside the user's local runtime. No assets in git.
"""
import argparse
import hashlib
import math
import struct
import sys
import zlib
from pathlib import Path

SIDE=20
VIEWS=8
ROM_SHA256="9fb3c797f08fd69d7f52f1266d2f0ab6c37727a3b4e808910d5d5a9599b26986"
# Standalone native models (not the giant Extra combined scene model).
# Coordinates, triangle commands and material colors are read from ROM.
MODELS=[
(0xe91200,3848,"8c36159f6f6bc421ea631ad4350a1b6288cb8cba69f0624171954ac30a86698f"),
(0xe92200,3848,"2a6997f22f60614cd115bd7b21836278325265921efca235a71737ca38bb2d29"),
(0xe93200,3848,"627b9d759756342b75496c236dfb9b3a98d1bb5cc0621f63f059d68e5ff672b4"),
(0xe94200,3848,"568151647f183138bfdbb9cb6402d853f915f462f6bec42ea4ea53b905b11bd9"),
(0xe95200,3848,"b5ff3350cc91814140987dd4059774e10d3a00318acd3e3ad4bdf1b25e4137c7"),
(0xe96200,3848,"06c1ca45bbffff4e2a34bf3b4def45ac9ee0ab1c1dac97fb2afd167a60d2e050"),
(0xe97200,3848,"4117c0831e2ed468c0667b5525210818ae28bedf455fe9dd59956aeaf82bd2e0"),
(0xd17800,4800,"0550a2487f57e69d0a4f1e0b6a035c4ebefbf436341e385711035e411e7da323"),
(0xd18c00,4768,"c4f9b37864ba5ec0fbd38b83bab9ac954b475559528b2939820a93bcb4e53384"),
(0xd1a000,4756,"c2a75a2b5faa0cb2c0580a7d494effd42e379be768f486a98b307ebcab93e8dd"),
(0xd1b400,4756,"8e4a249a006174c2817c0f3fab695a919eec9fda1a58d6a164e9d23a32d7baf6"),
(0xd1c800,4780,"bd6f90cf395541ea2adc0724967b8cb840c04f1f52329c0ee1c601bb730512d6"),
(0xd1dc00,4776,"9246565ea865699ebf4529f7a8468361ad51043af35cfb40e15b220dc5316b8f"),
(0xd1f000,4756,"094f7085dd4445de21c1443e238d7bfb43d9740fd97e3e9e8e293aff4084fd9d"),
]

def signed(v,b):
    v&=(1<<b)-1
    return v-(1<<b) if v&(1<<(b-1)) else v

def triangles(model,N):
    assert model.numShp==2 and model.numMat==2 and model.posScale==4096
    assert model.mats[0]['texImage']==0
    out=[];verts=[];primitive=None;x=y=z=0
    for c,p in N.dl_parse(model.shps[0]['dl']):
        if c==0x40: assert primitive is None;primitive=p[0];verts=[]
        elif c==0x41:
            assert primitive in range(4)
            n=len(verts)
            if primitive==0:
                assert n%3==0;idx=[(i,i+1,i+2) for i in range(0,n,3)]
            elif primitive==1:
                assert n%4==0;idx=[t for i in range(0,n,4) for t in [(i,i+1,i+2),(i,i+2,i+3)]]
            elif primitive==2:
                idx=[(i,i+1,i+2) for i in range(n-2)]
            else:
                assert n%2==0;idx=[t for i in range(0,n-2,2) for t in [(i,i+1,i+3),(i,i+3,i+2)]]
            out += [tuple(verts[j] for j in i) for i in idx];primitive=None
        elif c==0x23:x,y,z=signed(p[0],16),signed(p[0]>>16,16),signed(p[1],16)
        elif c==0x24:x,y,z=[signed(p[0]>>(10*i),10)*64 for i in range(3)]
        elif c==0x25:x,y=signed(p[0],16),signed(p[0]>>16,16)
        elif c==0x26:x,z=signed(p[0],16),signed(p[0]>>16,16)
        elif c==0x27:y,z=signed(p[0],16),signed(p[0]>>16,16)
        elif c==0x28:x+=signed(p[0],10);y+=signed(p[0]>>10,10);z+=signed(p[0]>>20,10)
        elif c in (0,0x21):continue
        else:raise ValueError("Unexpected gem display command "+hex(c))
        if 0x23<=c<=0x28:assert primitive is not None;verts.append((x,y,z))
    assert primitive is None and len(out)>10
    return out

def render(tris,color,angle):
    allv=[v for t in tris for v in t]
    center=[(max(v[i] for v in allv)+min(v[i] for v in allv))/2 for i in range(3)]
    radius=max(math.dist(v,center) for v in allv);scale=8.7/radius
    ca,sa=math.cos(angle),math.sin(angle);tilt=.24;ct,st=math.cos(tilt),math.sin(tilt)
    def project(v):
        x,y,z=(v[i]-center[i] for i in range(3))
        x,z=x*ca+z*sa,-x*sa+z*ca;y,z=y*ct-z*st,y*st+z*ct
        return (x*scale+SIDE/2,-y*scale+SIDE/2,z*scale)
    rgb=[(color>>(5*i)&31)*255/31 for i in range(3)]
    pixels=[0]*(SIDE*SIDE);depth=[-1e9]*len(pixels)
    def edge(a,b,c):return (b[0]-a[0])*(c[1]-a[1])-(b[1]-a[1])*(c[0]-a[0])
    for t in tris:
        a,b,c=map(project,t);det=edge(a,b,c)
        if abs(det)<1e-6:continue
        u=[b[i]-a[i] for i in range(3)];v=[c[i]-a[i] for i in range(3)]
        n=(u[1]*v[2]-u[2]*v[1],u[2]*v[0]-u[0]*v[2],u[0]*v[1]-u[1]*v[0])
        if n[2]<0:n=tuple(-q for q in n)
        light=max(0,(-.38*n[0]-.35*n[1]+.856*n[2])/max(math.sqrt(sum(q*q for q in n)),1e-9))
        # Reconstruct faceted lighting from native geometry and material.
        shade=.42+.64*light;glint=max(0,(light-.78)/.22)*.30
        r,g,bl=(int(min(255,max(0,q*shade+255*glint))) for q in rgb)
        for y in range(max(0,int(min(a[1],b[1],c[1]))),min(SIDE,math.ceil(max(a[1],b[1],c[1])))):
            for x in range(max(0,int(min(a[0],b[0],c[0]))),min(SIDE,math.ceil(max(a[0],b[0],c[0])))):
                p=(x+.5,y+.5);w0=edge(b,c,p)/det;w1=edge(c,a,p)/det;w2=1-w0-w1
                if min(w0,w1,w2)<-1e-6:continue
                z=w0*a[2]+w1*b[2]+w2*c[2];idx=y*SIDE+x
                if z>depth[idx]:depth[idx]=z;pixels[idx]=(255<<24)|(r<<16)|(g<<8)|bl
    assert 35<sum(bool(p) for p in pixels)<SIDE*SIDE
    assert len(set(pixels))>3
    return struct.pack('<%dI'%len(pixels),*pixels)

def generate(rom,reference):
    sys.dont_write_bytecode=True;sys.path.insert(0,str(reference))
    import nsbmd as N
    out=bytearray()
    with rom.open('rb') as f:
        assert rom.stat().st_size==67108864
        for off,n,sha in MODELS:
            f.seek(off);b=f.read(n)
            if hashlib.sha256(b).hexdigest()!=sha:raise ValueError('Unsupported model at '+hex(off))
            m=N.File(b).models[0];tri=triangles(m,N)
            for view in range(VIEWS):out+=render(tri,m.mats[0]['diffAmb']&0x7fff,view*math.tau/VIEWS)
        # Native A5I3 sparkle ring used by the Extra Emerald cutscene.
        f.seek(0xc87800);raw=f.read(82188)
        if hashlib.sha256(raw).hexdigest()!="dfd5e2e60a0681ae181b3a4103f09ee7bb60d55d8e970c64939f3c9e0483537a":raise ValueError('Unexpected Extra sparkle source')
        tex=N.File(raw).tex
        param=next(t[1] for t in tex['texs'] if t[0]=='sol_sparkle0')
        assert (param>>26)&7==6 and (param>>20)&7==3 and (param>>23)&7==3
        at=tex['ofs']+tex['texDataOfs']+(param&65535)*8
        # Original palette has all-white RGB, so preserve only its alpha.
        pa=tex['ofs']+tex['plDataOfs']+next(t[1] for t in tex['pls'] if t[0]=='sol_sparkle0_pl')*8
        assert struct.unpack_from('<8H',raw,pa)==(0x7fff,)*8
        alpha=bytes((c>>3)*255//31 for c in raw[at:at+4096])
        assert len(alpha)==4096 and min(alpha)==0 and max(alpha)==246
        out+=alpha
    return struct.pack('<4s5I',b'SRTX',2,14,VIEWS,SIDE,zlib.crc32(out))+out

def main():
    ap=argparse.ArgumentParser(description=__doc__);ap.add_argument('rom',type=Path);ap.add_argument('--reference',required=True,type=Path)
    ap.add_argument('--output',type=Path,help='Private atlas, must not already exist; omit for read-only verification')
    args=ap.parse_args();data=generate(args.rom,args.reference)
    print('PASS atlas:',len(data),'bytes, SHA256',hashlib.sha256(data).hexdigest())
    if args.output:
        with args.output.open('xb') as f:f.write(data)
if __name__=='__main__':main()


