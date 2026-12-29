#!/bin/bash
# Configure Linux and build Debian packages.
. "$(dirname "$0")/common.sh"

"$TOP/scripts/fetch.sh" linux

# Do not embed the builder's account and host name in the packages.
export DEBFULLNAME="YuzukiTsuru" DEBEMAIL=gloomyghost@gloomyghost.com
export KBUILD_BUILD_USER=chameleon KBUILD_BUILD_HOST=builder

KOBJ=$OBJ/linux/obj
mkdir -p "$KOBJ"
m=(make -C "$SRC/linux" O="$KOBJ" ARCH=arm64 CROSS_COMPILE="$CROSS_COMPILE" LOCALVERSION=)

configure() {
	msg "Configuring the kernel"
	"${m[@]}" defconfig >/dev/null
	# Drop every other vendor's SoC support from the arm64 defconfig.
	sed -n 's/^\(CONFIG_ARCH_[A-Z0-9_]*\)=y$/\1/p' "$KOBJ/.config" |
		grep -E "$(sed -n 's/^config \(ARCH_[A-Z0-9_]*\).*/CONFIG_\1$/p' \
			"$SRC/linux/arch/arm64/Kconfig.platforms" | paste -sd'|')" |
		grep -vx CONFIG_ARCH_SUNXI |
		sed 's/.*/# & is not set/' > "$KOBJ/platforms.fragment"
	"$SRC/linux/scripts/kconfig/merge_config.sh" -m -O "$KOBJ" \
		"$KOBJ/.config" "$KOBJ/platforms.fragment" "$TOP/config/linux.fragment" >/dev/null
	"${m[@]}" olddefconfig >/dev/null

	# Fail loudly if Kconfig dropped or changed anything we asked for.
	local bad=0 line
	while IFS= read -r line; do
		case $line in
		CONFIG_*) grep -qxF -- "$line" "$KOBJ/.config" || { echo "not applied: $line"; bad=1; } ;;
		esac
	done < "$TOP/config/linux.fragment"
	[ $bad = 0 ] || die "config/linux.fragment does not match this kernel"
}

configure
[ "${1:-all}" = config ] && exit 0

msg "Building the kernel packages"
rm -f "$OBJ/linux"/*.deb
"${m[@]}" -j"$JOBS" DTC_FLAGS=-@ KDEB_PKGVERSION="$("${m[@]}" -s kernelversion)-1" \
	DEB_BUILD_PROFILES="pkg.linux-upstream.nokernelheaders pkg.linux-upstream.nodbg" \
	DPKG_FLAGS=-d bindeb-pkg

rm -f "$OUT"/linux-*.deb
cp "$OBJ/linux"/linux-image-*.deb "$OUT/"
"$TOP/scripts/build-xr829.sh"
ls -l "$OUT"
