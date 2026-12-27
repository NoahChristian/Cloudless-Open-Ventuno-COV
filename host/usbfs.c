/*
 * usbfs - the link's USB interface from Linux user space. See usbfs.h.
 *
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2026 Noah Christian
 */

#define _GNU_SOURCE

#include "usbfs.h"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <ftw.h>
#include <limits.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#include <linux/usbdevice_fs.h>

/* How long a send may wait for the device to take it. */
#define SEND_TIMEOUT_MS 5000u

/* ------------------------------------------------------------------ sysfs */

static int attr(const char *dir, const char *name, char *out, size_t cap)
{
	char path[512];
	FILE *f;
	size_t n;

	if ((size_t)snprintf(path, sizeof(path), "%s/%s", dir, name) >= sizeof(path)) {
		return -1;
	}
	f = fopen(path, "r");
	if (f == NULL) {
		return -1;
	}
	if (fgets(out, (int)cap, f) == NULL) {
		fclose(f);
		return -1;
	}
	fclose(f);
	n = strlen(out);
	while (n > 0u && (out[n - 1u] == '\n' || out[n - 1u] == ' ')) {
		out[--n] = '\0';
	}
	return 0;
}

/* An attribute as a number in `base`, or -1 when absent or not a number. */
static long attr_num(const char *dir, const char *name, int base)
{
	char s[32];
	char *end;
	long v;

	if (attr(dir, name, s, sizeof(s)) != 0 || s[0] == '\0') {
		return -1;
	}
	v = strtol(s, &end, base);
	return *end == '\0' ? v : -1;
}

static int is_ifc_of(const struct dirent *d, const char *dev)
{
	size_t n = strlen(dev);

	return strncmp(d->d_name, dev, n) == 0 && d->d_name[n] == ':';
}

/* The interface's bulk endpoints, by direction. */
static void endpoints(const char *ifc, struct ufs_iface *out)
{
	DIR *d = opendir(ifc);
	struct dirent *e;

	out->ep_in = -1;
	out->ep_out = -1;
	out->out_mps = 0;
	if (d == NULL) {
		return;
	}
	while ((e = readdir(d)) != NULL) {
		char ep[512];
		char type[16];
		long addr;

		if (strncmp(e->d_name, "ep_", 3) != 0) {
			continue;
		}
		if ((size_t)snprintf(ep, sizeof(ep), "%s/%s", ifc, e->d_name) >= sizeof(ep)) {
			continue;
		}
		addr = attr_num(ep, "bEndpointAddress", 16);
		if (addr < 0 || attr(ep, "type", type, sizeof(type)) != 0 ||
		    strcmp(type, "Bulk") != 0) {
			continue;
		}
		if ((addr & 0x80) != 0) {
			out->ep_in = (int)addr;
		} else {
			long mps = attr_num(ep, "wMaxPacketSize", 16);

			out->ep_out = (int)addr;
			out->out_mps = mps > 0 ? (int)(mps & 0x7FF) : 0;
		}
	}
	closedir(d);
}

int ufs_find(const char *root, unsigned vid, unsigned pid, unsigned subclass,
             unsigned protocol, struct ufs_iface *out)
{
	struct dirent **devs = NULL;
	int ndev = scandir(root, &devs, NULL, alphasort);
	int found = -1;

	if (ndev < 0) {
		return -1;
	}
	for (int i = 0; i < ndev && found != 0; i++) {
		char dev[512];
		struct dirent **ifcs = NULL;
		int nifc;

		if (devs[i]->d_name[0] == '.' ||
		    (size_t)snprintf(dev, sizeof(dev), "%s/%s", root, devs[i]->d_name) >=
			    sizeof(dev)) {
			continue;
		}
		if (attr_num(dev, "idVendor", 16) != (long)vid ||
		    attr_num(dev, "idProduct", 16) != (long)pid) {
			continue;
		}
		nifc = scandir(dev, &ifcs, NULL, alphasort);
		for (int j = 0; j < nifc && found != 0; j++) {
			char ifc[1024];
			long bus;
			long num;

			if (!is_ifc_of(ifcs[j], devs[i]->d_name) ||
			    (size_t)snprintf(ifc, sizeof(ifc), "%s/%s", dev, ifcs[j]->d_name) >=
				    sizeof(ifc)) {
				continue;
			}
			if (attr_num(ifc, "bInterfaceClass", 16) != 0xFF ||
			    attr_num(ifc, "bInterfaceSubClass", 16) != (long)subclass ||
			    attr_num(ifc, "bInterfaceProtocol", 16) != (long)protocol) {
				continue;
			}
			bus = attr_num(dev, "busnum", 10);
			num = attr_num(dev, "devnum", 10);
			if (bus < 0 || num < 0) {
				continue;
			}
			memset(out, 0, sizeof(*out));
			(void)snprintf(out->node, sizeof(out->node), "/dev/bus/usb/%03ld/%03ld",
				       bus, num);
			out->ifnum = (int)attr_num(ifc, "bInterfaceNumber", 16);
			endpoints(ifc, out);
			if (attr(dev, "speed", out->speed, sizeof(out->speed)) != 0) {
				(void)snprintf(out->speed, sizeof(out->speed), "?");
			}
			found = 0;
		}
		for (int j = 0; j < nifc; j++) {
			free(ifcs[j]);
		}
		free(ifcs);
	}
	for (int i = 0; i < ndev; i++) {
		free(devs[i]);
	}
	free(devs);
	return found;
}

