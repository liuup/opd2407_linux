// SPDX-License-Identifier: GPL-2.0
/*
 * nbd-attach: minimal NBD client for an NBD *root* filesystem (OPD2407 initramfs).
 *
 *   nbd-attach HOST PORT /dev/nbdX     connect (fixed-newstyle, export "")
 *   nbd-attach -d /dev/nbdX            disconnect
 *   nbd-attach -w HOST PORT /dev/nbdX [TIMEOUT [DEADCONN]]
 *                                      watchdog: set a request timeout (default 30 s) and a dead-connection
 *                                      grace period (default 600 s), then wait for the kernel's LINK_DEAD
 *                                      multicast and hand it a fresh socket (NBD_CMD_RECONFIGURE). Queued
 *                                      I/O is resubmitted, so a USB-network blip no longer kills the root fs.
 *                                      Runs mlock()ed and never touches the filesystem after start-up.
 *
 * Uses the kernel's generic-netlink NBD interface: after the handshake the TCP
 * socket is handed to the kernel and this program exits. No process has to sit
 * in NBD_DO_IT, so nothing can break the connection by signalling it -- with
 * the classic ioctl interface, systemd's final kill(-1, SIGSTOP/SIGCONT)
 * interrupts NBD_DO_IT and the kernel tears the root device down before the
 * root filesystem can be remounted read-only.
 *
 * HOST must be a numeric IPv4 address (keeps the static binary tiny).
 */
#include <arpa/inet.h>
#include <endian.h>
#include <errno.h>
#include <fcntl.h>
#include <linux/genetlink.h>
#include <linux/nbd-netlink.h>
#include <linux/netlink.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <stdint.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>

#define NBD_OPT_EXPORT_NAME 1
#define IHAVEOPT 0x49484156454F5054ULL
#define FLAG_FIXED_NEWSTYLE 1
#define FLAG_NO_ZEROES 2
#define BLKSIZE 4096

static void die(const char *what)
{
	fprintf(stderr, "nbd-attach: %s: %s\n", what, strerror(errno));
	exit(1);
}

static void readall(int fd, void *buf, size_t n)
{
	char *p = buf;
	while (n) {
		ssize_t r = read(fd, p, n);
		if (r <= 0) {
			if (r < 0 && errno == EINTR)
				continue;
			if (r == 0)
				errno = ECONNRESET;
			die("read");
		}
		p += r;
		n -= r;
	}
}

static int read_soft(int fd, void *buf, size_t n)
{
	char *p = buf;
	while (n) {
		ssize_t r = read(fd, p, n);
		if (r < 0 && errno == EINTR)
			continue;
		if (r <= 0)
			return -1;
		p += r;
		n -= r;
	}
	return 0;
}

static void writeall(int fd, const void *buf, size_t n)
{
	const char *p = buf;
	while (n) {
		ssize_t r = write(fd, p, n);
		if (r <= 0) {
			if (r < 0 && errno == EINTR)
				continue;
			die("write");
		}
		p += r;
		n -= r;
	}
}

static int tcp_connect(const char *host, const char *port)
{
	struct sockaddr_in sa = { .sin_family = AF_INET, .sin_port = htons(atoi(port)) };
	int fd, one = 1;

	if (inet_pton(AF_INET, host, &sa.sin_addr) != 1) {
		fprintf(stderr, "nbd-attach: HOST must be an IPv4 address\n");
		exit(2);
	}
	fd = socket(AF_INET, SOCK_STREAM, 0);
	if (fd < 0)
		die("socket");
	if (connect(fd, (struct sockaddr *)&sa, sizeof(sa)))
		die("connect");
	setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &one, sizeof(one));
	setsockopt(fd, SOL_SOCKET, SO_KEEPALIVE, &one, sizeof(one));
	return fd;
}

/* ---------------- minimal generic netlink ---------------- */

struct msg {
	struct nlmsghdr nh;
	struct genlmsghdr gh;
	char buf[512];
};

static struct nlattr *put_attr(struct msg *m, uint16_t type, const void *data, uint16_t len)
{
	struct nlattr *a = (struct nlattr *)((char *)m + NLMSG_ALIGN(m->nh.nlmsg_len));
	a->nla_type = type;
	a->nla_len = NLA_HDRLEN + len;
	if (len)
		memcpy((char *)a + NLA_HDRLEN, data, len);
	m->nh.nlmsg_len = NLMSG_ALIGN(m->nh.nlmsg_len) + NLA_ALIGN(a->nla_len);
	return a;
}

