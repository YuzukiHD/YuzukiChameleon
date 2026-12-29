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

# Image variant: "desktop" (GNOME) or "server" (no graphical session).
VARIANT=${VARIANT:-desktop}

msg() { printf '\n==> %s\n' "$*"; }
die() { printf 'error: %s\n' "$*" >&2; exit 1; }

case $VARIANT in
desktop) SUFFIX= ;;
server)  SUFFIX=-server ;;
*) die "VARIANT must be desktop or server, not $VARIANT" ;;
esac