/* ------------------------------------------------------------- transfers */

static uint64_t t_now(void *ctx)
{
	struct timespec ts;

	(void)ctx;
	clock_gettime(CLOCK_MONOTONIC, &ts);
	return (uint64_t)ts.tv_sec * 1000000000u + (uint64_t)ts.tv_nsec;
}

static int submit(struct ufs_link *l, int i)
{
	struct usbdevfs_urb *u = &l->urb[i];

	memset(u, 0, sizeof(*u));
	u->type = USBDEVFS_URB_TYPE_BULK;
	u->endpoint = (unsigned char)l->ifc.ep_in;
	u->buffer = l->buf + (size_t)i * l->urb_bytes;
	u->buffer_length = (int)l->urb_bytes;
	u->usercontext = (void *)(intptr_t)i;
	if (ioctl(l->fd, USBDEVFS_SUBMITURB, u) != 0) {
		return -errno;
	}
	l->queued++;
	return 0;
}

/*
 * A SEND THAT FILLS ITS LAST PACKET ENDS WITH A ZERO-LENGTH ONE. The MCU
 * receives into buffers of several packets and hands one on only when it
 * fills or a short packet ends the transfer, so without it the end of such a
 * send would wait in the MCU for the next send. With the packet size unread,
 * 64 decides: the MCU's bulk endpoints are 64 bytes at full speed and 512 at
 * high speed, and a multiple of 512 is also a multiple of 64.
 * See docs/notes/host/covlink.md, "Ending a send".
 */
static int zlp_after(size_t n, int mps)
{
	size_t m = mps > 0 ? (size_t)mps : 64u;

	return n > 0u && n % m == 0u;
}

/*
 * Statuses after which the endpoint will not deliver again: the device is
 * gone, or the endpoint halted. Any other error is counted, its bytes are
 * still handed on, and the request is queued again; the frame check decides
 * what the bytes were worth.
 */
static int fatal(int status)
{
	return status == -ENODEV || status == -ESHUTDOWN || status == -EPIPE;
}

/* Hand on one reaped receive request's bytes and queue it again. */
static int deliver(struct ufs_link *l, struct lh_host *h, int i)
{
	struct usbdevfs_urb *u = &l->urb[i];

	if (u->status != 0) {
		l->urb_errors++;
		l->last_error = u->status;
	}
	if (u->status == 0 || u->actual_length > 0) {
		lh_received(h, u->buffer, (size_t)u->actual_length);
	}
	if (fatal(u->status)) {
		return u->status;
	}
	return l->closing ? 0 : submit(l, i);
}

/*
 * Receive requests a send reaped while it waited, handed on oldest first and
 * before anything reaped after them, so bytes reach linkhost in the order
 * they arrived. A frame handler that sends can add to the list as it runs.
 */
static int deliver_held(struct ufs_link *l, struct lh_host *h, int *got)
{
	while (l->nheld > 0) {
		int i = l->held[0];
		int e;

		l->nheld--;
		memmove(&l->held[0], &l->held[1], (size_t)l->nheld * sizeof(l->held[0]));
		(*got)++;
		e = deliver(l, h, i);
		if (e != 0) {
			return e;
		}
	}
	return 0;
}

/*
 * Take one completed request from the kernel: 1 when one came, 0 when none
 * had, or a negative errno. The send is marked done; a receive request is
 * held for the next pump, which has the linkhost to hand its bytes to.
 */
