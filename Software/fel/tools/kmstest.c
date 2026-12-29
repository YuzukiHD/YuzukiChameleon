/*
 * Light up one or more connectors with colour bars and report the vblank
 * rate of each. Uses the DRM ioctls directly, so it links statically.
 *
 *   kmstest [-a] [-t seconds] <connector>[:<height>]...
 *   kmstest -t 30 Composite:576 HDMI
 *
 * -a scans out ARGB8888 instead of XRGB8888. Without connectors, they and
 * their modes are listed.
 */
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <time.h>
#include <unistd.h>
#include <drm/drm.h>
#include <drm/drm_mode.h>

#define MAX 16

static int fd;
static int depth = 24;

static void xioctl(unsigned long req, void *arg, const char *what)
{
	if (ioctl(fd, req, arg)) {
		perror(what);
		exit(1);
	}
}

static const char *type_name(uint32_t type)
{
	return type == DRM_MODE_CONNECTOR_Composite ? "Composite" :
	       type == DRM_MODE_CONNECTOR_HDMIA ? "HDMI" : "other";
}

static double now(void)
{
	struct timespec t;

	clock_gettime(CLOCK_MONOTONIC, &t);
	return t.tv_sec + t.tv_nsec / 1e9;
}

/* 75 % colour bars, a grey ramp below them and a white frame at the edges */
static void draw(uint32_t *p, int w, int h, int pitch)
{
	static const uint32_t bar[8] = {
		0xbfbfbf, 0xbfbf00, 0x00bfbf, 0x00bf00,
		0xbf00bf, 0xbf0000, 0x0000bf, 0x000000,
	};
	int x, y;

	for (y = 0; y < h; y++)
		for (x = 0; x < w; x++) {
			uint32_t c = y < h * 3 / 4 ? bar[x * 8 / w] :
				     (uint32_t)(x * 255 / (w - 1)) * 0x010101;

			if (x < 4 || y < 4 || x >= w - 4 || y >= h - 4)
				c = 0xffffff;
			p[y * pitch / 4 + x] = 0xff000000 | c;
		}
}

static uint32_t framebuffer(int w, int h)
{
	struct drm_mode_create_dumb c = { .width = w, .height = h, .bpp = 32 };
	struct drm_mode_map_dumb m = { 0 };
	struct drm_mode_fb_cmd f = { 0 };
	void *map;

	xioctl(DRM_IOCTL_MODE_CREATE_DUMB, &c, "create buffer");
	f.width = w;
	f.height = h;
	f.pitch = c.pitch;
	f.bpp = 32;
	f.depth = depth;
	f.handle = c.handle;
	xioctl(DRM_IOCTL_MODE_ADDFB, &f, "add framebuffer");
	m.handle = c.handle;
	xioctl(DRM_IOCTL_MODE_MAP_DUMB, &m, "map buffer");
	map = mmap(NULL, c.size, PROT_READ | PROT_WRITE, MAP_SHARED, fd,
		   m.offset);
	if (map == MAP_FAILED) {
		perror("mmap");
		exit(1);
	}
	draw(map, w, h, c.pitch);
	return f.fb_id;
}

