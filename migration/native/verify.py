"""Fail packaging on any managed PE, language runtime, or unexpected model."""
from pathlib import Path
import struct
import sys

root = Path(sys.argv[1])
for name in ("Senda.exe", "senda-ui.exe", "senda_blood.dll", "engine/Senda.Worker.exe",
             "engine/runtimes/cpu/whisper.dll", "engine/runtimes/noavx/whisper.dll",
             "engine/runtimes/vulkan/whisper.dll"):
    if not (root / name).is_file():
        raise SystemExit(f"Missing {name}")

count = 0
for file in root.rglob("*"):
    if not file.is_file():
        continue
    if file.name.lower().endswith((".runtimeconfig.json", ".deps.json", ".bin", ".pdb", ".cs", ".csproj")):
        raise SystemExit(f"Unexpected file {file}")
    if file.suffix.lower() not in (".dll", ".exe"):
        continue
    binary = file.read_bytes()
    offset = struct.unpack_from("<I", binary, 60)[0]
    if binary[offset:offset+6] != b"PE\0\0\x64\x86":
        raise SystemExit(f"Not a Windows x64 executable: {file}")
    opt = offset + 24
    if struct.unpack_from("<H", binary, opt)[0] != 0x20b:
        raise SystemExit(f"Expected PE32+: {file}")
    if struct.unpack_from("<I", binary, opt+108)[0] > 14:
        if any(struct.unpack_from("<II", binary, opt+112+14*8)):
            raise SystemExit(f"CLR header detected: {file}")
    for runtime in (b"coreclr.dll", b"mscoree.dll", b"hostfxr.dll", b"hostpolicy.dll", b"clrjit.dll"):
        if runtime in binary.lower() or file.name.lower() == runtime.decode():
            raise SystemExit(f"Managed runtime dependency: {file}")
    count += 1
print(f"{count} native Windows x64 PE files verified")
