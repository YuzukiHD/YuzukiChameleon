// SPDX-License-Identifier: GPL-2.0
/*
 * Bring up the Bluetooth half of an XR829: reset it, download the firmware
 * through the boot ROM and hand the UART to the kernel's H4 line discipline.
 *
 * The boot ROM protocol is the one used by Allwinner's hciattach patch for
 * BlueZ (GPL-2.0). This is a standalone program so that the distribution's
 * BlueZ can stay unmodified.
 *
 * The process has to stay alive: closing the port removes the hci device.
 */
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <linux/gpio.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/random.h>
#include <sys/stat.h>
#include <asm/termbits.h>
#include <unistd.h>

#define ROM_BAUD	115200
#define FAST_BAUD	1500000

#define HDR_LEN		12
#define FLAG_ERROR	0x01
#define FLAG_ACK	0x02
#define FLAG_CHECK	0x04

#define CMD_SEQ_WRITE	0x09
#define CMD_SET_UART	0x10
#define CMD_SET_PC	0x13

#define N_HCI		15
#define HCIUARTSETPROTO	_IOW('U', 200, int)
#define HCI_UART_H4	0

#define ADDR_DIR	"/var/lib/xr829-bt"
#define ADDR_FILE	ADDR_DIR "/bdaddr"

static void die(const char *what)
{
	fprintf(stderr, "xr829-btattach: %s: %s\n", what,
		errno ? strerror(errno) : "failed");
	exit(1);
}

static void msleep(unsigned int ms)
{
	usleep(ms * 1000);
}

/* Returns the number of bytes read before the timeout expired. */
static size_t read_full(int fd, void *buf, size_t len, int timeout_ms)
{
	struct pollfd p = { .fd = fd, .events = POLLIN };
	size_t done = 0;

	while (done < len && poll(&p, 1, timeout_ms) > 0) {
		ssize_t n = read(fd, (char *)buf + done, len - done);

		if (n <= 0)
			break;
		done += n;
	}
	return done;
}

static void write_full(int fd, const void *buf, size_t len)
{
	while (len) {
		ssize_t n = write(fd, buf, len);

		if (n < 0 && errno != EINTR)
			die("serial write");
		if (n > 0) {
			buf = (const char *)buf + n;
			len -= n;
		}
	}
}

static void set_line(int fd, unsigned int baud, int flow)
{
	struct termios2 t = {
		.c_cflag = BOTHER | CS8 | CREAD | CLOCAL | (flow ? CRTSCTS : 0),
		.c_ispeed = baud,
		.c_ospeed = baud,
	};

	/* TCSETSW2: let pending output leave at the old rate first. */
	if (ioctl(fd, TCSETSW2, &t))
		die("set line settings");
}

/* ---- reset line ---- */

/*
 * BT_RST_N is driven here rather than through rfkill-gpio: desktops block
 * every Bluetooth rfkill switch to turn the radio off, which would reset the
 * chip and lose the firmware behind the kernel's back.
 */
static int request_reset(const char *label, unsigned int offset)
{
	struct gpio_v2_line_request req = {
		.consumer = "xr829-btattach",
		.config.flags = GPIO_V2_LINE_FLAG_OUTPUT,
		.num_lines = 1,
		.offsets = { offset },
	};
	int i;

	for (i = 0; i < 16; i++) {
		struct gpiochip_info info;
		char path[32];
		int fd;

		snprintf(path, sizeof(path), "/dev/gpiochip%d", i);
		fd = open(path, O_RDWR | O_CLOEXEC);
		if (fd < 0)
			continue;
		if (!ioctl(fd, GPIO_GET_CHIPINFO_IOCTL, &info) &&
		    !strcmp(info.label, label)) {
			if (ioctl(fd, GPIO_V2_GET_LINE_IOCTL, &req))
				die("request reset line");
			close(fd);
			return req.fd;
		}
		close(fd);
	}
	errno = ENODEV;
	die(label);
	return -1;
}

static void set_reset(int line, int released)
{
	struct gpio_v2_line_values v = { .bits = released, .mask = 1 };

	if (ioctl(line, GPIO_V2_LINE_SET_VALUES_IOCTL, &v))
		die("set reset line");
}

static void reset_chip(int line)
{
	set_reset(line, 0);
	msleep(100);
	set_reset(line, 1);
	msleep(100);
}

/* ---- boot ROM ---- */

static void put_be32(uint8_t *p, uint32_t v)
{
	p[0] = v >> 24;
	p[1] = v >> 16;
	p[2] = v >> 8;
	p[3] = v;
}

/* Sum of little endian half words, as the ROM computes it. */
static uint16_t sum16(const uint8_t *p, size_t len)
{
	uint16_t s = 0;

	for (; len > 1; p += 2, len -= 2)
		s += p[0] | p[1] << 8;
	if (len)
		s += p[0];
	return s;
}