static void put_u32(struct msg *m, uint16_t t, uint32_t v) { put_attr(m, t, &v, 4); }
static void put_u64(struct msg *m, uint16_t t, uint64_t v) { put_attr(m, t, &v, 8); }

static struct nlattr *nest_start(struct msg *m, uint16_t type)
{
	return put_attr(m, type | NLA_F_NESTED, NULL, 0);
}

static void nest_end(struct msg *m, struct nlattr *a)
{
	a->nla_len = (char *)m + m->nh.nlmsg_len - (char *)a;
}

static void msg_init(struct msg *m, uint16_t family, uint8_t cmd)
{
	memset(m, 0, sizeof(*m));
	m->nh.nlmsg_len = NLMSG_LENGTH(GENL_HDRLEN);
	m->nh.nlmsg_type = family;
	m->nh.nlmsg_flags = NLM_F_REQUEST | NLM_F_ACK;
	m->nh.nlmsg_seq = 1;
	m->gh.cmd = cmd;
	m->gh.version = 1;
}

/* send and wait for the ACK / error; optional reply buffer for GETFAMILY */
static int nl_talk(int nl, struct msg *m, char *reply, size_t rlen)
{
	char buf[8192];
	struct sockaddr_nl sa = { .nl_family = AF_NETLINK };
	ssize_t n;

	if (sendto(nl, m, m->nh.nlmsg_len, 0, (struct sockaddr *)&sa, sizeof(sa)) < 0)
		die("netlink send");
	for (;;) {
		struct nlmsghdr *h;
		n = recv(nl, buf, sizeof(buf), 0);
		if (n < 0)
			die("netlink recv");
		for (h = (struct nlmsghdr *)buf; NLMSG_OK(h, (unsigned)n); h = NLMSG_NEXT(h, n)) {
			if (h->nlmsg_type == NLMSG_ERROR) {
				int err = ((struct nlmsgerr *)NLMSG_DATA(h))->error;
				return err;			/* 0 = ACK */
			}
			if (reply && h->nlmsg_len <= rlen)
				memcpy(reply, h, h->nlmsg_len);
		}
	}
}

static uint16_t nbd_family(int nl)
{
	struct msg m;
	char reply[4096];
	struct nlmsghdr *h = (struct nlmsghdr *)reply;
	struct nlattr *a;
	int len, err;

	msg_init(&m, GENL_ID_CTRL, CTRL_CMD_GETFAMILY);
	put_attr(&m, CTRL_ATTR_FAMILY_NAME, NBD_GENL_FAMILY_NAME, sizeof(NBD_GENL_FAMILY_NAME));
	memset(reply, 0, sizeof(reply));
	err = nl_talk(nl, &m, reply, sizeof(reply));
	if (err) {
		errno = -err;
		die("netlink family 'nbd' (CONFIG_BLK_DEV_NBD?)");
	}
	len = h->nlmsg_len - NLMSG_LENGTH(GENL_HDRLEN);
	for (a = (struct nlattr *)((char *)NLMSG_DATA(h) + GENL_HDRLEN); len >= NLA_HDRLEN && a->nla_len >= NLA_HDRLEN;
	     len -= NLA_ALIGN(a->nla_len), a = (struct nlattr *)((char *)a + NLA_ALIGN(a->nla_len)))
		if ((a->nla_type & NLA_TYPE_MASK) == CTRL_ATTR_FAMILY_ID)
			return *(uint16_t *)((char *)a + NLA_HDRLEN);
	fprintf(stderr, "nbd-attach: no family id in reply\n");
	exit(1);
}

static int dev_index(const char *dev)
{
	const char *p = strstr(dev, "nbd");
	if (!p || p[3] < '0' || p[3] > '9') {
		fprintf(stderr, "nbd-attach: %s is not an nbd device\n", dev);
		exit(2);
	}
	return atoi(p + 3);
}

static int netlink_open(void)
{
	int nl = socket(AF_NETLINK, SOCK_RAW | SOCK_CLOEXEC, NETLINK_GENERIC);
	if (nl < 0)
		die("netlink socket");
	return nl;
}

static int do_disconnect(const char *dev)
{
	int nl = netlink_open(), err;
	struct msg m;

	msg_init(&m, nbd_family(nl), NBD_CMD_DISCONNECT);
	put_u32(&m, NBD_ATTR_INDEX, dev_index(dev));
	err = nl_talk(nl, &m, NULL, 0);
	if (err) {
		errno = -err;
		die("NBD_CMD_DISCONNECT");
	}
	return 0;
}