int main(int argc, char **argv)
{
	uint32_t crtcs[MAX], conns[MAX], encs[MAX], fbs[MAX], used = 0;
	uint32_t lit[MAX];
	int nlit = 0, seconds = 5, opt, i, a;
	struct drm_mode_card_res res = { 0 };

	while ((opt = getopt(argc, argv, "at:")) != -1)
		if (opt == 't')
			seconds = atoi(optarg);
		else if (opt == 'a')
			depth = 32;
		else
			return 1;

	for (i = 0; i < 4; i++) {
		char path[32];

		snprintf(path, sizeof(path), "/dev/dri/card%d", i);
		fd = open(path, O_RDWR | O_CLOEXEC);
		if (fd < 0)
			continue;
		memset(&res, 0, sizeof(res));
		if (!ioctl(fd, DRM_IOCTL_MODE_GETRESOURCES, &res) &&
		    res.count_connectors)
			break;
		close(fd);
		fd = -1;
	}
	if (fd < 0) {
		fprintf(stderr, "no display device\n");
		return 1;
	}
	res.crtc_id_ptr = (uintptr_t)crtcs;
	res.connector_id_ptr = (uintptr_t)conns;
	res.encoder_id_ptr = (uintptr_t)encs;
	res.fb_id_ptr = (uintptr_t)fbs;
	res.count_fbs = 0;
	if (res.count_crtcs > MAX || res.count_connectors > MAX ||
	    res.count_encoders > MAX)
		return 1;
	xioctl(DRM_IOCTL_MODE_GETRESOURCES, &res, "resources");

	a = optind;
	do {
		const char *want = a < argc ? argv[a] : NULL;
		int height = 0;

		if (want && strchr(want, ':'))
			height = atoi(strchr(want, ':') + 1);

		for (i = 0; i < (int)res.count_connectors; i++) {
			struct drm_mode_get_connector c = {
				.connector_id = conns[i],
			};
			struct drm_mode_modeinfo modes[128], *m = NULL;
			uint32_t ids[MAX], props[64];
			uint64_t values[64];
			struct drm_mode_get_encoder e = { 0 };
			struct drm_mode_crtc set = { 0 };
			unsigned int j;

			/* a probe with no mode buffer asks the driver again */
			xioctl(DRM_IOCTL_MODE_GETCONNECTOR, &c, "connector");
			if (c.count_modes > 128 || c.count_encoders > MAX ||
			    c.count_props > 64)
				continue;
			c.modes_ptr = (uintptr_t)modes;
			c.encoders_ptr = (uintptr_t)ids;
			c.props_ptr = (uintptr_t)props;
			c.prop_values_ptr = (uintptr_t)values;
			xioctl(DRM_IOCTL_MODE_GETCONNECTOR, &c, "connector");

			if (!want) {
				printf("%s id %u status %u:", type_name(c.connector_type),
				       c.connector_id, c.connection);
				for (j = 0; j < c.count_modes && j < 4; j++)
					printf(" %s@%u", modes[j].name,
					       modes[j].vrefresh);
				printf("\n");
				continue;
			}
			if (strncmp(want, type_name(c.connector_type),
				    strcspn(want, ":")))
				continue;
			for (j = 0; j < c.count_modes && !m; j++)
				if (!height || modes[j].vdisplay == height)
					m = &modes[j];
			if (!m || !c.count_encoders) {
				fprintf(stderr, "%s: no such mode\n", want);
				return 1;
			}
			e.encoder_id = ids[0];
			xioctl(DRM_IOCTL_MODE_GETENCODER, &e, "encoder");
			/* the TV encoder has one CRTC only, HDMI takes either */
			for (j = 0; j < res.count_crtcs; j++)
				if ((e.possible_crtcs & ~used) & (1u << j))
					break;
			if (j == res.count_crtcs) {
				fprintf(stderr, "%s: no free CRTC\n", want);
				return 1;
			}
			used |= 1u << j;
			set.crtc_id = crtcs[j];
			set.fb_id = framebuffer(m->hdisplay, m->vdisplay);
			set.set_connectors_ptr = (uintptr_t)&conns[i];
			set.count_connectors = 1;
			set.mode = *m;
			set.mode_valid = 1;
			xioctl(DRM_IOCTL_MODE_SETCRTC, &set, "set mode");
			printf("%s: %ux%u@%u on CRTC %u\n", want, m->hdisplay,
			       m->vdisplay, m->vrefresh, j);
			lit[nlit++] = j;
			break;
		}
		if (want && i == (int)res.count_connectors) {
			fprintf(stderr, "%s: no such connector\n", want);
			return 1;
		}
	} while (++a < argc);

	for (i = 0; i < nlit; i++) {
		union drm_wait_vblank v = { 0 };
		uint32_t pipe = lit[i] << _DRM_VBLANK_HIGH_CRTC_SHIFT;
		double t0;

		v.request.type = _DRM_VBLANK_RELATIVE | pipe;
		v.request.sequence = 1;
		xioctl(DRM_IOCTL_WAIT_VBLANK, &v, "first vblank");
		t0 = now();
		v.request.type = _DRM_VBLANK_RELATIVE | pipe;
		v.request.sequence = 100;
		xioctl(DRM_IOCTL_WAIT_VBLANK, &v, "100 vblanks");
		printf("CRTC %u: %.2f Hz\n", lit[i], 100 / (now() - t0));
	}
	fflush(stdout);
	if (nlit)
		sleep(seconds);
	return 0;
}
