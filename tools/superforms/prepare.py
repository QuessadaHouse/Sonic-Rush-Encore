"""Prepare the local forms using only the verified private ROM and packaged dependencies."""
from pathlib import Path
import hashlib,os,subprocess,sys,tempfile,zipfile
base=Path(__file__).resolve().parent
rom=Path(sys.argv[1]).resolve(strict=True)
home=rom.parent
names=['sr_super_son.bin','sr_super_blz.bin','sr_super_transform.bin','sr_super_result_pose.bin']
with tempfile.TemporaryDirectory(dir=home,prefix='.forms-') as tmp:
    root=Path(tmp)
    with zipfile.ZipFile(base/'numpy-runtime.zip') as z:
        z.extractall(root/'lib')
    env=dict(os.environ,OPENBLAS_NUM_THREADS='1')
    subprocess.run([sys.executable,'-I','-B',str(base/'generate.py'),str(rom),str(root/'out'),'--numpy-path',str(root/'lib')],check=True,env=env,stdout=subprocess.DEVNULL)
    for name in names:
        dest=home/name
        if dest.is_symlink() or dest.is_junction():
            raise RuntimeError('Redirected destination: '+name)
        if dest.exists() and (not dest.is_file() or dest.stat().st_size>200000 or dest.read_bytes()!=(root/'out'/name).read_bytes()):
            raise RuntimeError('Conflicting file preserved: '+name)
    for name in names:
        if not (home/name).exists():
            (root/'out'/name).rename(home/name)
