"""Collect notices only for dependencies in the Windows Cargo graphs."""
import json
from pathlib import Path
import shutil
import subprocess
import sys

output = Path(sys.argv[1])
output.mkdir(parents=True, exist_ok=True)
inventory = {}
for project in ("desktop", "engine"):
    manifest = "migration/" + project + "/Cargo.toml"
    data = json.loads(subprocess.check_output(["cargo", "metadata", "--offline", "--locked",
        "--format-version", "1", "--filter-platform", "x86_64-pc-windows-msvc", "--manifest-path", manifest]))
    for package in data["packages"]:
        name = package["name"] + "-" + package["version"]
        if name in inventory or name.startswith("senda-"):
            continue
        source = Path(package["manifest_path"]).parent
        folder = output / name
        notices = []
        for entry in source.iterdir():
            if entry.is_file() and entry.name.upper().startswith(("LICENSE", "LICENCE", "COPYING", "NOTICE")):
                folder.mkdir(exist_ok=True)
                shutil.copyfile(entry, folder / entry.name)
                notices.append(entry.name)
        inventory[name] = dict(license=package["license"], origin=package["repository"], notices=notices)
(output / "inventory.json").write_text(json.dumps(inventory, indent=2), encoding="utf-8")
print("Rust license inventory:", len(inventory))
