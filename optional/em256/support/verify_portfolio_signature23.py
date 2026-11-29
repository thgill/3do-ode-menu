"""Verify a signed AIF using Portfolio RSACheck's header normalization.
Reference: portfolio_os/src/dipir/rsadipir.c RSACheck: clear SignatureLen
before MD5. Uses public RSA modular exponentiation, not a signing roundtrip.
"""
from pathlib import Path
import hashlib,struct,sys
N=int('B19462B00D8D6E1EC909AB385E06FE034BFD282E9FFDC584838C15F12593DD1E3A8B5626F1B9D0ED0C384EF6C5D14512BD72DDB85B44080E0472C03D0AFC4C97',16)
PREFIX='1ffffffffffffffffffffffffffffffffffffffffffffffffffffff003020300c06082a864886f70d020505000410'
def verify(data):
 if len(data)<256:return False
 off,length=struct.unpack_from('>II',data,0xb0)
 if length!=64 or off<256 or off+length!=len(data):return False
 if not struct.unpack_from('>I',data,0x2c)[0]&0x40000000:return False
 # This verifier handles the system-key branch, including privileged modules.
 if data[0xa4]&4:return False
 normalized=bytearray(data[:off]);normalized[0xb4:0xb8]=bytes(4)
 expected=int(PREFIX+hashlib.md5(normalized).hexdigest(),16)
 return pow(int.from_bytes(data[off:],'big'),65537,N)==expected
if __name__=='__main__':
 ok=True
 for name in sys.argv[1:]:
  good=verify(Path(name).read_bytes());print(('PASS ' if good else 'FAIL ')+name);ok &= good
 sys.exit(0 if ok else 1)
