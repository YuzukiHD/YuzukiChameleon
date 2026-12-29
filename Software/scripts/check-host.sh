#!/bin/bash
# Report the Debian/Ubuntu packages still needed on the build host.
pkgs="gcc-aarch64-linux-gnu make git bison flex bc libssl-dev libelf-dev
libgnutls28-dev uuid-dev swig python3-dev python3-setuptools python3-pyelftools
device-tree-compiler u-boot-tools rsync cpio kmod debhelper dpkg-dev fakeroot
mmdebstrap qemu-user qemu-user-binfmt arch-test debian-archive-keyring
e2fsprogs fdisk xz-utils uidmap"
missing=
for p in $pkgs; do
	dpkg-query -W -f='${Status}' "$p" 2>/dev/null | grep -q 'ok installed' ||
		missing="$missing $p"
done
if [ -n "$missing" ]; then
	echo "Missing packages. Install them with:"
	echo "  sudo apt install$missing"
	exit 1
fi
echo "All host packages are installed."
