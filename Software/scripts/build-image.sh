#!/bin/bash
# Assemble the SD card / eMMC image. No root and no loop devices needed.
. "$(dirname "$0")/common.sh"

BOOT=$OUT/u-boot-sunxi-with-spl.bin
FS=$OUT/rootfs$SUFFIX.ext4
[ -e "$BOOT" ] || die "no U-Boot; run make boot"
[ -e "$FS" ] || die "no root filesystem; run make rootfs VARIANT=$VARIANT"

START_MB=16
# The SPL sits at 8 KiB and the rest of U-Boot after it; keep clear of p1.
[ "$(stat -c%s "$BOOT")" -lt $(( START_MB * 1048576 - 8192 )) ] || die "U-Boot too large"

IMG=$OUT/chameleon-$DEBIAN_SUITE$SUFFIX-$(date +%Y%m%d).img
fs_bytes=$(stat -c%s "$FS")
rm -f "$IMG"
truncate -s $(( START_MB * 1048576 + fs_bytes + 1048576 )) "$IMG"
# MBR, not GPT: a GPT partition array would overlap the SPL at 8 KiB.
printf 'label: dos\nstart=%s, size=%s, type=83, bootable\n' \
	$(( START_MB * 2048 )) $(( fs_bytes / 512 )) | /usr/sbin/sfdisk -q "$IMG"
dd if="$BOOT" of="$IMG" bs=1K seek=8 conv=notrunc status=none
dd if="$FS" of="$IMG" bs=1M seek=$START_MB conv=notrunc,sparse status=none
msg "Image ready: $IMG"
