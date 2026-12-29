#!/bin/sh
# Smallest possible RAM rootfs for driver bring-up: static busybox, a tiny
# /init, the tools from fel/tools and only the modules named on the command
# line (plus their dependencies).
#   usage: mkinitramfs-debug.sh <out.cpio.zst> <module-tree> <busybox> [module...]
# <module-tree> is .../lib/modules/<release> after depmod. Extra files can be
# added by putting them in $EXTRA (a directory laid out like /).
# Modules listed in $NOLOAD are copied in but left for you to modprobe.
set -eu
out=$(realpath -m "$1") tree=$2 bb=$3; shift 3
here=$(dirname "$(realpath "$0")")
rel=$(basename "$tree")
d=$(mktemp -d "$(dirname "$out")/initramfs.XXXXXX")
trap 'rm -rf "$d"' EXIT
mkdir -p "$d/bin" "$d/proc" "$d/sys" "$d/dev" "$d/tmp" "$d/lib/modules/$rel"
cp "$bb" "$d/bin/busybox"
ln -s busybox "$d/bin/sh"

for m in "$@" ${NOLOAD:-}; do
	m=$(echo "$m" | tr - _)
	line=$(awk -F: -v m="$m" '{ n=$1; sub(".*/", "", n); sub("\\.ko.*", "", n); gsub("-", "_", n); if (n == m) print }' "$tree/modules.dep")
	[ -n "$line" ] || { echo "no module $m" >&2; exit 1; }
	for f in $(echo "$line" | tr -d :); do
		mkdir -p "$d/lib/modules/$rel/$(dirname "$f")"
		cp "$tree/$f" "$d/lib/modules/$rel/$f"
	done
done
cp "$tree"/modules.order "$tree"/modules.builtin* "$d/lib/modules/$rel/"
busybox_depmod=${DEPMOD:-/usr/sbin/depmod}
"$busybox_depmod" -b "$d" "$rel"

for f in "$here"/tools/*.c; do
	n=$(basename "$f" .c)
	${CROSS_COMPILE:-aarch64-linux-gnu-}gcc -static -O2 -Wall -s -o "$d/bin/$n" "$f"
done
[ -z "${EXTRA:-}" ] || cp -a "$EXTRA/." "$d/"

cat > "$d/init" <<EOF
#!/bin/sh
/bin/busybox --install -s /bin
export PATH=/bin
mount -t devtmpfs none /dev
mount -t proc none /proc
mount -t sysfs none /sys
mount -t debugfs none /sys/kernel/debug
for m in $*; do modprobe \$m; done
echo "== chameleon debug shell =="
exec setsid cttyhack sh
EOF
chmod 755 "$d/init"
(cd "$d" && find . | cpio -o -H newc -R 0:0 --quiet | zstd -q -f -10 -o "$out")
