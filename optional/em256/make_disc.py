#!/usr/bin/env python3
"""Build the optional EM256 image from user-supplied original files. Never overwrite."""
from pathlib import Path
import argparse,hashlib,json,shutil,subprocess,tempfile,sys,struct
OPT=Path(__file__).resolve().parent
ROOT=OPT.parents[1]
sys.path.insert(0,str(OPT/'support'))
from system_hooks import rebuild,assemble,bl
import system_hooks
sha=lambda b:hashlib.sha256(b).hexdigest()
BASE='426aeda4903d91aa769b1c110199f99ce180285cd2bb44b60a4eba238beba1df'
DRIVER='3fb7a7b97794178150e84f86d9c35340d647db5a13e741c92f9cddc3fe0fe364'
def run(*args): subprocess.run([str(a) for a in args],check=True)
def main():
 ap=argparse.ArgumentParser(description=__doc__)
 ap.add_argument('original',type=Path);ap.add_argument('storage_driver',type=Path);ap.add_argument('output',type=Path);ap.add_argument('--tool',default='3dt')
 args=ap.parse_args();output=args.output.resolve()
 if output.exists():raise SystemExit('Refusing to overwrite output')
 if sha(args.original.read_bytes())!=BASE:raise SystemExit('Original menu ISO hash does not match supported baseline')
 if sha(args.storage_driver.read_bytes())!=DRIVER:raise SystemExit('StorageDriver hash does not match supported Panasonic driver')
 menu=ROOT/'build/em256/menu/LaunchMe';host=ROOT/'build/em256/host/GameHost'
 for p in (menu,host):
  if not p.is_file():raise SystemExit('Run optional/em256/build.sh first')
 with tempfile.TemporaryDirectory(prefix='em256-build-') as temp:
  work=Path(temp);stage=work/'disc';run(args.tool,'unpack',args.original.resolve(),'-o',stage)
  osfile=stage/'System/Kernel/os_code';osfile.write_bytes(rebuild(osfile.read_bytes(),work/'hooks'))
  loader=stage/'System/Kernel/boot_code';run(args.tool,'decrypt-file',loader)
  data=bytearray(loader.read_bytes())
  if data[:4]!=bytes.fromhex('e1a00000') or data[0xa0:0x110]!=bytes(0x70):raise SystemExit('Unexpected loader baseline')
  # Preserve the tested initialization delay; render its old colour marker black.
  code,_=assemble('loader_marker',0)
  code=code.replace(bytes.fromhex('7c1f7c1f'),bytes(4))
  if len(code)>0x70:raise SystemExit('Loader extension too large')
  data[0xa0:0xa0+len(code)]=code;data[:4]=bl(0,0xa0);data[0x94:0x96]=bytes([2,5])
  loader.write_bytes(data);run(args.tool,'encrypt-file',loader)
  shutil.copyfile(menu,stage/'Menu');shutil.copyfile(host,stage/'LaunchMe')
  shutil.copyfile(args.storage_driver,stage/'System/Drivers/StorageDriver')
  (stage/'AppStartup').write_bytes(b'maxmem\r$drivers/ode&\rfg\r')
  for name in ('Disc label','rom_tags'):
   recipe=json.loads((OPT/(name.replace(' ','-')+'-edits.json')).read_text());data=bytearray((stage/name).read_bytes())
   if sha(data)!=recipe['source_sha256']:raise SystemExit('Unexpected '+name)
   data.extend(bytes(max(0,recipe['size']-len(data))))
   for e in recipe['edits']:
    if e['old'] is not None and data[e['offset']]!=e['old']:raise SystemExit('Baseline edit mismatch')
    data[e['offset']]=e['new']
   (stage/name).write_bytes(data[:recipe['size']])
  shutil.copyfile(OPT/'layout.json',stage/'layout.json')
  candidate=work/'boot.iso';run(args.tool,'pack',stage,'--layout',stage/'layout.json','-o',candidate,'--mark','false','--billstuff-romtag')
  run(args.tool,'verify',candidate);readback=work/'readback';run(args.tool,'unpack',candidate,'-o',readback)
  expected=json.loads((OPT/'tested-payloads.json').read_text())
  actual={str(p.relative_to(readback)):sha(p.read_bytes()) for p in readback.rglob('*') if p.is_file() and p.name!='layout.json'}
  if actual!=expected:
   changed=sorted(k for k in set(actual)|set(expected) if actual.get(k)!=expected.get(k))
   raise SystemExit('Rebuild differs from hardware-tested payloads: '+', '.join(changed))
  output.parent.mkdir(parents=True,exist_ok=True)
  with output.open('xb') as f:f.write(candidate.read_bytes())
  print('All payloads match tested build. SHA256',sha(output.read_bytes()))
if __name__=='__main__':main()