static int rom_sync(int fd)
{
	int i;

	for (i = 0; i < 20; i++) {
		uint8_t c = 0x55, r[2];

		ioctl(fd, TCFLSH, TCIOFLUSH);
		write_full(fd, &c, 1);
		if (read_full(fd, r, 2, 50) == 2 &&
		    ((r[0] == 'O' && r[1] == 'K') ||
		     (r[0] == 'K' && r[1] == 'O')))
			return 0;
	}
	return -1;
}

static void rom_ack(int fd, const char *what)
{
	uint8_t a[HDR_LEN + 1];

	errno = 0;
	if (read_full(fd, a, HDR_LEN, 1000) != HDR_LEN || memcmp(a, "BROM", 4))
		die(what);
	if (a[4] & FLAG_ERROR) {
		if (read_full(fd, a + HDR_LEN, 1, 100) == 1)
			fprintf(stderr, "boot ROM error %u\n", a[HDR_LEN]);
		die(what);
	}
	if (!(a[4] & FLAG_ACK))
		die(what);
}

/*
 * A command is a 12 byte header followed by the command byte and arguments.
 * The checksum covers the frame with the 32 and 16 bit fields still in little
 * endian order; they go over the wire in big endian order.
 */
static void rom_cmd(int fd, uint8_t id, const uint32_t *args, int nargs,
		    const uint16_t *tail, const char *what)
{
	uint8_t f[HDR_LEN + 16] = { 'B', 'R', 'O', 'M', FLAG_CHECK };
	size_t plen = 1 + 4 * nargs + (tail ? 2 : 0);
	uint8_t *p = f + HDR_LEN;
	uint16_t cs;
	int i, j;

	for (j = 0; j < 4; j++)
		f[8 + j] = plen >> (8 * j);
	*p++ = id;
	for (i = 0; i < nargs; i++)
		for (j = 0; j < 4; j++)
			*p++ = args[i] >> (8 * j);
	if (tail) {
		*p++ = *tail;
		*p++ = *tail >> 8;
	}
	cs = ~sum16(f, HDR_LEN + plen);

	f[6] = cs >> 8;
	f[7] = cs;
	put_be32(f + 8, plen);
	p = f + HDR_LEN + 1;
	for (i = 0; i < nargs; i++, p += 4)
		put_be32(p, args[i]);
	if (tail) {
		p[0] = *tail >> 8;
		p[1] = *tail;
	}

	write_full(fd, f, HDR_LEN + plen);
	rom_ack(fd, what);
}

static void load_firmware(int fd, const char *path)
{
	uint8_t buf[1024];
	uint32_t addr = 0, pc = 0;
	FILE *f = fopen(path, "rb");
	size_t n;

	if (!f)
		die(path);
	while ((n = fread(buf, 1, sizeof(buf), f)) > 0) {
		uint32_t args[2] = { addr, n };
		uint16_t dcs = ~sum16(buf, n);

		rom_cmd(fd, CMD_SEQ_WRITE, args, 2, &dcs, "firmware write");
		write_full(fd, buf, n);
		rom_ack(fd, "firmware data");
		addr += n;
	}
	if (ferror(f) || !addr)
		die(path);
	fclose(f);
	rom_cmd(fd, CMD_SET_PC, &pc, 1, NULL, "firmware start");
}

/* ---- HCI commands sent before the kernel takes over ---- */

static void hci_cmd(int fd, uint16_t opcode, const void *param, uint8_t len)
{
	uint8_t cmd[260] = { 0x01, opcode, opcode >> 8, len };
	uint8_t ev[260];

	memcpy(cmd + 4, param, len);
	ioctl(fd, TCFLSH, TCIFLUSH);
	write_full(fd, cmd, 4 + len);

	errno = 0;
	/* Command Complete: 04 0e len ncmd opcode_lo opcode_hi status */
	if (read_full(fd, ev, 3, 1000) != 3 || ev[0] != 0x04 ||
	    read_full(fd, ev + 3, ev[2], 1000) != ev[2])
		die("no HCI reply");
	if (ev[1] != 0x0e || ev[2] < 4 || ev[4] != (opcode & 0xff) ||
	    ev[5] != opcode >> 8 || ev[6])
		die("HCI command rejected");
}

/* ---- device address ---- */

static int parse_addr(const char *s, uint8_t a[6])
{
	unsigned int v[6];
	int i;

	if (sscanf(s, "%2x:%2x:%2x:%2x:%2x:%2x",
		   &v[0], &v[1], &v[2], &v[3], &v[4], &v[5]) != 6)
		return -1;
	for (i = 0; i < 6; i++)
		a[i] = v[i];
	return 0;
}