static int reap_for_send(struct ufs_link *l)
{
	struct usbdevfs_urb *u = NULL;
	int i;

	if (ioctl(l->fd, USBDEVFS_REAPURBNDELAY, &u) != 0) {
		return errno == EAGAIN ? 0 : -errno;
	}
	i = (int)(intptr_t)u->usercontext;
	if (i == l->nurbs) {
		l->sending = 0;
	} else {
		l->queued--;
		l->held[l->nheld++] = i;
	}
	return 1;
}

/*
 * One request for the whole send, with the zero-length packet in it when the
 * send needs one (USBDEVFS_URB_ZERO_PACKET). Until cov 0.2.4 the packet
 * was a second synchronous call, which cost nearly as much as the first. See docs/notes/host/covlink.md, "Ending a send".
 */
static int t_send(void *ctx, const uint8_t *data, size_t n)
{
	struct ufs_link *l = ctx;
	struct usbdevfs_urb *u = &l->urb[l->nurbs];
	uint64_t until;

	if (n > (size_t)INT_MAX) {
		return -EINVAL;
	}
	if (l->sending) {
		return -EBUSY;
	}
	memset(u, 0, sizeof(*u));
	u->type = USBDEVFS_URB_TYPE_BULK;
	u->endpoint = (unsigned char)l->ifc.ep_out;
	u->flags = zlp_after(n, l->ifc.out_mps) ? USBDEVFS_URB_ZERO_PACKET : 0u;
	u->buffer = (void *)(uintptr_t)data;
	u->buffer_length = (int)n;
	u->usercontext = (void *)(intptr_t)l->nurbs;
	if (ioctl(l->fd, USBDEVFS_SUBMITURB, u) != 0) {
		return -errno;
	}
	l->sending = 1;
	until = t_now(NULL) + (uint64_t)SEND_TIMEOUT_MS * 1000000u;
	while (l->sending) {
		struct pollfd p = { .fd = l->fd, .events = POLLOUT };
		uint64_t now;
		int r = reap_for_send(l);

		if (r < 0) {
			return r;
		}
		if (r > 0) {
			continue;
		}
		now = t_now(NULL);
		if (now >= until) {
			/* Cancel it and wait a bounded time for the kernel to
			 * hand it back; if it never does, the next pump will. */
			(void)ioctl(l->fd, USBDEVFS_DISCARDURB, u);
			until = now + 1000000000u;
			while (l->sending && t_now(NULL) < until) {
				if (reap_for_send(l) == 0) {
					(void)poll(&p, 1, 100);
				}
			}
			return -ETIMEDOUT;
		}
		if (poll(&p, 1, (int)((until - now) / 1000000u) + 1) < 0 && errno != EINTR) {
			return -errno;
		}
	}
	if (u->status != 0) {
		return u->status;
	}
	return u->actual_length == (int)n ? 0 : -EIO;
}

static int t_pump(void *ctx, struct lh_host *h, int timeout_ms)
{
	struct ufs_link *l = ctx;
	struct pollfd p = { .fd = l->fd, .events = POLLOUT };
	int got = 0;
	int r = deliver_held(l, h, &got);

	if (r != 0) {
		return r;
	}
	if (got > 0) {
		return got;
	}
	r = poll(&p, 1, timeout_ms);
	if (r < 0) {
		return errno == EINTR ? 0 : -errno;
	}
	if (r == 0) {
		return 0;
	}
	for (;;) {
		struct usbdevfs_urb *u = NULL;
		int i;
		int e;

		if (ioctl(l->fd, USBDEVFS_REAPURBNDELAY, &u) != 0) {
			if (errno == EAGAIN) {
				break;
			}
			return -errno;
		}
		i = (int)(intptr_t)u->usercontext;
		if (i == l->nurbs) {
			/* A send given up on, handed back only now. */
			l->sending = 0;
			continue;
		}
		l->queued--;
		got++;
		e = deliver(l, h, i);
		if (e == 0) {
			e = deliver_held(l, h, &got);
		}
		if (e != 0) {
			return e;
		}
	}
	if (got == 0 && (p.revents & (POLLHUP | POLLERR | POLLNVAL)) != 0) {
		return -ENODEV;
	}
	return got;
}

struct lh_transport ufs_transport(struct ufs_link *l)
{
	struct lh_transport tp = { .send = t_send, .pump = t_pump, .now_ns = t_now, .ctx = l };

