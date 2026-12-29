# Sourced by every build script.
set -euo pipefail

TOP=$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)
SRC=$TOP/build/src
OBJ=$TOP/build/obj
OUT=$TOP/out
export TMPDIR=$TOP/build/tmp    # keep compiler and debootstrap files off /tmp
mkdir -p "$SRC" "$OBJ" "$OUT" "$TMPDIR"

. "$TOP/config/versions.conf"
CROSS_COMPILE=${CROSS_COMPILE:-aarch64-linux-gnu-}
JOBS=${JOBS:-$(nproc)}

msg() { printf '\n==> %s\n' "$*"; }
die() { printf 'error: %s\n' "$*" >&2; exit 1; }