struct export { int sock; uint64_t size; uint16_t tflags; };

/* connect + fixed-newstyle handshake; returns -1 (errno set) instead of exiting when soft != 0 */
static int nbd_handshake(const char *host, const char *port, struct export *ex, int soft)
{
	char magic[8];
	uint64_t opt_magic;
	uint16_t hflags;
	uint32_t cflags;
	struct sockaddr_in sa = { .sin_family = AF_INET, .sin_port = htons(atoi(port)) };
	int fd, one = 1;
	struct timeval tv = { .tv_sec = 10 };

	if (!soft) {
		ex->sock = tcp_connect(host, port);
	} else {
		inet_pton(AF_INET, host, &sa.sin_addr);
		fd = socket(AF_INET, SOCK_STREAM, 0);
		if (fd < 0)
			return -1;
		setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));
		setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
		if (connect(fd, (struct sockaddr *)&sa, sizeof(sa))) {
			close(fd);
			return -1;
		}
		setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &one, sizeof(one));
		setsockopt(fd, SOL_SOCKET, SO_KEEPALIVE, &one, sizeof(one));
		ex->sock = fd;
	}
#define RD(b, n) do { if (soft ? read_soft(ex->sock, b, n) : (readall(ex->sock, b, n), 0)) goto fail; } while (0)
#define WR(b, n) do { if (soft ? write(ex->sock, b, n) != (ssize_t)(n) : (writeall(ex->sock, b, n), 0)) goto fail; } while (0)
	RD(magic, 8);
	if (memcmp(magic, "NBDMAGIC", 8))
		goto fail;
	RD(&opt_magic, 8);
	if (be64toh(opt_magic) != IHAVEOPT)
		goto fail;
	RD(&hflags, 2);
	hflags = be16toh(hflags);
	cflags = htobe32(FLAG_FIXED_NEWSTYLE | (hflags & FLAG_NO_ZEROES));
	WR(&cflags, 4);
	{
		struct __attribute__((packed)) { uint64_t magic; uint32_t opt, len; } o = {
			htobe64(IHAVEOPT), htobe32(NBD_OPT_EXPORT_NAME), 0 };
		WR(&o, sizeof(o));
	}
	RD(&ex->size, 8);
	ex->size = be64toh(ex->size);
	RD(&ex->tflags, 2);
	ex->tflags = be16toh(ex->tflags);
	if (!(hflags & FLAG_NO_ZEROES)) {
		char zeroes[124];
		RD(zeroes, sizeof(zeroes));
	}
	if (soft) {	/* the kernel wants a blocking socket without our timeouts */
		struct timeval z = { 0 };
		setsockopt(ex->sock, SOL_SOCKET, SO_SNDTIMEO, &z, sizeof(z));
		setsockopt(ex->sock, SOL_SOCKET, SO_RCVTIMEO, &z, sizeof(z));
	}
	return 0;
fail:
	if (!soft) {
		fprintf(stderr, "nbd-attach: bad handshake from server\n");
		exit(1);
	}
	close(ex->sock);
	return -1;
#undef RD
#undef WR
}

/* ---------------- watchdog / reconnect (-w) ---------------- */

static int kmsg = -1;
static void __attribute__((format(printf, 1, 2))) klog(const char *fmt, ...)
{
	char line[200];
	va_list ap;
	int n = snprintf(line, sizeof(line), "<6>nbd-attach: ");
	va_start(ap, fmt);
	n += vsnprintf(line + n, sizeof(line) - n, fmt, ap);
	va_end(ap);
	if (n >= (int)sizeof(line))
		n = sizeof(line) - 1;
	if (kmsg >= 0)
		write(kmsg, line, n);
	else
		fprintf(stderr, "%s", line + 3);
}

