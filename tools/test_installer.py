"""Private smoke/regression test of the clean Windows Encore package, with owner-supplied ROM."""
import argparse, hashlib, json, os, shutil, struct, subprocess, sys
from pathlib import Path
from zipfile import ZipFile
SHA='9fb3c797f08fd69d7f52f1266d2f0ab6c37727a3b4e808910d5d5a9599b26986'
LANGS={'en':'English','fr':'French','de':'German','it':'Italian','es':'Spanish','ja':'Japanese','pt-BR':'English'}
ASSETS=['game.nds','viewport-art.bin','lcd-font.bin','desktop-bars.bin','language-bars.bin','talk_m_eng.ptbr.bb','menus.ptbr.rum',*(f'controls-{x}.rum' for x in ('en','fr','de','it','es','ja'))]
def sha(p):
 with p.open('rb') as f:return hashlib.file_digest(f,'sha256').hexdigest()
def main():
 ap=argparse.ArgumentParser(description=__doc__);ap.add_argument('rom',type=Path);ap.add_argument('installer',type=Path);ap.add_argument('qa',type=Path);ap.add_argument('--approved',type=Path);a=ap.parse_args();rom=a.rom.resolve();exe=a.installer.resolve();qa=a.qa.resolve();assert sha(rom)==SHA;assert not qa.exists(),'Use a new private test folder';qa.mkdir(parents=True);root=Path(__file__).resolve().parents[1];local=qa/exe.name;shutil.copy2(exe,local);original={n:sha(a.approved/n) for n in ('game.nds','rush.sav','SonicRushRescreened.exe')} if a.approved else {};flags=getattr(subprocess,'CREATE_NO_WINDOW',0)
 def run(cmd,**kwargs):return subprocess.run(cmd,cwd=qa,creationflags=flags,timeout=120,**kwargs)
 # Invalid ROM test invokes the same generator used by the packaged picker; no modal error in unattended QA.
 invalid=qa/'invalid.nds';invalid.write_bytes(b'not a ROM');reject=run([sys.executable,'-B',str(root/'recomp/runtime_art.py'),str(invalid),str(qa/'invalid-output'),'--windows'],capture_output=True,text=True);assert reject.returncode!=0 and not (qa/'invalid-output').exists()
 run([str(local),str(rom),'--setup-only'],check=True);assert not (qa/'rush.sav').exists();checks={n:sha(qa/n)==sha(a.approved/n) for n in ASSETS} if a.approved else {n:(qa/n).is_file() for n in ASSETS};assert all(checks.values());print('Installer: exact',len(checks),'local outputs',flush=True)
 save=qa/'rush.sav';save.write_bytes(bytes(8192));prior=sha(save);run([str(local),str(qa/'game.nds'),'--setup-only'],check=True);assert sha(save)==prior
 runtime=qa/'.encore'/(qa/'.encore-art').read_text().strip()/'RushRuntime.exe';assert not list(runtime.parent.rglob('__pycache__')) and not list(runtime.parent.rglob('*.pyc')), 'Immutable runtime cache must not contain generated Python bytecode';assert runtime.is_file() and 'Sonic Rush Encore'.encode('utf-16le') in runtime.read_bytes();(qa/'options.inputs').write_bytes(struct.pack('<H',0)*720);data={'installer_sha256':sha(exe),'runtime_sha256':sha(runtime),'wrong_rom_rejected':True,'assets_match':checks,'relaunch_preserved_qa_save':True,'languages':{}};report=qa/'validation.json';report.write_text(json.dumps(data,indent=2))
 for lang, firmware in LANGS.items():
  (qa/'language.cfg').write_text(lang+'\n');env=os.environ.copy();env.update(RUSH_OPTIONS_TEST='1',RUSH_MENU_HEADLESS='1',RUSH_MENU_AUTO='1',NDS_3D_RENDERER='auto');res=run([str(runtime),'game.nds'],env=env,capture_output=True,text=True);log=(qa/'desktop.log').read_text(errors='replace');(qa/f'runtime-{lang}.log').write_text(log,encoding='utf8');row={'returncode':res.returncode,'cartridge_loaded':'[load] cartridge:' in log,'firmware_language':f'Game language: {firmware}' in log,'ptbr_overlay':'verified local dialogue overlay applied' in log,'menus_overlay':'verified local menu overlay applied' in log,'missing_artwork':'Desktop settings artwork missing' in log};assert row['returncode']==0 and row['cartridge_loaded'] and row['firmware_language'] and row['ptbr_overlay']==(lang=='pt-BR') and row['menus_overlay']==(lang=='pt-BR') and not row['missing_artwork'],(lang,row,log[-2000:]);data['languages'][lang]=row;report.write_text(json.dumps(data,indent=2));print(f'LANGUAGE PASS {len(data["languages"])}/7: {lang}',flush=True)
 assert all(sha(a.approved/n)==h for n,h in original.items());data['approved_installation_unchanged']=True;report.write_text(json.dumps(data,indent=2));print('CLEAN INSTALLER QA PASS',flush=True)
if __name__=='__main__':main()
