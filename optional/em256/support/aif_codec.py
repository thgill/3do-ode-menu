"""Read/rebuild these supplied 3DO AIF compressed streams using their own tables.

This is a narrow diagnostic codec for the observed ARM decompressor, not a
general AIF implementation. Native ARM decompression is the validation oracle.
"""
import struct
from unicorn import Uc, UC_ARCH_ARM, UC_MODE_ARM, UC_MODE_BIG_ENDIAN
from unicorn.arm_const import UC_ARM_REG_CPSR, UC_ARM_REG_SP, UC_ARM_REG_PC

def u32(b, p):
    return struct.unpack_from('>I', b, p)[0]

def decode(image):
    instruction = u32(image, 0)
    assert instruction >> 24 == 0xeb
    target = 8 + (instruction & 0xffffff) * 4
    assert image[target:target+4] == bytes.fromhex('ea000003')
    count = u32(image, 0x100)
    p = 0x104
    table = bytearray()
    for _ in range(96):
        flags = image[p]; p += 1
        for bit in range(8):
            if flags & (1 << bit):
                table.append(0)
            else:
                table.append(image[p]); p += 1
    table_end = p
    decoded = bytearray()
    prev = 0
    for _ in range(count):
        flags = image[p]; p += 1
        for bit in range(0, 8, 2):
            selector = (flags >> bit) & 3
            if selector:
                value = table[(selector-1)*256+prev]
            else:
                value = image[p]; p += 1
            decoded.append(value)
            prev = value
    assert not any(image[p:target]), 'Unexpected data between stream and decoder'
    assert len(decoded)+0x100 == u32(image, target+12)
    expanded = bytearray(image[:0x100] + decoded)
    expanded[:4] = bytes.fromhex('e1a00000')
    return expanded, bytes(table), table_end, target

def native_decode(image, base=0x28000):
    target = 8 + (u32(image, 0) & 0xffffff) * 4
    size = u32(image, target+12)
    uc = Uc(UC_ARCH_ARM, UC_MODE_ARM | UC_MODE_BIG_ENDIAN)
    uc.mem_map(0, 0x200000)
    uc.mem_write(base, bytes(image))
    uc.reg_write(UC_ARM_REG_CPSR, 0x2d3)
    uc.reg_write(UC_ARM_REG_SP, 0x170000)
    uc.emu_start(base, base+4, count=5000000)
    assert uc.reg_read(UC_ARM_REG_PC) == base+4
    return bytes(uc.mem_read(base, size))

def encode(original, expanded):
    old, table, table_end, old_target = decode(original)
    assert len(expanded) == len(old)
    # Keep table encoding and compressed output length word exactly as supplied.
    stream = bytearray(original[0x100:table_end])
    prev = 0
    for offset in range(0x100, len(expanded), 4):
        flags = 0
        literals = bytearray()
        for bit, value in enumerate(expanded[offset:offset+4]):
            selector = next((n for n in (1, 2, 3)
                             if table[(n-1)*256+prev] == value), 0)
            flags |= selector << (bit*2)
            if selector == 0:
                literals.append(value)
            prev = value
        stream.append(flags)
        stream.extend(literals)
    while len(stream) % 4:
        stream.append(0)
    new_target = 0x100 + len(stream)
    result = bytearray(expanded[:0x100]) + stream + original[old_target:]
    struct.pack_into('>I', result, 0, 0xeb000000 | ((new_target-8)//4))
    assert u32(original, old_target+8) == old_target
    struct.pack_into('>I', result, new_target+8, new_target)
    # Preserve the decoder's scratch-code destination above the expanded data.
    struct.pack_into('>I', result, new_target+16,
                     u32(original, old_target+16) + old_target-new_target)
    assert decode(result)[0] == expanded
    return bytes(result)

def encode_resized(original, expanded):
    """Encode an expanded image whose initialized data was deliberately extended."""
    old, table, table_end, old_target = decode(original)
    assert len(expanded) >= 0x100 and len(expanded) % 4 == 0
    stream = bytearray(original[0x100:table_end])
    struct.pack_into('>I', stream, 0, (len(expanded)-0x100)//4)
    prev = 0
    for offset in range(0x100, len(expanded), 4):
        flags = 0; literals = bytearray()
        for bit, value in enumerate(expanded[offset:offset+4]):
            selector = next((n for n in (1,2,3) if table[(n-1)*256+prev]==value),0)
            flags |= selector << (bit*2)
            if not selector: literals.append(value)
            prev = value
        stream.append(flags); stream.extend(literals)
    while len(stream)%4: stream.append(0)
    target=0x100+len(stream)
    result=bytearray(expanded[:0x100])+stream+original[old_target:]
    struct.pack_into('>I',result,0,0xeb000000|((target-8)//4))
    struct.pack_into('>I',result,target+8,target)
    struct.pack_into('>I',result,target+12,len(expanded))
    scratch_gap=old_target+u32(original,old_target+16)-len(old)
    struct.pack_into('>I',result,target+16,len(expanded)+scratch_gap-target)
    assert decode(result)[0]==expanded
    return bytes(result)
