#!/bin/sh
set -eu
cd "$(dirname "$0")/../.."
test -x artifacts/native-engine/linux/Senda.Worker
test -f artifacts/blood-linux/native/libsenda_blood.so
flatpak-builder --user --force-clean --disable-rofiles-fuse \
    --state-dir=artifacts/flatpak-state --repo=artifacts/flatpak-repo \
    artifacts/flatpak-build packaging/flatpak/io.github.AndrewQuest.Senda.json
version=$(python3 -c 'import tomllib; print(tomllib.load(open("linux/Cargo.toml", "rb"))["package"]["version"])')
cd artifacts
file="Senda-$version-Linux-x64.flatpak"
flatpak build-bundle flatpak-repo "$file" io.github.AndrewQuest.Senda
sha256sum "$file" > Senda-Linux-SHA256SUMS.txt