	return tp;
}

static void release(struct ufs_link *l)
{
	unsigned int ifn = (unsigned int)l->ifc.ifnum;

	if (l->fd >= 0) {
		(void)ioctl(l->fd, USBDEVFS_RELEASEINTERFACE, &ifn);
		close(l->fd);
	}
	free(l->urb);
	free(l->buf);
	free(l->held);
	l->fd = -1;
	l->urb = NULL;
	l->buf = NULL;
	l->held = NULL;
}

int ufs_open(struct ufs_link *l, const struct ufs_iface *ifc, int nurbs, size_t urb_bytes)
{
	unsigned int ifn;

	memset(l, 0, sizeof(*l));
	l->fd = -1;
	l->ifc = *ifc;
	if (ifc->ep_in < 0 || ifc->ep_out < 0 || nurbs < 1 || nurbs > 1024 ||
	    urb_bytes < 512u || urb_bytes % 512u != 0u || urb_bytes > (1u << 20)) {
		return -EINVAL;
	}
	l->nurbs = nurbs;
	l->urb_bytes = urb_bytes;
	l->fd = open(ifc->node, O_RDWR | O_CLOEXEC);
	if (l->fd < 0) {
		return -errno;
	}
	ifn = (unsigned int)ifc->ifnum;
	if (ioctl(l->fd, USBDEVFS_CLAIMINTERFACE, &ifn) != 0) {
		int e = -errno;

		close(l->fd);
		l->fd = -1;
		return e;
	}
	l->urb = calloc((size_t)nurbs + 1u, sizeof(*l->urb));
	l->buf = malloc((size_t)nurbs * urb_bytes);
	l->held = calloc((size_t)nurbs, sizeof(*l->held));
	if (l->urb == NULL || l->buf == NULL || l->held == NULL) {
		release(l);
		return -ENOMEM;
	}
	for (int i = 0; i < nurbs; i++) {
		int e = submit(l, i);

		if (e != 0) {
			ufs_close(l);
			return e;
		}
	}
	return 0;
}

/* Cancel what is still queued and wait, a bounded time, for the kernel to
 * hand every request back, so no buffer is freed while it could be written. */
void ufs_close(struct ufs_link *l)
{
	uint64_t until;

	if (l->fd < 0) {
		return;
	}
	l->closing = 1;
	for (int i = 0; i <= l->nurbs; i++) {
		(void)ioctl(l->fd, USBDEVFS_DISCARDURB, &l->urb[i]);
	}
	until = t_now(NULL) + 1000000000u;
	while ((l->queued > 0 || l->sending) && t_now(NULL) < until) {
		struct pollfd p = { .fd = l->fd, .events = POLLOUT };
		struct usbdevfs_urb *u = NULL;

		if (poll(&p, 1, 100) < 0 && errno != EINTR) {
			break;
		}
		while (ioctl(l->fd, USBDEVFS_REAPURBNDELAY, &u) == 0) {
			if ((intptr_t)u->usercontext == l->nurbs) {
				l->sending = 0;
			} else {
				l->queued--;
			}
		}
		if (errno != EAGAIN) {
			break;
		}
	}
	/*
	 * Requests still out after that belong to a device that stopped
	 * answering. Closing the file makes the kernel cancel and free them
	 * itself; only then are the buffers released.
	 */
	release(l);
}

/* -------------------------------------------------------------- selftest */

const char *ufs_selftest_failed_case;

static int mk(const char *root, const char *path, const char *name, const char *value)
{
	char dir[512];
	char file[640];
	char *p;
	FILE *f;

	(void)snprintf(dir, sizeof(dir), "%s/%s", root, path);
	for (p = dir + strlen(root) + 1u; *p != '\0'; p++) {
		if (*p == '/') {
			*p = '\0';
			(void)mkdir(dir, 0700);
			*p = '/';
		}
	}
	(void)mkdir(dir, 0700);
	if (name == NULL) {
		return 0;
	}
	(void)snprintf(file, sizeof(file), "%s/%s", dir, name);
	f = fopen(file, "w");
	if (f == NULL) {
		return -1;
	}
	fprintf(f, "%s\n", value);
	fclose(f);
	return 0;
}

static int rm_one(const char *path, const struct stat *sb, int flag, struct FTW *ftw)
{
	(void)sb;
	(void)flag;
	(void)ftw;
	return remove(path);
}

