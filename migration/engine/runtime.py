"""Extract ONLY native GGML/Whisper libraries from SHA-256 pinned release archives."""
import argparse
import hashlib
import os
from pathlib import Path
import shutil
import sys
import tempfile
import urllib.request
import zipfile

CACHE = Path(__file__).resolve().parents[2] / "artifacts/native-engine"
ARCHIVES = {
    "cpu": ("whisper.net.runtime", "b5224f0dad44d5eb8233e5d83f4333a8a3fccadc77095f50f361f06d65e0736b"),
    "noavx": ("whisper.net.runtime.noavx", "42b68b3970522e00eb7e9f9a006ad0055a4bdf741eb318698587e18967c90582"),
    "vulkan": ("whisper.net.runtime.vulkan", "25fbea771d8aaffc4588a1d6aa1345a7bbc74912a8ada895d1695bbacfc1135a"),
}


def verify(archive, digest):
    with archive.open("rb") as f:
        if hashlib.file_digest(f, "sha256").hexdigest() != digest:
            raise ValueError(f"Unexpected checksum for {archive}")


def resolve(package, digest, offline):
    name = f"{package}.1.9.1.nupkg"
    path = CACHE / name
    local = Path(os.environ.get("NUGET_PACKAGES", Path.home() / ".nuget/packages"))
    for candidate in [path, local / package / "1.9.1" / name]:
        if candidate.is_file():
            verify(candidate, digest)
            return candidate
    if offline:
        raise FileNotFoundError(name)
    url = f"https://api.nuget.org/v3-flatcontainer/{package}/1.9.1/{name}"
    with tempfile.TemporaryDirectory(dir=CACHE) as tmp:
        partial = Path(tmp) / name
        with urllib.request.urlopen(url, timeout=120) as source, partial.open("wb") as dest:
            shutil.copyfileobj(source, dest)
        verify(partial, digest)
        partial.replace(path)
    return path


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--offline", action="store_true")
    args = parser.parse_args()
    windows = sys.platform == "win32"
    target = "win-x64" if windows else "linux-x64"
    output = CACHE / ("windows" if windows else "linux")
    output.mkdir(parents=True, exist_ok=True)
    for backend, (package, digest) in ARCHIVES.items():
        if backend == "vulkan" and not windows:
            continue
        dest = output / "runtimes" / backend
        dest.mkdir(parents=True, exist_ok=True)
        with zipfile.ZipFile(resolve(package, digest, args.offline)) as archive:
            libraries = ["ggml-base-whisper", "ggml-cpu-whisper", "ggml-whisper", "whisper"]
            if backend == "vulkan":
                libraries.append("ggml-vulkan-whisper")
            for lib in libraries:
                name = lib + ".dll" if windows else "lib" + lib + ".so"
                with archive.open(f"build/{target}/{name}") as f:
                    data = f.read()
                if not data.startswith(b"MZ" if windows else b"\x7fELF"):
                    raise ValueError(f"Unexpected format for {name}")
                path = dest / name
                if not path.is_file() or path.read_bytes() != data:
                    path.write_bytes(data)
    for notice in ("Whisper.net.txt", "whisper.cpp.txt", "Whisper-model.txt"):
        shutil.copyfile(CACHE.parents[1] / "licenses" / notice, output / notice)


if __name__ == "__main__":
    main()
