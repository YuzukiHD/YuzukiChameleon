#!/bin/bash
# TF-A BL31 and U-Boot (SPL + proper) for the Chameleon.
. "$(dirname "$0")/common.sh"

build_tfa() {
	"$TOP/scripts/fetch.sh" tf-a
	msg "Building TF-A"
	make -C "$SRC/tf-a" -j"$JOBS" CROSS_COMPILE="$CROSS_COMPILE" \
		PLAT=sun50i_h616 DEBUG=0 BUILD_BASE="$OBJ/tf-a" bl31
	cp "$OBJ/tf-a/sun50i_h616/release/bl31.bin" "$OUT/"
}

build_uboot() {
	"$TOP/scripts/fetch.sh" u-boot
	msg "Building U-Boot"
	local m=(make -C "$SRC/u-boot" O="$OBJ/u-boot" CROSS_COMPILE="$CROSS_COMPILE")
	"${m[@]}" yuzukihd-chameleon_defconfig
	"${m[@]}" -j"$JOBS" BL31="$OUT/bl31.bin" SCP=/dev/null
	cp "$OBJ/u-boot/u-boot-sunxi-with-spl.bin" "$OUT/"
}

build_tfa
[ "${1:-all}" = tfa ] || build_uboot