/* The chip has no address of its own: make one up once and keep it. */
static void stored_addr(uint8_t a[6])
{
	char s[32] = "";
	FILE *f = fopen(ADDR_FILE, "r");

	if (f) {
		int ok = fgets(s, sizeof(s), f) && !parse_addr(s, a);

		fclose(f);
		if (ok)
			return;
	}
	if (getrandom(a, 6, 0) != 6)
		die("getrandom");
	a[0] = (a[0] & 0xfc) | 0x02;	/* unicast, locally administered */

	mkdir(ADDR_DIR, 0755);
	f = fopen(ADDR_FILE, "w");
	if (f) {
		fprintf(f, "%02x:%02x:%02x:%02x:%02x:%02x\n",
			a[0], a[1], a[2], a[3], a[4], a[5]);
		fclose(f);
	}
}

static volatile sig_atomic_t stop;

static void on_signal(int sig)
{
	(void)sig;
	stop = 1;
}

int main(int argc, char **argv)
{
	const char *tty = "/dev/ttyS1";
	const char *fw = "/usr/lib/firmware/fw_xr829_bt.bin";
	const char *gpiochip = "300b000.pinctrl";
	unsigned int gpio = 6 * 32 + 13;		/* PG13 */
	uint8_t addr[6], param[9] = { 0x02, 0x00, 0x06 };
	uint32_t uart, baud = FAST_BAUD;
	struct sigaction sa = { .sa_handler = on_signal };
	int have_addr = 0, line, fd, opt, i, ldisc = N_HCI;
	sigset_t block, old;

	while ((opt = getopt(argc, argv, "d:f:a:c:l:")) != -1) {
		switch (opt) {
		case 'd': tty = optarg; break;
		case 'f': fw = optarg; break;
		case 'c': gpiochip = optarg; break;
		case 'l': gpio = atoi(optarg); break;
		case 'a':
			if (parse_addr(optarg, addr))
				die("bad address");
			have_addr = 1;
			break;
		default:
			fprintf(stderr,
				"usage: %s [-d tty] [-f firmware] [-c gpiochip label] [-l line] [-a address]\n",
				argv[0]);
			return 1;
		}
	}
	if (!have_addr)
		stored_addr(addr);

	fd = open(tty, O_RDWR | O_NOCTTY);
	if (fd < 0)
		die(tty);
	/* Resetting the chip under a running instance would break its link. */
	if (!ioctl(fd, TIOCGETD, &i) && i == N_HCI) {
		errno = EBUSY;
		die(tty);
	}

	ioctl(fd, TIOCEXCL);	/* keep modem probing tools away */

	line = request_reset(gpiochip, gpio);
	for (i = 0; ; i++) {
		set_line(fd, ROM_BAUD, 0);
		reset_chip(line);
		if (!rom_sync(fd))
			break;
		errno = 0;
		if (i == 4)
			die("boot ROM does not answer");
	}

	uart = FAST_BAUD | 3u << 24;	/* 8 data bits */
	rom_cmd(fd, CMD_SET_UART, &uart, 1, NULL, "set baud rate");
	set_line(fd, FAST_BAUD, 0);
	errno = 0;
	if (rom_sync(fd))
		die("no sync at high baud rate");
	load_firmware(fd, fw);

	/* The firmware starts at the ROM's rate, with flow control. */
	msleep(50);
	set_line(fd, ROM_BAUD, 1);
	msleep(200);
	ioctl(fd, TCFLSH, TCIOFLUSH);

	hci_cmd(fd, 0x0c03, NULL, 0);			/* reset */
	for (i = 0; i < 4; i++)
		param[i] = baud >> (8 * i);
	hci_cmd(fd, 0xfc18, param, 4);			/* set baud rate */
	set_line(fd, FAST_BAUD, 1);
	msleep(100);

	param[0] = 0x02;
	param[1] = 0x00;
	param[2] = 0x06;
	for (i = 0; i < 6; i++)
		param[3 + i] = addr[5 - i];
	hci_cmd(fd, 0xfc0a, param, 9);			/* set address */
	hci_cmd(fd, 0x0c03, NULL, 0);

	sigemptyset(&block);
	sigaddset(&block, SIGINT);
	sigaddset(&block, SIGTERM);
	sigprocmask(SIG_BLOCK, &block, &old);
	sigaction(SIGINT, &sa, NULL);
	sigaction(SIGTERM, &sa, NULL);

	if (ioctl(fd, TIOCSETD, &ldisc))
		die("attach N_HCI (is hci_uart loaded?)");
	if (ioctl(fd, HCIUARTSETPROTO, HCI_UART_H4))
		die("select H4");
	printf("xr829-btattach: ready, address %02x:%02x:%02x:%02x:%02x:%02x\n",
	       addr[0], addr[1], addr[2], addr[3], addr[4], addr[5]);
	fflush(stdout);

	while (!stop)
		sigsuspend(&old);

	close(fd);
	set_reset(line, 0);
	return 0;
}
