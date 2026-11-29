"""Pad only unsigned AIF trailers that hit the captured JP MD5 boundary bug.

The original linker output and all declared AIF image sizes remain unchanged.
The added four 0xFF bytes are covered by the subsequent normal modbin signature.
Never accepts or strips an existing signature.
"""
from pathlib import Path
import hashlib
import json
import struct
import sys


def prepare(data):
    if len(data) < 256 or len(data) % 4:
        raise ValueError("Expected a word-aligned unsigned 3DO AIF")
    if struct.unpack_from(">I", data, 0x10)[0] != 0xef000011:
        raise ValueError("Unexpected AIF exit instruction")
    if struct.unpack_from(">I", data, 0xb4)[0]:
        raise ValueError("Refusing an already signed AIF")
    if data[-4:] != b"\xff" * 4:
        raise ValueError("Expected the original relocation terminator")
    return data + (b"\xff" * 4 if len(data) % 64 == 56 else b"")


if __name__ == "__main__":
    path = Path(sys.argv[1])
    original = path.read_bytes()
    result = prepare(original)
    if result != original:
        path.write_bytes(result)
    report = {"method": __doc__, "input_bytes": len(original),
              "input_sha256": hashlib.sha256(original).hexdigest(),
              "signed_padding_bytes": len(result)-len(original),
              "unsigned_bytes": len(result),
              "unsigned_sha256": hashlib.sha256(result).hexdigest(),
              "signed_input_remainder": len(result) % 64}
    path.with_suffix(path.suffix + ".unsigned-padding.json").write_text(
        json.dumps(report, indent=2) + "\n")
    print("JP signed-length guard:", len(result)-len(original), "padding bytes")
