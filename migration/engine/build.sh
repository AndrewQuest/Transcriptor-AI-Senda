#!/bin/sh
set -eu
cd "$(dirname "$0")"
cache="$(cd ../.. && pwd)/artifacts/native-engine"
test_worker=0
offline=
for arg in "$@"; do
    case "$arg" in
        --offline) offline=--offline ;;
        --test) test_worker=1 ;;
        *) echo "Unknown option $arg" >&2; exit 2 ;;
    esac
done
python3 runtime.py $offline
export CARGO_TARGET_DIR="${CARGO_TARGET_DIR:-$cache/linux-target}"
set -- --locked --release -j 3 $offline
if [ -d "$cache/vendor" ] && [ -n "$offline" ]; then
    set -- "$@" --config 'source.crates-io.replace-with="worker-vendor"' --config "source.worker-vendor.directory=\"$cache/vendor\""
fi
cargo build "$@"
if [ "$test_worker" = 1 ]; then cargo test "$@"; fi
install -m755 "$CARGO_TARGET_DIR/release/senda-worker" "$cache/linux/Senda.Worker"