/* resolve family id and the "nbd_mc_group" multicast group id */
static uint16_t nbd_family_mcast(int nl, uint32_t *grp)
{
	struct msg m;
	char reply[4096];
	struct nlmsghdr *h = (struct nlmsghdr *)reply;
	struct nlattr *a;
	uint16_t fam = 0;
	int len, err;

	*grp = 0;
	msg_init(&m, GENL_ID_CTRL, CTRL_CMD_GETFAMILY);
	put_attr(&m, CTRL_ATTR_FAMILY_NAME, NBD_GENL_FAMILY_NAME, sizeof(NBD_GENL_FAMILY_NAME));
	memset(reply, 0, sizeof(reply));
	err = nl_talk(nl, &m, reply, sizeof(reply));
	if (err) {
		errno = -err;
		die("netlink family 'nbd'");
	}
	len = h->nlmsg_len - NLMSG_LENGTH(GENL_HDRLEN);
	for (a = (struct nlattr *)((char *)NLMSG_DATA(h) + GENL_HDRLEN); len >= NLA_HDRLEN && a->nla_len >= NLA_HDRLEN;
	     len -= NLA_ALIGN(a->nla_len), a = (struct nlattr *)((char *)a + NLA_ALIGN(a->nla_len))) {
		int t = a->nla_type & NLA_TYPE_MASK;
		if (t == CTRL_ATTR_FAMILY_ID)
			fam = *(uint16_t *)((char *)a + NLA_HDRLEN);
		if (t == CTRL_ATTR_MCAST_GROUPS) {
			struct nlattr *g = (struct nlattr *)((char *)a + NLA_HDRLEN);
			int glen = a->nla_len - NLA_HDRLEN;
			for (; glen >= NLA_HDRLEN && g->nla_len >= NLA_HDRLEN;
			     glen -= NLA_ALIGN(g->nla_len), g = (struct nlattr *)((char *)g + NLA_ALIGN(g->nla_len))) {
				struct nlattr *f = (struct nlattr *)((char *)g + NLA_HDRLEN);
				int flen = g->nla_len - NLA_HDRLEN;
				uint32_t id = 0; int match = 0;
				for (; flen >= NLA_HDRLEN && f->nla_len >= NLA_HDRLEN;
				     flen -= NLA_ALIGN(f->nla_len), f = (struct nlattr *)((char *)f + NLA_ALIGN(f->nla_len))) {
					if ((f->nla_type & NLA_TYPE_MASK) == CTRL_ATTR_MCAST_GRP_ID)
						id = *(uint32_t *)((char *)f + NLA_HDRLEN);
					if ((f->nla_type & NLA_TYPE_MASK) == CTRL_ATTR_MCAST_GRP_NAME &&
					    !strcmp((char *)f + NLA_HDRLEN, NBD_GENL_MCAST_GROUP_NAME))
						match = 1;
				}
				if (match)
					*grp = id;
			}
		}
	}
	if (!fam) {
		fprintf(stderr, "nbd-attach: no family id in reply\n");
		exit(1);
	}
	return fam;
}

static int reconfigure(int nl, uint16_t fam, int index, int sock, uint64_t timeout, uint64_t deadconn)
{
	struct msg m;
	struct nlattr *socks, *item;

	msg_init(&m, fam, NBD_CMD_RECONFIGURE);
	put_u32(&m, NBD_ATTR_INDEX, index);
	if (timeout)
		put_u64(&m, NBD_ATTR_TIMEOUT, timeout);
	if (deadconn)
		put_u64(&m, NBD_ATTR_DEAD_CONN_TIMEOUT, deadconn);
	if (sock >= 0) {
		socks = nest_start(&m, NBD_ATTR_SOCKETS);
		item = nest_start(&m, NBD_SOCK_ITEM);
		put_u32(&m, NBD_SOCK_FD, sock);
		nest_end(&m, item);
		nest_end(&m, socks);
	}
	return nl_talk(nl, &m, NULL, 0);
}

