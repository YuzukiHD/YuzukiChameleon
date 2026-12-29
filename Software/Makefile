# Yuzuki Chameleon: mainline boot chain, Linux 7.4 and Debian GNOME image.
#
#   make check          list missing host packages
#   make boot           TF-A + U-Boot
#   make kernel         Linux .deb packages
#   make rootfs         Debian root filesystem (no root needed)
#   make image          out/chameleon-*.img
#
# VARIANT=server builds rootfs and image without the desktop.

CROSS_COMPILE ?= aarch64-linux-gnu-
JOBS ?= $(shell nproc)
VARIANT ?= desktop
export CROSS_COMPILE JOBS VARIANT

.PHONY: all check fetch tfa uboot boot kernel-config kernel rootfs image clean distclean

all: boot kernel
	@echo "Now run: make rootfs && make image"

check:
	@scripts/check-host.sh

fetch:
	@scripts/fetch.sh linux u-boot tf-a

tfa:
	@scripts/build-boot.sh tfa

uboot boot:
	@scripts/build-boot.sh all

kernel-config:
	@scripts/build-kernel.sh config

kernel:
	@scripts/build-kernel.sh all

rootfs:
	@scripts/build-rootfs.sh

image:
	@scripts/build-image.sh

clean:
	rm -rf build/obj out

distclean:
	rm -rf build dl out
