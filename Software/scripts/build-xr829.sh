#!/bin/bash
# Build the out-of-tree XR829 Wi-Fi driver against the kernel in build/obj and
# the Bluetooth attach tool, and package them with the firmware as
# out/chameleon-xr829_<release>_arm64.deb.
. "$(dirname "$0")/common.sh"

KOBJ=$OBJ/linux/obj
[ -s "$KOBJ/Module.symvers" ] || die "kernel not built; run make kernel first"
m=(make -C "$SRC/linux" O="$KOBJ" ARCH=arm64 CROSS_COMPILE="$CROSS_COMPILE" LOCALVERSION=)
rel=$("${m[@]}" -s kernelrelease)

msg "Building the XR829 driver for $rel"
# build a copy, so that no objects end up next to the sources
rm -rf "$OBJ/xr829" "$OBJ/xr829-deb"
mkdir -p "$OBJ"
cp -r "$TOP/drivers/xr829" "$OBJ/xr829"
"${m[@]}" -j"$JOBS" M="$OBJ/xr829" CONFIG_XR829_WLAN=m modules

pkg=$OBJ/xr829-deb
install -Dm644 "$OBJ/xr829/xr829.ko" "$pkg/usr/lib/modules/$rel/updates/xr829.ko"
for f in "$TOP"/firmware/xr829/*.bin; do
	install -Dm644 "$f" "$pkg/usr/lib/firmware/$(basename "$f")"
done
"${CROSS_COMPILE}gcc" -O2 -Wall -static -s \
	-o "$OBJ/xr829-btattach" "$TOP/drivers/xr829-bt/xr829-btattach.c"
install -Dm755 "$OBJ/xr829-btattach" "$pkg/usr/sbin/xr829-btattach"
unit=$pkg/usr/lib/systemd/system
install -Dm644 "$TOP/drivers/xr829-bt/xr829-bluetooth.service" "$unit/xr829-bluetooth.service"
mkdir -p "$unit/multi-user.target.wants"
ln -s ../xr829-bluetooth.service "$unit/multi-user.target.wants/"
mkdir -p "$pkg/DEBIAN"
cat > "$pkg/DEBIAN/control" <<EOF
Package: chameleon-xr829
Version: $rel
Architecture: arm64
Maintainer: YuzukiTsuru <gloomyghost@gloomyghost.com>
Depends: linux-image-$rel, wireless-regdb
Section: kernel
Priority: optional
Description: XR829 Wi-Fi and Bluetooth support for the Yuzuki Chameleon
EOF
printf '#!/bin/sh\nset -e\ndepmod %s\n' "$rel" > "$pkg/DEBIAN/postinst"
chmod 755 "$pkg/DEBIAN/postinst"

mkdir -p "$OUT"
rm -f "$OUT"/chameleon-xr829_*.deb
dpkg-deb --root-owner-group --build "$pkg" "$OUT/chameleon-xr829_${rel}_arm64.deb" >/dev/null
ls -l "$OUT"/chameleon-xr829_*.deb
