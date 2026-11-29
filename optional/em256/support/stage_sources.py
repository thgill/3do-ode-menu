from pathlib import Path
import hashlib,json,shutil,subprocess
root=Path(__file__).resolve().parents[3]
opt=root/'optional/em256'
for name,expected in json.loads((opt/'base-source.json').read_text()).items():
 p=root/'src'/name
 if expected is None:
  if p.exists(): raise SystemExit('New upstream file conflicts: '+name)
 elif not p.exists() or hashlib.sha256(p.read_bytes()).hexdigest()!=expected:
  raise SystemExit('Upstream source changed; review overlay first: '+name)
stage=root/'build/em256/source'
if stage.exists(): raise SystemExit('Use a fresh build/em256 directory; existing work will not be overwritten')
stage.mkdir(parents=True)
for name in ('src','assets_gen'): shutil.copytree(root/name,stage/name)
shutil.copytree(opt/'overlay',stage/'src',dirs_exist_ok=True)
subprocess.run(['git','apply','--unidiff-zero','--directory='+str(stage.relative_to(root)),str(opt/'menu.patch')],cwd=root,check=True)
