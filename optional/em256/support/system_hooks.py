"""Rebuild the tested system hooks from supplied original system modules."""
from pathlib import Path
import struct,subprocess,shutil,os
from aif_codec import decode,encode_resized,native_decode,u32
from extend_operator import extend_operator
WORK=None
def run(*args):
 return subprocess.run([str(a) for a in args],check=True,capture_output=True,text=True,cwd=WORK)
def bl(src,dst):
 assert (dst-src-8)%4==0
 return struct.pack('>I',0xeb000000|(((dst-src-8)//4)&0xffffff))
def assemble(name, start):
    obj=WORK/'tests'/f'{name}.o'; elf=WORK/'tests'/f'{name}.elf'
    run('clang','-target','armeb-none-eabi','-mcpu=arm7tdmi','-c',WORK/'tests'/f'{name}.s','-o',obj)
    run('ld.lld','--image-base=0',f'-Ttext={hex(start)}','--entry=marker',obj,'-o',elf)
    b=elf.read_bytes(); off=u32(b,32); size,count,index=struct.unpack_from('>HHH',b,46)
    sections=[struct.unpack_from('>10I',b,off+i*size) for i in range(count)]
    names=b[sections[index][4]:sections[index][4]+sections[index][5]]
    symbols={}
    for s in sections:
        assert s[1] not in (4,9) or not s[5]
        if names[s[0]:].split(b'\0')[0]==b'.text':
            assert s[3]==start; blob=b[s[4]:s[4]+s[5]]
        if s[1]==2:
            st=sections[s[6]]; strings=b[st[4]:st[4]+st[5]]
            for p in range(s[4],s[4]+s[5],s[9]):
                n,v,z,info,other,idx=struct.unpack_from('>IIIBBH',b,p)
                if info>>4==1 and idx: symbols[strings[n:].split(b'\0')[0].decode()]=v-start
    assert len(blob)%4==0 and symbols['marker']==0
    return blob,symbols

def extend_fs(original,blob):
    end=0x8768; capacity=(len(blob)+255)//256*256
    assert len(original)==0x8a94 and u32(original,4)==0xeb0021d7
    data=bytearray(original[:end])+blob+bytes(capacity-len(blob))+original[end:]
    struct.pack_into('>I',data,0x18,u32(original,0x18)+capacity)
    struct.pack_into('>I',data,0x20,u32(original,0x20)+0x2500)
    data[4:8]=bl(4,end+capacity)
    entries=[]; updates=[]
    for p in range(0x8820,len(original),4):
        site=u32(original,p)
        if site==0xffffffff: assert p+4==len(original); break
        value=u32(original,site); assert site<end and value<end+u32(original,0x20)
        entries.append(site)
        if value>=end:
            struct.pack_into('>I',data,site,value+capacity)
            updates.append({'site':site,'old':value,'new':value+capacity})
    assert len(entries)==156
    return data,{'capacity':capacity,'relocation_entries':entries,'BSS_pointer_updates':updates,'diagnostic_bss_start':end+capacity+u32(original,0x20),'diagnostic_bss_bytes':0x2500}

def parts(data):
    result=[];pos=8
    for _ in range(3):
        address,size=struct.unpack_from('>II',data,pos)
        image=data[pos+8:pos+8+size];pos+=8+size
        name=image[0xc0:0xe0].split(b'\0')[0].decode()
        result.append((name,address,image))
    assert data[pos:pos+8]==bytes(8)
    return result

def rebuild(raw, work):
    global WORK
    WORK=Path(work).resolve();WORK.mkdir(parents=True,exist_ok=True)
    shutil.copytree(Path(__file__).resolve().parents[1]/'tests',WORK/'tests')
    originals={n:im for n,a,im in parts(raw)}
    output=bytearray(raw[:8]); report=[];meta={}
    for name,address,current in parts(raw):
        new=current
        if name in ('Operator','FileSystem'):
            start=0xd744 if name=='Operator' else 0x8768
            blob,symbols=assemble('startup_trace22' if name=='Operator' else 'fs_header_trace22',start)
            original=decode(originals[name])[0]
            if name=='Operator':
                assert u32(original,0x914)==0xe5b02110 # Real boot-name field owner.
                patched,extension=extend_operator(original,blob,capacity=(len(blob)+255)//256*256)
                assert u32(original,0xb50)==0xebffffdc
                patched[0xb50:0xb54]=bl(0xb50,start)
                assert u32(original,0x2698)==0xe3520008
                patched[0x2698:0x269c]=struct.pack('>I',(int.from_bytes(bl(0x2698,start+symbols['pio_read_gate']),'big')&0xffffff)|0xea000000)
                hooks=[{'site':0xb50,'name':'marker','original':0xebffffdc},{'site':0x2698,'name':'pio_read_gate','original':0xe3520008}]
            else:
                patched,extension=extend_fs(original,blob)
                hooks=[{'site':site,'name':label,'original':old} for site,label,old in (
                    (0x3dac,'cache_mode_trace',0xe58d0054),
                    (0x779c,'open_trace',0xef030000),
                    (0x458c,'read_before',0xe1a00006),
                    (0x4594,'read_after',0xe3500000),
                    (0x3e30,'raw_io_trace',0xe3300000),
                    (0x787c,'file_read_trace',0xe1b05000),
                    (0x7880,'f0',0x4a00008b),(0x7800,'f1',0x3a0000b4),
                    (0x78a4,'f2',0x3a000081),(0x78b8,'f3',0x1a00007c),
                    (0x78d4,'f4',0xba000075),(0x7a8c,'f5',0x1a000008),
                    (0x77a8,'f6',0xba00011b),(0x77d0,'f7',0xba0000c4),
                    (0x7848,'f8',0x0a0000a3),(0x7978,'f9',0x0a00004d),
                    (0x7a90,'marker',0xe1580006))]
                for h in hooks:
                    site,old=h['site'],h['original']; assert u32(original,site)==old,(hex(site),hex(u32(original,site)))
                    ins=(int.from_bytes(bl(site,start+symbols[h['name']]),'big')&0xffffff)|(old&0xf0000000)|0x0a000000
                    struct.pack_into('>I',patched,site,ins)
            new=encode_resized(originals[name],patched)
            for load in ((0x28000,0x50000) if name=='Operator' else (0x38000,0x60000)):
                assert native_decode(new,load)==patched
            assert patched.count(b'EM256 TEST22')==1 and not any(x in patched for x in (b'EM256 TEST11',b'EM256 TEST12',b'EM256 TEST13',b'EM256 TEST14',b'EM256 TEST15',b'EM256 TEST16',b'EM256 TEST17',b'EM256 TEST18',b'EM256 TEST19',b'EM256 TEST20',b'EM256 TEST21'))
            (WORK/f'{name}-expanded.aif').write_bytes(patched)
            (WORK/f'{name}-compressed.aif').write_bytes(new)
            (WORK/f'{name}-trace.bin').write_bytes(blob)
            meta[name]={'rw_end':start,'blob_bytes':len(blob),'symbols':symbols,'extension':extension,'hooks':hooks}
        output.extend(struct.pack('>II',address,len(new)));output.extend(new)
        report.append({'name':name,'previous_size':len(current),'size':len(new),'changed':new!=current})
    output.extend(bytes(8))
    while len(output)%16:output.append(0)
    struct.pack_into('>I',output,4,len(output));output.extend(bytes(64))
    return bytes(output)