static void ifc(const char *root, const char *name, const char *sub, const char *proto,
		const char *num, const char *ep)
{
	char path[128];
	char eppath[160];

	(void)snprintf(path, sizeof(path), "1-1/1-1:%s", name);
	(void)mk(root, path, "bInterfaceClass", "ff");
	(void)mk(root, path, "bInterfaceSubClass", sub);
	(void)mk(root, path, "bInterfaceProtocol", proto);
	(void)mk(root, path, "bInterfaceNumber", num);
	(void)snprintf(eppath, sizeof(eppath), "%s/ep_%s", path, ep);
	(void)mk(root, eppath, "bEndpointAddress", ep);
	(void)mk(root, eppath, "type", "Bulk");
}

#define CHECK(cond, name)                                                        \
	do {                                                                    \
		if (!(cond)) {                                                  \
			fails++;                                                \
			if (ufs_selftest_failed_case == NULL) {                 \
				ufs_selftest_failed_case = (name);              \
			}                                                       \
		}                                                               \
	} while (0)

/*
 * ufs_find against a made-up sysfs tree, as python/cov/usblink.py's selftest
 * does: the CAN interface and three more decoys are vendor class too, each
 * matching on all but one field and sorted ahead of the real one.
 */
int ufs_selftest(void)
{
	char root[] = "/tmp/covlink-sysfs-XXXXXX";
	struct ufs_iface f;
	int fails = 0;

	ufs_selftest_failed_case = NULL;
	if (mkdtemp(root) == NULL) {
		ufs_selftest_failed_case = "a temporary directory for the tree";
		return 1;
	}
	(void)mk(root, "1-1", "idVendor", "1209");
	(void)mk(root, "1-1", "idProduct", "0001");
	(void)mk(root, "1-1", "busnum", "1");
	(void)mk(root, "1-1", "devnum", "7");
	(void)mk(root, "1-1", "speed", "480");
	ifc(root, "1.0", "00", "01", "00", "81");
	ifc(root, "1.1", "c0", "00", "01", "81");
	ifc(root, "1.2", "00", "00", "02", "81");
	ifc(root, "1.3", "c0", "01", "03", "83");
	(void)mk(root, "1-1/1-1:1.3/ep_04", "bEndpointAddress", "04");
	(void)mk(root, "1-1/1-1:1.3/ep_04", "type", "Bulk");
	(void)mk(root, "1-1/1-1:1.3/ep_04", "wMaxPacketSize", "0200");
	(void)mk(root, "1-1/1-1:1.3/ep_85", "bEndpointAddress", "85");
	(void)mk(root, "1-1/1-1:1.3/ep_85", "type", "Interrupt");

	memset(&f, 0, sizeof(f));
	CHECK(ufs_find(root, 0x1209u, 0x0001u, 0xC0u, 0x01u, &f) == 0 &&
	      strcmp(f.node, "/dev/bus/usb/001/007") == 0 && f.ifnum == 3 &&
	      f.ep_in == 0x83 && f.ep_out == 0x04 && strcmp(f.speed, "480") == 0,
	      "the link interface is found by subclass and protocol, not the CAN one");
	CHECK(f.out_mps == 512, "the OUT endpoint's packet size is read, in hex");
	CHECK(zlp_after(1024u, 512) && zlp_after(4096u, 512) && zlp_after(512u, 512),
	      "a send of whole packets is followed by a zero-length one");
	CHECK(!zlp_after(1011u, 512) && !zlp_after(64u, 512) && !zlp_after(0u, 512),
	      "a send ending in a short packet, or empty, is not");
	CHECK(zlp_after(512u, 0) && zlp_after(64u, 0) && !zlp_after(1000u, 0),
	      "with the packet size unread, every multiple of 64 is");
	CHECK(ufs_find(root, 0x1209u, 0x0002u, 0xC0u, 0x01u, &f) != 0,
	      "another product still refuses");
	CHECK(ufs_find(root, 0x1209u, 0x0001u, 0xC0u, 0x02u, &f) != 0,
	      "another protocol still refuses");
	{
		char missing[64];

		(void)snprintf(missing, sizeof(missing), "%s/none", root);
		CHECK(ufs_find(missing, 0x1209u, 0x0001u, 0xC0u, 0x01u, &f) != 0,
		      "a missing sysfs directory is not found, not a crash");
	}
	(void)nftw(root, rm_one, 16, FTW_DEPTH | FTW_PHYS);
	return fails;
}
