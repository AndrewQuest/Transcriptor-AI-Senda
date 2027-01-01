#!/bin/sh
set -eu
here=$(CDPATH='' cd -- "$(dirname -- "$0")" && pwd)
out=${1:-"$here/../../artifacts/blood/libsenda_blood.so"}
case "$out" in /*) ;; *) out="$PWD/$out" ;; esac
mkdir -p "$(dirname "$out")"
cd "$here"
export BLOOD_CPU=generic
case "$(blood --version)" in
  'blood 0.0.28 '*) ;;
  *) echo "Expected Blood 0.0.28 in PATH" >&2; exit 1 ;;
esac
blood check
blood test
blood build senda --offline --release --opt 1 --emit cdylib --emit-header "$(dirname "$out")/senda.h" -o "$out"
