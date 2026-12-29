"""Clean Windows source build from a user-owned USA revision 0 ROM; no game assets enter Git."""
import argparse, hashlib, json, os, shutil, subprocess, sys
from pathlib import Path
from zipfile import ZipFile
ROOT=Path(__file__).resolve().parents[1];sys.path.insert(0,str(ROOT/'recomp/windows'))
from builder import download, bank_digest
ROM_SHA="9fb3c797f08fd69d7f52f1266d2f0ab6c37727a3b4e808910d5d5a9599b26986"
BANK_SHA="914e52a8de3dd4bf964ac48e43bf4ee8ca49e84865797a74faa9380d62674b8c"
def sha(path):
    with path.open('rb') as f:return hashlib.file_digest(f,'sha256').hexdigest()
def main():
    ap=argparse.ArgumentParser(description=__doc__);ap.add_argument('rom',type=Path);ap.add_argument('--toolchain',type=Path,required=True,help='MinGW root containing bin/cmake.exe and g++.exe');ap.add_argument('--cache',type=Path,help='Optional existing verified dependency archives');ap.add_argument('--jobs',type=int,default=4);ap.add_argument('--resume-ported',action='store_true',help='Resume an independently generated and fully verified host');a=ap.parse_args();rom=a.rom.resolve();tool=a.toolchain.resolve();assert rom.stat().st_size==64*1024*1024 and sha(rom)==ROM_SHA,'Wrong ROM revision';assert (tool/'bin/cmake.exe').is_file() and (tool/'bin/g++.exe').is_file(),'MinGW toolchain missing';assert 1<=a.jobs<=16
    os.chdir(ROOT);work=ROOT/'build/recomp';work.mkdir(parents=True,exist_ok=True);host=work/'host';desktop=work/'desktop';assert (not host.exists() or a.resume_ported) and not desktop.exists(),'Clean validation requires fresh host/desktop or a validated independently generated host.'
    lock=json.loads((ROOT/'recomp/windows/downloads.json').read_text());dep=work/'deps';dep.mkdir(exist_ok=True);cache=work/'portable';cache.mkdir(exist_ok=True)
    def obtain(name, destination):
        url,h=lock[name];dest=destination
        if dest.is_file() and sha(dest)==h:return dest
        if a.cache is not None:
            src=a.cache/name
            if name=='upstream':src=a.cache/'upstream.zip'
            if src.is_file() and sha(src)==h:
                dest.parent.mkdir(parents=True,exist_ok=True);shutil.copy2(src,dest);return dest
        got=download(cache,name,url,h);dest.parent.mkdir(parents=True,exist_ok=True);shutil.copy2(got,dest);return dest
    upstream=obtain('upstream',work/'upstream.zip');upstream_dir=work/'upstream-src';upstream_dir.mkdir(exist_ok=True)
    with ZipFile(upstream) as z:
        for name in z.namelist():
            if not (upstream_dir/name).resolve().is_relative_to(upstream_dir.resolve()):raise ValueError('Bad archive member')
        z.extractall(upstream_dir)
    roots=[x for x in upstream_dir.iterdir() if x.is_dir()];assert len(roots)==1;project=roots[0]
    for name in lock:
        if name.startswith('deps/'):obtain(name,work/name)
    gpu=work/'gpu-cache';gpu.mkdir(exist_ok=True)
    if a.cache is not None:
        for name in ('dxc_2026_11_26.zip','SDL3-devel-3.4.20-mingw.zip'):
            src=a.cache/'gpu'/name
            if src.is_file():shutil.copy2(src,gpu/name)
    env=os.environ.copy();env.update(PATH=str(tool/'bin')+os.pathsep+env['PATH'],RUSH_WINDOWS_ONLY='1',RUSH_JOBS=str(a.jobs),RUSH_DEPS=str(dep),RUSH_GAME_CONFIG=str(project/'config/game.toml'),RUSH_GPU_CACHE=str(gpu),PYTHONUTF8='1',RUSH_PLAY_DIR=str(work/'desktop/play'))
    def run(label,*args):
        print('\n### '+label,flush=True);subprocess.run([sys.executable,'-B','-u',*map(str,args)],cwd=ROOT,env=env,check=True)
    if not a.resume_ported:
        run('Generate verified title banks from local ROM','recomp/generate.py',project,rom,host)
        run('Prepare host','recomp/port.py')
    assert bank_digest(host/'title-banks')==BANK_SHA,'Unexpected generated bank digest after port preparation'
    print('All independently generated title banks match the approved build:',BANK_SHA,flush=True)
    run('Compile Encore Windows runtime','recomp/desktop/build.py','--runtime-only')
    run('Package ROM picker','recomp/package_picker.py','windows',work/'desktop/play')
    run('Audit final package','recomp/audit_picker.py','windows')
    print('Clean build completed:',work/'rom-picker/SonicRushEncore.exe',flush=True)
if __name__=='__main__':main()
