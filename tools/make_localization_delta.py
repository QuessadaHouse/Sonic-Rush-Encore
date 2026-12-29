"""Maintainer-only: generate small ROM-dependent deltas from approved local overlays."""
import argparse, base64, hashlib, json, struct, sys, zlib
from pathlib import Path
sys.path.insert(0,str(Path(__file__).resolve().parents[1]/'recomp'))
from encore_assets import SHA, digest, language_base, restore
from viewport_art import Rom

def delta(base,target):
    # Copy spans from verified base; literal spans only where no useful match exists.
    # Limit repeated tokens so repetitive atlas data does not blow up the index.
    width=12; index={}
    for i in range(0,max(0,len(base)-width+1)):
        key=base[i:i+width]; values=index.get(key)
        if values is None:index[key]=[i]
        elif len(values)<4:values.append(i)
    stream=bytearray(); literals=bytearray(); k=0; referenced=0
    def flush():
        if literals:
            stream.extend(b'\x01'+struct.pack('<I',len(literals))+literals);literals.clear()
    while k<len(target):
        best=(0,0)
        candidates=list(index.get(target[k:k+width],()))
        if k+width<=len(base) and base[k:k+width]==target[k:k+width]:candidates.insert(0,k)
        for off in candidates:
            limit=min(len(base)-off,len(target)-k); n=width
            while n+128<=limit and base[off+n:off+n+128]==target[k+n:k+n+128]:n+=128
            while n<limit and base[off+n]==target[k+n]:n+=1
            if n>best[1]:best=(off,n)
            if n==limit and limit==len(target)-k:break
        if best[1]>=width:
            flush();stream.extend(b'\x00'+struct.pack('<II',*best));k+=best[1];referenced+=best[1]
        else:literals.append(target[k]);k+=1
    flush(); entry={'size':len(target),'sha256':digest(target),'base_sha256':digest(base),'copied_bytes':referenced,'delta':base64.b64encode(zlib.compress(stream,9)).decode('ascii')};assert restore(base,entry)==target;return entry

def main():
    a=argparse.ArgumentParser(description=__doc__);a.add_argument('rom',type=Path);a.add_argument('approved',type=Path);a.add_argument('out',type=Path);args=a.parse_args();r=Rom.load(args.rom);assert digest(r.data)==SHA
    files={}; target=(args.approved/'talk_m_eng.ptbr.bb').read_bytes(); e=next(e for e in r.files if e.path.endswith('/talk_m_eng.bb'));files['talk_m_eng.ptbr.bb']={**delta(r.data[e.start:e.end],target),'start':e.start,'end':e.end}
    target=(args.approved/'language-bars.bin').read_bytes();files['language-bars.bin']=delta(language_base(r),target)
    for name in ['menus.ptbr.rum',*(f'controls-{x}.rum' for x in ('en','fr','de','it','es','ja'))]:
        target=(args.approved/name).read_bytes();assert target[:4]==b'RUM1';n,=struct.unpack_from('<I',target,4);i=8;entries=[]
        for _ in range(n):
            fid,a,b,length=struct.unpack_from('<IIII',target,i);i+=16;value=target[i:i+length];i+=length;assert 0<=a<b<=len(r.data);entries.append({**delta(r.data[a:b],value),'id':fid,'start':a,'end':b})
        assert i==len(target);files[name]={'entries':entries,'sha256':digest(target),'size':len(target)}
    args.out.write_text(json.dumps({'rom_sha256':SHA,'files':files},separators=(',',':')),encoding='utf8');print('ROM-dependent patch bytes:',args.out.stat().st_size)
    for n,e in files.items():print(n,e['size'],sum(v['copied_bytes'] for v in e['entries']) if 'entries'in e else e['copied_bytes'])
if __name__=='__main__':main()
