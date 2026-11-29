"""Append diagnostic code to initialized RW storage without moving original code.

The original self-relocator moves after the larger RW section. Only pointers
into BSS need their target offsets adjusted; original relocation sites stay put.
"""
import struct
from aif_codec import u32

RW_END=0xd744
RELOC_START=0xd7fc

def extend_operator(original, blob, capacity=0x1000):
    assert len(blob)<=capacity and capacity%16==0
    ro,rw=struct.unpack_from('>II',original,0x14)
    zi=u32(original,0x20)
    assert ro+rw==RW_END and len(original)==0xdbe0
    assert u32(original,4)==0xeb0035ce
    data=bytearray(original[:RW_END])+blob+bytes(capacity-len(blob))+original[RW_END:]
    struct.pack_into('>I',data,0x18,rw+capacity)
    struct.pack_into('>I',data,4,0xeb000000|((RW_END+capacity-12)//4))
    loc=RELOC_START; changed=[]; entries=[]
    while u32(original,loc)!=0xffffffff:
        site=u32(original,loc); value=u32(original,site)
        assert site<RW_END
        assert value<RW_END+zi
        entries.append(site)
        if value>=RW_END:
            struct.pack_into('>I',data,site,value+capacity)
            changed.append({'site':hex(site),'old_target':hex(value),'new_target':hex(value+capacity)})
        loc+=4
    assert loc+4==len(original)
    # Both old and new next-image searches stay below the supplied FS at0x38000.
    assert ro+rw+capacity+zi+u32(original,0xa8)<=0x10000
    return data, {'capacity':capacity,'BSS_pointer_updates':changed,'relocation_entries':entries}
