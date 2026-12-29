/* SPDX-License-Identifier: GPL-2.0+ */
/*
 * PHY loopback test without a cable: ethloop [interface]
 * Sets BMCR loopback at 100M full duplex, sends frames to our own MAC through
 * a packet socket and compares what comes back. Covers MAC, RMII and the
 * digital side of the PHY, not the analog front end or the connector.
 */
#include <arpa/inet.h>
#include <linux/if_packet.h>
#include <linux/mii.h>
#include <linux/sockios.h>
#include <net/if.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <unistd.h>

#define PROTO 0x88b5	/* local experimental ethertype */
#define FRAMES 2000

static int sk;
static struct ifreq ifr;

static int mdio(int phy, int reg, int val)
{
	struct mii_ioctl_data *m = (void *)&ifr.ifr_data;

	m->phy_id = phy;
	m->reg_num = reg;
	m->val_in = val;
	if (ioctl(sk, val < 0 ? SIOCGMIIREG : SIOCSMIIREG, &ifr))
		return -1;
	return val < 0 ? m->val_out : 0;
}

static int carrier(const char *ifname)
{
	char path[128];
	FILE *f;
	int c = 0;

	snprintf(path, sizeof(path), "/sys/class/net/%s/carrier", ifname);
	f = fopen(path, "r");
	if (f) {
		if (fscanf(f, "%d", &c) != 1)
			c = 0;
		fclose(f);
	}
	return c;
}

int main(int argc, char **argv)
{
	const char *ifname = argc > 1 ? argv[1] : "end0";
	static unsigned char tx[1514], rx[1600];
	struct sockaddr_ll sll = { .sll_family = AF_PACKET };
	int ok = 0, lost = 0, bad = 0, bmcr, i, j;

	sk = socket(AF_PACKET, SOCK_RAW, htons(PROTO));
	if (sk < 0) {
		perror("socket");
		return 1;
	}
	strncpy(ifr.ifr_name, ifname, IFNAMSIZ - 1);
	if (ioctl(sk, SIOCGIFFLAGS, &ifr)) {
		perror(ifname);
		return 1;
	}
	ifr.ifr_flags |= IFF_UP;
	if (ioctl(sk, SIOCSIFFLAGS, &ifr)) {
		perror("up");
		return 1;
	}
	ioctl(sk, SIOCGIFINDEX, &ifr);
	sll.sll_ifindex = ifr.ifr_ifindex;
	sll.sll_protocol = htons(PROTO);
	if (bind(sk, (void *)&sll, sizeof(sll))) {
		perror("bind");
		return 1;
	}
	ioctl(sk, SIOCGIFHWADDR, &ifr);
	memcpy(tx, ifr.ifr_hwaddr.sa_data, 6);
	memcpy(tx + 6, ifr.ifr_hwaddr.sa_data, 6);
	tx[12] = PROTO >> 8;
	tx[13] = PROTO & 0xff;

	printf("EPHY  bmcr=%04x bmsr=%04x id=%04x:%04x\n", mdio(0, MII_BMCR, -1),
	       mdio(0, MII_BMSR, -1), mdio(0, MII_PHYSID1, -1), mdio(0, MII_PHYSID2, -1));
	printf("AC300 sys=%04x io=%04x ephy_cfg=%04x\n", mdio(16, 0, -1),
	       mdio(16, 5, -1), mdio(16, 6, -1));

	bmcr = mdio(0, MII_BMCR, -1);
	/* force 100M full duplex first, then close the loop */
	if (bmcr < 0 || mdio(0, MII_BMCR, BMCR_SPEED100 | BMCR_FULLDPLX) ||
	    mdio(0, MII_BMCR, BMCR_LOOPBACK | BMCR_SPEED100 | BMCR_FULLDPLX)) {
		perror("mdio");
		return 1;
	}
	for (i = 0; i < 50 && !carrier(ifname); i++) {
		int v = mdio(0, MII_BMSR, -1);

		if (i < 10 || i % 10 == 0)
			printf("  t=%d00ms bmsr=%04x bmcr=%04x\n", i, v, mdio(0, MII_BMCR, -1));
		usleep(100000);
	}
	printf("loopback carrier=%d after %d00ms\n", carrier(ifname), i);
	fflush(stdout);

	srand(1);
	for (i = 0; carrier(ifname) && i < FRAMES; i++) {
		int len = 60 + rand() % (1514 - 60 + 1), got = 0;
		struct pollfd p = { .fd = sk, .events = POLLIN };

		for (j = 14; j < len; j++)
			tx[j] = rand();
		memcpy(tx + 14, &i, sizeof(i));
		if (send(sk, tx, len, 0) != len) {
			lost++;
			continue;
		}
		while (!got && poll(&p, 1, 200) > 0) {
			struct sockaddr_ll from;
			socklen_t fl = sizeof(from);
			int n = recvfrom(sk, rx, sizeof(rx), 0, (void *)&from, &fl);

			if (n < 18 || from.sll_pkttype == PACKET_OUTGOING ||
			    memcmp(rx + 14, &i, sizeof(i)))
				continue;
			got = 1;
			if (n >= len && !memcmp(rx, tx, len))
				ok++;
			else
				bad++;
		}
		lost += !got;
	}
	mdio(0, MII_BMCR, bmcr | BMCR_ANRESTART);
	printf("RESULT sent=%d ok=%d corrupt=%d lost=%d\n", i, ok, bad, lost);
	return ok == FRAMES ? 0 : 1;
}
