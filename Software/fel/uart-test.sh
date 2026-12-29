#!/bin/sh
# Drive UART0 (PH0 TX / PH1 RX, 115200 8N1) through FEL register accesses, so
# the serial wiring can be checked without running any code on the board.
# Usage (on the host that has xfel): uart-test.sh tx [text] | rx
set -e
UART=0x05000000

init() {
	# PH0/PH1 -> function 2 (UART0)
	v=$(xfel read32 0x0300b0fc | tail -n1 | tr -d '\r')
	xfel write32 0x0300b0fc $(printf '0x%08x' $(( (v & ~0xff) | 0x22 )))
	# UART0 bus gate and reset
	v=$(xfel read32 0x0300190c | tail -n1 | tr -d '\r')
	xfel write32 0x0300190c $(printf '0x%08x' $(( v | 0x10001 )))
	# divisor 13 from the 24 MHz APB2 clock
	xfel write32 $((UART + 0x0c)) 0x83
	xfel write32 $((UART + 0x00)) 13
	xfel write32 $((UART + 0x04)) 0
	xfel write32 $((UART + 0x0c)) 0x03
	xfel write32 $((UART + 0x08)) 0x07
}

case "$1" in
tx)
	init
	for c in $(printf '%s\r\n' "${2:-HELLO-FROM-PH0}" | od -An -v -tu1); do
		xfel write32 $UART $c
	done
	;;
rx)
	# read out whatever is waiting in the receive FIFO
	while [ $(( $(xfel read32 $((UART + 0x14)) | tail -n1 | tr -d '\r') & 1 )) -eq 1 ]; do
		printf '%s ' "$(xfel read32 $UART | tail -n1 | tr -d '\r')"
	done
	echo
	;;
*)
	echo "usage: $0 tx [text] | rx" >&2
	exit 1
	;;
esac
