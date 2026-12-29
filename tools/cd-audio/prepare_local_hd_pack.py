"""Prepare a private optional PCM pack from FLAC files already supplied by the local user.
No assets are downloaded, and no music is included with this program.
"""
import argparse, json, pathlib, shutil, subprocess, tempfile, os
SOURCE_TRACKS={"z3s":"17. Ethno Circus.flac","z4s":"14. Ska Cha Cha.flac","z5s":"26. Jeh Jeh Rocket.flac","z7s":"32. What U Need.flac","z3b":"18. Ethno Circus (Blazy Mix).flac","z4b":"15. Ska Cha Cha (Blazy Mix).flac","z5b":"27. Jeh Jeh Rocket (Blazy Mix).flac","z7b":"33. What U Need (Blazy Mix).flac","z2b":"23. Back 2 Back (Blazy Mix).flac","z6b":"30. Get Edgy (Blazy Mix).flac","menu":"10. What U Need is Remix.flac"}
def fnv64(path):
    h=0xcbf29ce484222325
    with path.open('rb') as f:
        while chunk:=f.read(1024*1024):
            for b in chunk:h=((h^b)*0x100000001b3)&0xffffffffffffffff
    return f'{h:016x}'
def main():
    p=argparse.ArgumentParser(description=__doc__);p.add_argument('album',type=pathlib.Path,help='Directory of your own local FLAC files');p.add_argument('runtime',type=pathlib.Path,help='Private runtime directory');p.add_argument('--ffmpeg',default=shutil.which('ffmpeg'));a=p.parse_args()
    if not a.ffmpeg: p.error('Local ffmpeg executable not found; provide --ffmpeg PATH. No download is performed.')
    album=a.album.resolve();runtime=a.runtime.resolve();m=json.loads(pathlib.Path(__file__).with_name('verified_manifest.json').read_text(encoding='utf-8'));runtime.mkdir(parents=True,exist_ok=True)
    for row in m:
        cid=row['id'];name=SOURCE_TRACKS.get(cid);src=album/name if name else None
        if row.get('status')!='verified' or not src or not src.is_file():print(f'{cid}: absent or uncertified, original game audio retained.');continue
        dest=runtime/row['filename'];assert dest.parent==runtime and dest.suffix=='.s16le'
        if dest.is_file():
            if dest.stat().st_size==row['pcm_bytes'] and fnv64(dest)==row['pcm_hash']:print(f'{cid}: verified existing local pack.');continue
            print(f'{cid}: existing file differs; not overwritten.');continue
        with tempfile.TemporaryDirectory(prefix='rush-local-hd-',dir=runtime) as temp:
            tmp=pathlib.Path(temp)/'track.s16le';kwargs={'creationflags':getattr(subprocess,'CREATE_NO_WINDOW',0)} if os.name=='nt' else {}
            cmd=[str(a.ffmpeg),'-nostdin','-hide_banner','-loglevel','error','-i',str(src),'-map','0:a:0','-c:a','pcm_s16le','-f','s16le',str(tmp)]
            result=subprocess.run(cmd,**kwargs)
            if result.returncode or not tmp.is_file() or tmp.stat().st_size!=row['pcm_bytes'] or fnv64(tmp)!=row['pcm_hash']:
                print(f'{cid}: exact local PCM failed verification; original game audio retained.');continue
            if dest.exists():print(f'{cid}: destination appeared, no overwrite.');continue
            os.replace(tmp,dest);print(f'{cid}: verified private local pack ready.')
if __name__=='__main__':main()