static int do_watch(const char *host, const char *port, const char *dev, uint64_t timeout, uint64_t deadconn)
{
	int index = dev_index(dev), cmd_nl = netlink_open(), ev_nl = netlink_open(), err;
	uint32_t grp;
	uint16_t fam = nbd_family_mcast(cmd_nl, &grp);
	struct in_addr ia;

	if (inet_pton(AF_INET, host, &ia) != 1) {
		fprintf(stderr, "nbd-attach: HOST must be an IPv4 address\n");
		return 2;
	}
	kmsg = open("/dev/kmsg", O_WRONLY | O_CLOEXEC);
	if (mlockall(MCL_CURRENT | MCL_FUTURE))
		klog("mlockall failed (%s)\n", strerror(errno));
	if (!grp) {
		klog("no multicast group %s\n", NBD_GENL_MCAST_GROUP_NAME);
		return 1;
	}
	{
		struct sockaddr_nl sa = { .nl_family = AF_NETLINK };
		if (bind(ev_nl, (struct sockaddr *)&sa, sizeof(sa)))
			die("bind event socket");
	}
	if (setsockopt(ev_nl, SOL_NETLINK, NETLINK_ADD_MEMBERSHIP, &grp, sizeof(grp)))
		die("NETLINK_ADD_MEMBERSHIP");
	err = reconfigure(cmd_nl, fam, index, -1, timeout, deadconn);
	if (err) {
		errno = -err;
		die("NBD_CMD_RECONFIGURE (timeouts)");
	}
	klog("watching %s: request timeout %llus, dead-connection grace %llus\n", dev,
	     (unsigned long long)timeout, (unsigned long long)deadconn);

	for (;;) {
		char buf[4096];
		ssize_t n = recv(ev_nl, buf, sizeof(buf), 0);
		struct nlmsghdr *h;

		if (n < 0) {
			if (errno == EINTR || errno == ENOBUFS)
				continue;
			die("netlink recv");
		}
		for (h = (struct nlmsghdr *)buf; NLMSG_OK(h, (unsigned)n); h = NLMSG_NEXT(h, n)) {
			struct genlmsghdr *g = NLMSG_DATA(h);
			struct nlattr *a = (struct nlattr *)((char *)g + GENL_HDRLEN);
			int len = h->nlmsg_len - NLMSG_LENGTH(GENL_HDRLEN), idx = -1, tries = 0;

			if (getenv("NBD_ATTACH_DEBUG"))
				klog("event type %u cmd %u\n", h->nlmsg_type, g->cmd);
			if (h->nlmsg_type != fam || g->cmd != NBD_CMD_LINK_DEAD)
				continue;
			for (; len >= NLA_HDRLEN && a->nla_len >= NLA_HDRLEN;
			     len -= NLA_ALIGN(a->nla_len), a = (struct nlattr *)((char *)a + NLA_ALIGN(a->nla_len)))
				if ((a->nla_type & NLA_TYPE_MASK) == NBD_ATTR_INDEX)
					idx = *(uint32_t *)((char *)a + NLA_HDRLEN);
			if (idx != index)
				continue;
			klog("link to %s dead, reconnecting\n", host);
			for (;;) {
				struct export ex;
				struct timespec ts = { 2, 0 };

				tries++;
				if (nbd_handshake(host, port, &ex, 1) == 0) {
					err = reconfigure(cmd_nl, fam, index, ex.sock, 0, 0);
					close(ex.sock);	/* the kernel holds its own reference */
					if (!err) {
						klog("reconnected to %s after %d attempt(s)\n", host, tries);
						break;
					}
					klog("RECONFIGURE failed: %s (attempt %d)\n", strerror(-err), tries);
				}
				nanosleep(&ts, NULL);
			}
		}
	}
}

int main(int argc, char **argv)
{
	struct export ex;
	uint16_t family;
	int nl, err;
	struct msg m;
	struct nlattr *socks, *item;

	if (argc == 3 && !strcmp(argv[1], "-d"))
		return do_disconnect(argv[2]);
	if (argc >= 5 && argc <= 7 && !strcmp(argv[1], "-w"))
		return do_watch(argv[2], argv[3], argv[4], argc > 5 ? strtoull(argv[5], NULL, 0) : 30,
				argc > 6 ? strtoull(argv[6], NULL, 0) : 600);
	if (argc != 4) {
		fprintf(stderr, "usage: %s HOST PORT /dev/nbdX | -d /dev/nbdX | -w HOST PORT /dev/nbdX [TIMEOUT [DEADCONN]]\n",
			argv[0]);
		return 2;
	}

	nl = netlink_open();
	family = nbd_family(nl);
	nbd_handshake(argv[1], argv[2], &ex, 0);

	/* hand the socket to the kernel */
	msg_init(&m, family, NBD_CMD_CONNECT);
	put_u32(&m, NBD_ATTR_INDEX, dev_index(argv[3]));
	put_u64(&m, NBD_ATTR_SIZE_BYTES, ex.size);
	put_u64(&m, NBD_ATTR_BLOCK_SIZE_BYTES, BLKSIZE);
	put_u64(&m, NBD_ATTR_SERVER_FLAGS, ex.tflags);
	socks = nest_start(&m, NBD_ATTR_SOCKETS);
	item = nest_start(&m, NBD_SOCK_ITEM);
	put_u32(&m, NBD_SOCK_FD, ex.sock);
	nest_end(&m, item);
	nest_end(&m, socks);
	err = nl_talk(nl, &m, NULL, 0);
	if (err) {
		errno = -err;
		die("NBD_CMD_CONNECT");
	}
	/* the kernel holds its own reference to the socket now */
	printf("nbd-attach: %s connected via netlink, %llu MiB\n", argv[3],
	       (unsigned long long)(ex.size >> 20));
	return 0;
}
