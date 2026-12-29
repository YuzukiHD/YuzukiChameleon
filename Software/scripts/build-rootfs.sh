#!/bin/bash
# Build the Debian arm64 GNOME root filesystem as out/rootfs.ext4.
#
#   make rootfs            (asks for the password; root is not required)
#   make rootfs VARIANT=server    no desktop, as out/rootfs-server.ext4
#   CHAMELEON_USER=alice  CHAMELEON_LANG=zh_CN.UTF-8   override the defaults
#
# Without root, mmdebstrap works in a user namespace (needs the uidmap package
# and /etc/subuid). Its "root" is a subordinate UID that usually cannot enter
# your home directory, so the temporary chroot lives under /var/tmp (on disk)
# and the inputs are copied there. It is removed when the script exits.
. "$(dirname "$0")/common.sh"

for t in mmdebstrap dtc mke2fs; do command -v "$t" >/dev/null || die "$t missing; run make check"; done
if [ "$(id -u)" = 0 ]; then
	mode=root
else
	mode=unshare
	command -v newuidmap >/dev/null || die "newuidmap missing; install uidmap"
fi
[ -e /proc/sys/fs/binfmt_misc/qemu-aarch64 ] || [ "$(uname -m)" = aarch64 ] ||
	die "arm64 binfmt not registered; install qemu-user-binfmt"

debs=("$OUT"/linux-image-*.deb)
[ -e "${debs[0]}" ] || die "no kernel package; run make kernel first"
[ -e "$OUT/u-boot-sunxi-with-spl.bin" ] || die "no U-Boot; run make boot first"

export CHAMELEON_USER=${CHAMELEON_USER:-chameleon}
export CHAMELEON_LANG=${CHAMELEON_LANG:-en_US.UTF-8}
if [ -z "${CHAMELEON_PASSWORD:-}" ]; then
	[ -t 0 ] || die "set CHAMELEON_PASSWORD or run from a terminal"
	read -rsp "Password for user $CHAMELEON_USER: " CHAMELEON_PASSWORD; echo
	read -rsp "Again: " again; echo
	[ -n "$CHAMELEON_PASSWORD" ] && [ "$CHAMELEON_PASSWORD" = "$again" ] || die "passwords empty or differ"
fi
export CHAMELEON_PASSWORD

W=$(mktemp -d "${CHAMELEON_WORKDIR:-/var/tmp}/chameleon-rootfs.XXXXXX")
trap 'rm -rf --one-file-system "$W" 2>/dev/null || echo "left behind: $W" >&2' EXIT
chmod 1777 "$W"    # the namespace user creates its chroot in here

# Everything the customize hook reads, readable by the namespace user.
stage=$W/stage
mkdir -p "$stage/out"
cp -r "$TOP/rootfs/overlay" "$TOP/overlays" "$TOP/scripts/customize-rootfs.sh" "$stage/"
xr829=("$OUT"/chameleon-xr829_*.deb)
[ -e "${xr829[0]}" ] || die "no Wi-Fi driver package; run make kernel first"
cp "$OUT/u-boot-sunxi-with-spl.bin" "${debs[@]}" "${xr829[@]}" "$stage/out/"
chmod -R a+rX "$stage"
export CHAMELEON_STAGE=$stage

lists=("$TOP/rootfs/packages.list")
[ "$VARIANT" = server ] || lists+=("$TOP/rootfs/packages-desktop.list")
pkgs=$(sed 's/#.*//' "${lists[@]}" | xargs | tr ' ' ,)
export CHAMELEON_VARIANT=$VARIANT
sec=http://security.debian.org/debian-security
comps="main contrib non-free-firmware"
# Name the keyring explicitly: mmdebstrap's guess fails on an Ubuntu host.
key=/usr/share/keyrings/debian-archive-keyring.pgp
[ -e "$key" ] || die "$key missing; install a current debian-archive-keyring"
opt="[signed-by=$key]"
TAR=$TOP/build/tmp/rootfs$SUFFIX.tar

msg "Bootstrapping Debian $DEBIAN_SUITE, $VARIANT (this takes a while)"
(
	cd "$W"
	TMPDIR=$W mmdebstrap --mode=$mode --architectures=arm64 --variant=important \
		--include="$pkgs" \
		--customize-hook="$stage/customize-rootfs.sh \"\$1\"" \
		"$DEBIAN_SUITE" "$TAR" \
		"deb $opt $DEBIAN_MIRROR $DEBIAN_SUITE $comps" \
		"deb $opt $DEBIAN_MIRROR $DEBIAN_SUITE-updates $comps" \
		"deb $opt $sec $DEBIAN_SUITE-security $comps"
)

msg "Creating rootfs$SUFFIX.ext4"
# mke2fs reads the tarball directly, which keeps file ownership without root.
size_mb=$(( $(stat -c%s "$TAR") / 1048576 * 115 / 100 + 800 ))
rm -f "$OUT/rootfs$SUFFIX.ext4"
mke2fs -q -t ext4 -L chameleon-root -d "$TAR" "$OUT/rootfs$SUFFIX.ext4" "${size_mb}M"
rm -f "$TAR"
[ -z "${SUDO_UID:-}" ] || chown -R "$SUDO_UID:$SUDO_GID" "$OUT" "$TOP/build/tmp"
ls -lh "$OUT/rootfs$SUFFIX.ext4"
