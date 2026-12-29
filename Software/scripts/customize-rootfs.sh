#!/bin/bash
# mmdebstrap customize hook: $1 is the new root filesystem.
set -euo pipefail
R=$1
TOP=$CHAMELEON_STAGE
run() { chroot "$R" "$@"; }

cp -r --no-preserve=ownership "$TOP/overlay/." "$R/"

# Device tree overlays for the 40-pin header.
mkdir -p "$R/boot/overlays"
for f in "$TOP"/overlays/*.dtso; do
	dtc -q -@ -I dts -O dtb -o "$R/boot/overlays/$(basename "$f" .dtso).dtbo" "$f"
done

mkdir -p "$R/usr/lib/chameleon"
cp "$TOP/out/u-boot-sunxi-with-spl.bin" "$R/usr/lib/chameleon/"

echo chameleon > "$R/etc/hostname"
printf '127.0.0.1\tlocalhost\n127.0.1.1\tchameleon\n' > "$R/etc/hosts"
rm -f "$R/etc/resolv.conf"
echo 'LABEL=chameleon-root / ext4 defaults,noatime 0 1' > "$R/etc/fstab"

sed -i "s/^# *\($CHAMELEON_LANG \)/\1/; s/^# *\(en_US.UTF-8 \)/\1/" "$R/etc/locale.gen"
run locale-gen
echo "LANG=$CHAMELEON_LANG" > "$R/etc/default/locale"

# The kernel postinst hooks create the initrd and extlinux.conf.
cp "$TOP"/out/linux-image-*.deb "$R/tmp/"
run sh -c 'dpkg -i /tmp/linux-image-*.deb'
rm -f "$R"/tmp/linux-image-*.deb
cp "$TOP"/out/chameleon-xr829_*.deb "$R/tmp/"
run sh -c 'dpkg -i /tmp/chameleon-xr829_*.deb'
rm -f "$R"/tmp/chameleon-xr829_*.deb
[ -s "$R/boot/extlinux/extlinux.conf" ] || { echo "extlinux.conf was not generated" >&2; exit 1; }

run useradd -m -s /bin/bash "$CHAMELEON_USER"
for g in sudo audio video render input dialout plugdev netdev; do
	! run getent group "$g" >/dev/null || run usermod -aG "$g" "$CHAMELEON_USER"
done
printf '%s:%s\n' "$CHAMELEON_USER" "$CHAMELEON_PASSWORD" | run chpasswd

# NetworkManager, ssh and, on the desktop, gdm are enabled by their own packages.
run systemctl enable chameleon-first-boot.service chameleon-audio.service
if [ "$CHAMELEON_VARIANT" = server ]; then
	run systemctl set-default multi-user.target
else
	run systemctl set-default graphical.target
fi

# Every board gets its own SSH host keys and machine id on first boot.
rm -f "$R"/etc/ssh/ssh_host_*
: > "$R/etc/machine-id"
