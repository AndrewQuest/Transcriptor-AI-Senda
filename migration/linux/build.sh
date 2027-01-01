#!/bin/sh
set -eu
cd "$(dirname "$0")/../.."
test "$(uname -m)" = x86_64
out=artifacts/blood-linux
mkdir -p "$out/native"
sh migration/blood/build.sh "$out/native/libsenda_blood.so"
tools=$(dirname "$(readlink -f "$(command -v blood)")")
for notice in LICENSE THIRD-PARTY-NOTICES.md UNICODE-LICENSE.txt; do
    cp "$tools/$notice" "$out/native/"
done

export LIBRARY_PATH="$PWD/$out/native${LIBRARY_PATH:+:$LIBRARY_PATH}"
export LD_LIBRARY_PATH="$PWD/$out/native${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"
if [ "${1:-}" = --offline ]; then
    sh migration/engine/build.sh --test --offline
    set -- --offline --config 'source.crates-io.replace-with="senda-vendor"' --config "source.senda-vendor.directory=\"$PWD/artifacts/cargo-vendor\""
elif [ $# -eq 0 ]; then
    cargo vendor --locked --manifest-path linux/Cargo.toml artifacts/cargo-vendor >/dev/null
    cargo vendor --locked --manifest-path migration/engine/Cargo.toml artifacts/native-engine/vendor >/dev/null
    python3 migration/engine/runtime.py
    sh migration/engine/build.sh --test --offline
    set --
else
    echo 'Usage: sh migration/linux/build.sh [--offline]' >&2
    exit 2
fi
cargo test --locked --manifest-path linux/Cargo.toml "$@"
cargo build --locked --release --manifest-path linux/Cargo.toml "$@"
mkdir -p artifacts/linux-smoke
XDG_DATA_HOME="$PWD/artifacts/linux-smoke/data" python3 scripts/linux-worker-smoke.py --worker artifacts/native-engine/linux/Senda.Worker --protocol-only --output artifacts/linux-smoke/worker-protocol.json