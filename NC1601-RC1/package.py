"""Assemble the Windows kit from the tracked binaries without rebuilding."""
from pathlib import Path
from zipfile import ZipFile, ZIP_DEFLATED
import hashlib
import struct
import sys

kit = Path(__file__).resolve().parent
output = Path(sys.argv[1]) if len(sys.argv)>1 else kit.parent.parent / (kit.name + ".zip")
files = {name: kit/name for name in ("GUIDE.md", "flash.cmd", "nc1601.bin")}
for name in ("flash.cmd", "nc1601-web.bin"):
    files["WebNC/"+name] = kit.parent/"WebNC"/name
checks = []
with ZipFile(output, "w", ZIP_DEFLATED) as z:
    for name, path in files.items():
        data = path.read_bytes()
        if name.endswith(".bin"):
            sp, pc = struct.unpack_from("<II", data)
            assert sp == 0x20001000 and pc & 1 and pc < len(data) <= 0xf000
        if name.endswith(".cmd"):
            data = data.replace(b"\r\n", b"\n").replace(b"\n", b"\r\n")
        checks.append(hashlib.sha256(data).hexdigest()+"  "+name)
        z.writestr(kit.name+"/"+name, data)
    z.writestr(kit.name+"/SHA256.txt", "\r\n".join(checks)+"\r\n")
with ZipFile(output) as z:
    assert z.testzip() is None
    for name in files:
        assert hashlib.sha256(z.read(kit.name+"/"+name)).hexdigest()+"  "+name in checks
print(output)
