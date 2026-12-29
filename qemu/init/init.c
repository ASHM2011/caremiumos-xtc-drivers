// SPDX-License-Identifier: GPL-2.0
/*
 * Minimal freestanding init for the QEMU ARM virt driver smoke test.
 * Built with arm-linux-gnueabi-gcc -nostdlib; no libc or external files.
 */
#define SYS_exit	1
#define SYS_read	3
#define SYS_write	4
#define SYS_open	5
#define SYS_ioctl	54
#define SYS_close	6
#define SYS_mount	21
#define SYS_mkdir	39
#define SYS_reboot	88
#define SYS_init_module	128
#define SYS_nanosleep	162
#define SYS_socket	281
#define SYS_bind	282
#define SYS_sendto	290
#define SYS_recv	291

#define O_RDONLY	0
#define O_WRONLY	1
#define O_RDWR		2
#define O_NONBLOCK	04000

/* Synthetic BBD ASIC HSI frame carrying one accel sensor report. */
static const unsigned char bbd_rx_test[] = {
	0xb0,0x00,0x00,0x84,0x00,0x21,0x80,0x81,0x7f,0x00,0xaa,0x01,0x01,0xfe,
	0xb0,0x04,0x02,0x00,0x00,0x00,0x70,0x00,0x00,0x00,0x6c,0x00,0x00,0x00,
	0x00,0x00,0x78,0x56,0x34,0x12,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
	0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
	0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
	0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
	0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x01,0x00,0x00,0x00,
	0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
	0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0xb0,0x04,0xb0,0x04,
	0xb0,0x04,0xb0,0x04,0x22,0x22,0x22,0x22,0x7f,0x00,0x00,0x00,0x00,0x00,
	0xee,0xee,0x71,0xb0,0x01,
};

struct timespec {
	long tv_sec;
	long tv_nsec;
};

static long sc1(long n, long a)
{
	register long r0 asm("r0") = a;
	register long r7 asm("r7") = n;

	asm volatile("svc #0" : "+r"(r0) : "r"(r7) : "memory");
	return r0;
}

static long sc3(long n, long a, long b, long c)
{
	register long r0 asm("r0") = a;
	register long r1 asm("r1") = b;
	register long r2 asm("r2") = c;
	register long r7 asm("r7") = n;

	asm volatile("svc #0" : "+r"(r0)
		     : "r"(r1), "r"(r2), "r"(r7) : "memory");
	return r0;
}

static long sc4(long n, long a, long b, long c, long d)
{
	register long r0 asm("r0") = a;
	register long r1 asm("r1") = b;
	register long r2 asm("r2") = c;
	register long r3 asm("r3") = d;
	register long r7 asm("r7") = n;

	asm volatile("svc #0" : "+r"(r0)
		     : "r"(r1), "r"(r2), "r"(r3), "r"(r7) : "memory");
	return r0;
}

static long sc5(long n, long a, long b, long c, long d, long e)
{
	register long r0 asm("r0") = a;
	register long r1 asm("r1") = b;
	register long r2 asm("r2") = c;
	register long r3 asm("r3") = d;
	register long r4 asm("r4") = e;
	register long r7 asm("r7") = n;

	asm volatile("svc #0" : "+r"(r0)
		     : "r"(r1), "r"(r2), "r"(r3), "r"(r4), "r"(r7)
		     : "memory");
	return r0;
}

static long sc6(long n, long a, long b, long c, long d, long e, long f)
{
	register long r0 asm("r0") = a;
	register long r1 asm("r1") = b;
	register long r2 asm("r2") = c;
	register long r3 asm("r3") = d;
	register long r4 asm("r4") = e;
	register long r5 asm("r5") = f;
	register long r7 asm("r7") = n;

	asm volatile("svc #0" : "+r"(r0)
		     : "r"(r1), "r"(r2), "r"(r3), "r"(r4), "r"(r5),
		       "r"(r7)
		     : "memory");
	return r0;
}

static void xmemcpy(void *dst, const void *src, int n)
{
	unsigned char *d = dst;
	const unsigned char *s = src;
	int i;

	for (i = 0; i < n; i++)
		d[i] = s[i];
}

static int str_len(const char *s)
{
	int n = 0;

	while (s[n])
		n++;
	return n;
}

static void print(const char *s)
{
	sc3(SYS_write, 1, (long)s, str_len(s));
}

static void print_hex(long v)
{
	char buf[19];
	int i;
	unsigned long u = (unsigned long)v;

	buf[0] = '0';
	buf[1] = 'x';
	for (i = 0; i < 16; i++) {
		int d = (u >> (60 - 4 * i)) & 0xf;

		buf[2 + i] = d < 10 ? ('0' + d) : ('a' + d - 10);
	}
	buf[18] = '\0';
	print(buf);
}

static int open_rw(const char *path, int flags)
{
	return sc3(SYS_open, (long)path, flags, 0);
}

static int file_exists(const char *path)
{
	int fd = open_rw(path, O_RDONLY);

	if (fd < 0)
		return 0;
	sc1(SYS_close, fd);
	return 1;
}

static void show_file(const char *path)
{
	char buf[256];
	int fd;
	long n;

	print("QEMU-TEST: read ");
	print(path);
	print(" -> ");
	fd = open_rw(path, O_RDONLY);
	if (fd < 0) {
		print("open err ");
		print_hex(fd);
		print("\n");
		return;
	}
	n = sc3(SYS_read, fd, (long)buf, sizeof(buf) - 1);
	sc1(SYS_close, fd);
	if (n < 0) {
		print("read err ");
		print_hex(n);
		print("\n");
		return;
	}
	buf[n] = '\0';
	print(buf);
	if (n == 0 || buf[n - 1] != '\n')
		print("\n");
}

static void write_file(const char *path, const char *data, int len)
{
	int fd;
	long n;

	print("QEMU-TEST: write ");
	print(path);
	print(" -> ");
	fd = open_rw(path, O_WRONLY);
	if (fd < 0) {
		print("open err ");
		print_hex(fd);
		print("\n");
		return;
	}
	n = sc3(SYS_write, fd, (long)data, len);
	sc1(SYS_close, fd);
	if (n < 0) {
		print("write err ");
		print_hex(n);
	} else {
		print("ok ");
		print_hex(n);
	}
	print("\n");
}

static void sleep_ms(long ms)
{
	struct timespec ts;

	ts.tv_sec = ms / 1000;
	ts.tv_nsec = (ms % 1000) * 1000000L;
	sc3(SYS_nanosleep, (long)&ts, 0, 0);
}

static unsigned char module_buf[700000];
static char module_args[1] = { 0 };

static void load_module(const char *path)
{
	int fd;
	long n, total = 0, r;

	print("QEMU-TEST: init_module ");
	print(path);
	print(" -> ");
	fd = open_rw(path, O_RDONLY);
	if (fd < 0) {
		print("open err ");
		print_hex(fd);
		print("\n");
		return;
	}
	/* finit_module(fd, args=NULL, flags=0) syscall 379 on ARM */
	r = sc3(379, fd, (long)module_args, 0);
	sc1(SYS_close, fd);
	print("ret=");
	print_hex(r);
	print("\n");
}

void _start(void)
{
	long ret;

	print("\n=== XTC_CLEAN_QEMU_TEST_START ===\n");

	sc3(SYS_mkdir, (long)"/proc", 0755, 0);
	sc3(SYS_mkdir, (long)"/sys", 0755, 0);
	sc3(SYS_mkdir, (long)"/sys/kernel", 0755, 0);
	sc3(SYS_mkdir, (long)"/sys/kernel/debug", 0755, 0);

	ret = sc5(SYS_mount, (long)"sysfs", (long)"/sys", (long)"sysfs",
		  0, 0);
	print("QEMU-TEST: mount sysfs -> ");
	print_hex(ret);
	print("\n");
	ret = sc5(SYS_mount, (long)"proc", (long)"/proc", (long)"proc",
		  0, 0);
	print("QEMU-TEST: mount proc -> ");
	print_hex(ret);
	print("\n");
	ret = sc5(SYS_mount, (long)"debugfs", (long)"/sys/kernel/debug",
		  (long)"debugfs", 0, 0);
	print("QEMU-TEST: mount debugfs -> ");
	print_hex(ret);
	print("\n");
	ret = sc5(SYS_mount, (long)"devtmpfs", (long)"/dev", (long)"devtmpfs",
		  0, 0);
	print("QEMU-TEST: mount devtmpfs -> ");
	print_hex(ret);
	print("\n");

	/* Load all ten clean drivers as modules from the initramfs. */
	load_module("/modules/xtc_misc.ko");
	load_module("/modules/xtc_vibrator.ko");
	load_module("/modules/xtc_hall.ko");
	load_module("/modules/xtc_msg_hub.ko");
	load_module("/modules/xtc_bt_power.ko");
	load_module("/modules/xtc_bt_lpm.ko");
	load_module("/modules/zinitix_bt541.ko");
	load_module("/modules/cyttsp5.ko");
	load_module("/modules/snd-soc-aw88261.ko");
	load_module("/modules/panel_rm69092.ko");
	load_module("/modules/pn544_i2c.ko");
	load_module("/modules/xtc_bbd.ko");
	load_module("/modules/sensors_ssc.ko");
	load_module("/modules/snd-soc-tas2562.ko");
	load_module("/modules/snd-soc-tfa98xx.ko");

	/* msg_hub vendor sysfs/netlink ABI */
	if (file_exists("/sys/kernel/xtc_msg_hub/msg_switch")) {
		show_file("/sys/kernel/xtc_msg_hub/msg_switch");
		show_file("/sys/kernel/xtc_msg_hub/msg_hub");
		write_file("/sys/kernel/xtc_msg_hub/msg_switch", "off\n", 4);
		show_file("/sys/kernel/xtc_msg_hub/msg_switch");
		write_file("/sys/kernel/xtc_msg_hub/msg_switch", "on\n", 3);
		show_file("/sys/kernel/xtc_msg_hub/msg_switch");
	}

	/* msg_hub netlink handshake + binary message forwarding */
	if (file_exists("/sys/kernel/xtc_msg_hub/msg_hub")) {
		int nlfd = sc3(SYS_socket, 16, 3, 23); /* AF_NETLINK, SOCK_RAW, 23 */
		unsigned char kaddr[12];
		unsigned char nbuf[512];
		unsigned char nmsg[24];
		static unsigned char hub_msg[292];
		long r;
		int i;
		int ok;

		for (i = 0; i < 12; i++)
			kaddr[i] = 0;
		kaddr[0] = 16; /* nl_family = AF_NETLINK */
		print("QEMU-TEST: netlink socket(23) -> ");
		print_hex(nlfd);
		print("\n");
		if (nlfd >= 0) {
			r = sc3(SYS_bind, nlfd, (long)kaddr, 12);
			print("QEMU-TEST: netlink bind -> ");
			print_hex(r);
			print("\n");

			for (i = 0; i < 24; i++)
				nmsg[i] = 0;
			*(unsigned int *)&nmsg[0] = 21; /* nlmsg_len */
			*(unsigned short *)&nmsg[4] = 0x10;
			xmemcpy(&nmsg[16], "hello", 5);
			r = sc6(SYS_sendto, nlfd, (long)nmsg, 21, 0,
				(long)kaddr, 12);
			print("QEMU-TEST: netlink handshake send -> ");
			print_hex(r);
			print("\n");

			r = sc4(SYS_recv, nlfd, (long)nbuf, sizeof(nbuf), 0);
			ok = (r >= 20 && nbuf[16] == 'a' && nbuf[17] == 'c' &&
			      nbuf[18] == 'k');
			print("QEMU-TEST: netlink handshake ack -> ");
			print(ok ? "PASS" : "FAIL");
			print(" n=");
			print_hex(r);
			print("\n");

			show_file("/sys/kernel/xtc_msg_hub/msg_hub");

			for (i = 0; i < 292; i++)
				hub_msg[i] = 0;
			*(int *)&hub_msg[0] = 1;
			xmemcpy(&hub_msg[4], "qemu", 4);
			xmemcpy(&hub_msg[20], "test", 4);
			xmemcpy(&hub_msg[36], "hello", 5);
			write_file("/sys/kernel/xtc_msg_hub/msg_hub",
				   (const char *)hub_msg, 292);
			r = sc4(SYS_recv, nlfd, (long)nbuf, sizeof(nbuf), 0);
			ok = (r >= 308 && *(int *)&nbuf[16] == 1 &&
			      nbuf[20] == 'q' && nbuf[21] == 'e' &&
			      nbuf[36] == 't' && nbuf[37] == 'e' &&
			      nbuf[52] == 'h' && nbuf[53] == 'e');
			print("QEMU-TEST: netlink msg_hub forward -> ");
			print(ok ? "PASS" : "FAIL");
			print(" n=");
			print_hex(r);
			print("\n");
			sc1(SYS_close, nlfd);
		}
	}

	/* hall sensor status via /proc/xtchall */
	if (file_exists("/proc/xtchall"))
		show_file("/proc/xtchall");

	/* bluetooth power misc device ioctl ABI */
	if (file_exists("/dev/btpower")) {
		ret = open_rw("/dev/btpower", O_RDWR);
		print("QEMU-TEST: open /dev/btpower -> ");
		print_hex(ret);
		print("\n");
		if (ret >= 0) {
			int fd = (int)ret;
			long r;

			r = sc3(SYS_ioctl, fd, 0xbfad, 1);
			print("QEMU-TEST: ioctl BT_CMD_PWR_CTRL(1) -> ");
			print_hex(r);
			print("\n");
			r = sc3(SYS_ioctl, fd, 0xbfee, 0);
			print("QEMU-TEST: ioctl invalid -> ");
			print_hex(r);
			print("\n");
			r = sc3(SYS_ioctl, fd, 0xbfad, 0);
			print("QEMU-TEST: ioctl BT_CMD_PWR_CTRL(0) -> ");
			print_hex(r);
			print("\n");
			sc1(SYS_close, fd);
		}
	}

	/* bluetooth LPM proc ABI */
	if (file_exists("/proc/bluetooth/sleep/lpm")) {
		show_file("/proc/bluetooth/sleep/lpm");
		write_file("/proc/bluetooth/sleep/proto", "1\n", 2);
		show_file("/proc/bluetooth/sleep/proto");
		show_file("/proc/bluetooth/sleep/hostwake");
		show_file("/proc/bluetooth/sleep/asleep");
		write_file("/proc/bluetooth/sleep/btwake", "1\n", 2);
		sleep_ms(20);
		write_file("/proc/bluetooth/sleep/lpm", "0\n", 2);
		show_file("/proc/bluetooth/sleep/lpm");
	}

	/* vibrator: debugfs enable (milliseconds) and sysfs play */
	if (file_exists("/sys/bus/platform/devices/xtc-vibrator/play")) {
		show_file("/sys/bus/platform/devices/xtc-vibrator/play");
		write_file("/sys/kernel/debug/xtc_vibrator/enable", "50\n", 3);
		sleep_ms(120);
		write_file("/sys/bus/platform/devices/xtc-vibrator/play", "25\n", 3);
		sleep_ms(80);
		show_file("/sys/bus/platform/devices/xtc-vibrator/play");
		if (file_exists("/sys/bus/platform/devices/xtc-vibrator/xtc_vib")) {
			show_file("/sys/bus/platform/devices/xtc-vibrator/xtc_vib");
			write_file("/sys/bus/platform/devices/xtc-vibrator/xtc_vib", "15\n", 3);
			sleep_ms(80);
		}
	}

	/* vibrator input force-feedback ABI: upload/play/erase FF_CONSTANT */
	if (file_exists("/dev/input/event0") &&
	    file_exists("/sys/bus/platform/devices/xtc-vibrator/play")) {
		ret = open_rw("/dev/input/event0", O_RDWR);
		print("QEMU-TEST: open /dev/input/event0 -> ");
		print_hex(ret);
		print("\n");
		if (ret >= 0) {
			int fd = (int)ret;
			unsigned char eff[44];
			unsigned short *u16p = (unsigned short *)eff;
			short *s16p = (short *)eff;
			long r;
			int i;

			for (i = 0; i < 44; i++)
				eff[i] = 0;
			u16p[0] = 0x52;		/* FF_CONSTANT */
			s16p[1] = -1;		/* id = -1 -> allocate */
			u16p[5] = 50;		/* replay.length = 50 ms */
			r = sc3(SYS_ioctl, fd, 0x402c4580, (long)eff);
			print("QEMU-TEST: ioctl EVIOCSFF -> ");
			print_hex(r);
			print(" id=");
			print_hex(s16p[1]);
			print("\n");
			/* struct input_event: 2 longs + u16 type + u16 code + s32 value */
			{
				unsigned char ev[16];
				unsigned short *ev16 = (unsigned short *)ev;

				for (i = 0; i < 16; i++)
					ev[i] = 0;
				ev16[4] = 0x15;	/* EV_FF */
				ev16[5] = (unsigned short)s16p[1];
				*(int *)&ev[8] = 1;	/* play */
				r = sc3(SYS_write, fd, (long)ev, 16);
				print("QEMU-TEST: write EV_FF play -> ");
				print_hex(r);
				print("\n");
				sleep_ms(20);
				*(int *)&ev[8] = 0;	/* stop */
				sc3(SYS_write, fd, (long)ev, 16);
			}
			r = sc3(SYS_ioctl, fd, 0x40044581, (long)s16p[1]);
			print("QEMU-TEST: ioctl EVIOCRMFF -> ");
			print_hex(r);
			print("\n");
			sc1(SYS_close, fd);
		}
	}

	/* NXP PN553/PN544 NFC misc device and vendor ioctl ABI */
	if (file_exists("/dev/pn553")) {
		int nfd = open_rw("/dev/pn553", O_RDWR);
		int state = -1;
		long r;

		print("QEMU-TEST: open /dev/pn553 -> ");
		print_hex(nfd);
		print("\n");
		if (nfd >= 0) {
			r = sc3(SYS_ioctl, nfd, 0x8004e903, (long)&state);
			print("QEMU-TEST: P61_GET_PWR_STATUS -> ");
			print_hex(r);
			print(" state=");
			print_hex(state);
			print("\n");
			r = sc3(SYS_ioctl, nfd, 0x4004e901, 0);
			print("QEMU-TEST: PN544_SET_PWR(0) -> ");
			print_hex(r);
			print("\n");
			r = sc3(SYS_ioctl, nfd, 0x4004e901, 1);
			print("QEMU-TEST: PN544_SET_PWR(1) -> ");
			print_hex(r);
			print("\n");
			sc1(SYS_close, nfd);
		}
	}

	/* sensors_ssc: /dev/sensors slow-timer ioctl and boot_slpi sysfs */
	if (file_exists("/dev/sensors")) {
		unsigned int tick = 0;

		ret = open_rw("/dev/sensors", O_RDWR);
		print("QEMU-TEST: open /dev/sensors -> ");
		print_hex(ret);
		print("\n");
		if (ret >= 0) {
			long r = sc3(SYS_ioctl, (int)ret, 0x80046403,
				     (long)&tick);

			print("QEMU-TEST: ioctl DSPS_READ_SLOW_TIMER -> ");
			print_hex(r);
			print(" tick=");
			print_hex(tick);
			print("\n");
			sc1(SYS_close, (int)ret);
		}
		{
			int bfd = open_rw("/sys/kernel/boot_slpi/boot",
					  O_WRONLY);

			print("QEMU-TEST: open /sys/kernel/boot_slpi/boot -> ");
			print_hex(bfd);
			print("\n");
			if (bfd >= 0) {
				sc3(SYS_write, bfd, (long)"0\n", 2);
				sc1(SYS_close, bfd);
			}
		}
	}

	/* BBD/BCM4775: BBD bridge char devices and /dev/ttyBCM */
	if (file_exists("/dev/bbd_control")) {
		ret = open_rw("/dev/ttyBCM", O_RDONLY);
		print("QEMU-TEST: open /dev/ttyBCM -> ");
		print_hex(ret);
		print("\n");
		if (ret >= 0)
			sc1(SYS_close, (int)ret);
		write_file("/dev/bbd_control", "BBD:DEBUG=0", 11);
		if (file_exists("/dev/bbd_patch")) {
			char bbuf[8];
			int pfd = open_rw("/dev/bbd_patch", O_RDONLY);
			long n;

			print("QEMU-TEST: open /dev/bbd_patch -> ");
			print_hex(pfd);
			print("\n");
			if (pfd >= 0) {
				n = sc3(SYS_read, pfd, (long)bbuf,
					sizeof(bbuf));
				print("QEMU-TEST: read /dev/bbd_patch -> ");
				print_hex(n);
				print("\n");
				sc1(SYS_close, pfd);
			}
		}

		if (file_exists("/dev/bbd_send") &&
		    file_exists("/dev/bbd_sensor")) {
			unsigned char rx[256];
			unsigned char evbuf[16 * 8];
			int sfd = open_rw("/dev/bbd_sensor",
					  O_RDONLY | O_NONBLOCK);
			long n;
			int ok;

			print("QEMU-TEST: open /dev/bbd_sensor -> ");
			print_hex(sfd);
			print("\n");

			write_file("/dev/bbd_send", "ABCD", 4);
			n = sc3(SYS_read, sfd, (long)rx, sizeof(rx));
			ok = (n == 6 && rx[0] == 4 && rx[1] == 0 &&
			      rx[2] == 'A' && rx[3] == 'B' &&
			      rx[4] == 'C' && rx[5] == 'D');
			print("QEMU-TEST: bbd_send frame -> ");
			print(n == 6 && ok ? "PASS" : "FAIL");
			print(" n=");
			print_hex(n);
			print("\n");

			write_file("/dev/MODULE_GPS", "0123456789ABCDEFG", 17);
			n = sc3(SYS_read, sfd, (long)rx, sizeof(rx));
			ok = (n == 22 && rx[0] == 0x14 && rx[1] == 0 &&
			      rx[2] == 0xaa && rx[3] == 1 && rx[4] == 1 &&
			      rx[5] == '0' && rx[21] == 'G');
			print("QEMU-TEST: MODULE_GPS frame -> ");
			print(ok ? "PASS" : "FAIL");
			print(" n=");
			print_hex(n);
			print("\n");

			if (file_exists("/sys/devices/virtual/input/input0/accel/enable")) {
				show_file("/sys/devices/virtual/input/input0/accel/polling_rate");
				write_file("/sys/devices/virtual/input/input0/accel/enable", "1\n", 2);
				n = sc3(SYS_read, sfd, (long)rx, sizeof(rx));
				ok = (n == 33 && rx[0] == 0x1f && rx[1] == 0 &&
				      rx[2] == 0xaa && rx[5] == 0xfe &&
				      rx[7] == 2 && rx[13] == 1 &&
				      rx[17] == 0 && rx[21] == 1 &&
				      rx[25] == 0xe8 && rx[26] == 0x03);
				print("QEMU-TEST: sensor enable frame -> ");
				print(ok ? "PASS" : "FAIL");
				print(" n=");
				print_hex(n);
				print("\n");

				if (file_exists("/sys/class/xtc/accel/accel/enable")) {
					unsigned char sbuf[16];
					int lfd = open_rw("/sys/class/xtc/accel/accel/enable",
							  O_RDONLY);
					long ln = sc3(SYS_read, lfd, (long)sbuf,
						      sizeof(sbuf));

					sc1(SYS_close, lfd);
					ok = (ln == 2 && sbuf[0] == '1' &&
					      sbuf[1] == '\n');
					print("QEMU-TEST: /sys/class/xtc accel link -> ");
					print(ok ? "PASS" : "FAIL");
					print(" n=");
					print_hex(ln);
					print("\n");
				}
			}

			if (file_exists("/sys/bbd/mcu_log_switch")) {
				write_file("/sys/bbd/mcu_log_switch", "1\n", 2);
				show_file("/sys/bbd/mcu_log_switch");
				write_file("/sys/bbd/mcu_sync_time", "1\n", 2);
				n = sc3(SYS_read, sfd, (long)rx, sizeof(rx));
				ok = (n == 37 && rx[0] == 0x23 && rx[1] == 0 &&
				      rx[2] == 0xaa && rx[5] == 0xfe &&
				      rx[13] == 3 && rx[14] == 16);
				print("QEMU-TEST: /sys/bbd mcu_sync_time frame -> ");
				print(ok ? "PASS" : "FAIL");
				print(" n=");
				print_hex(n);
				print("\n");

				show_file("/sys/bbd/mcu_sync_time");
				show_file("/sys/bbd/mcu_eis_ctrl");

				write_file("/sys/bbd/pressure_measurement_flag", "1\n", 2);
				n = sc3(SYS_read, sfd, (long)rx, sizeof(rx));
				ok = (n == 22 && rx[0] == 0x14 && rx[1] == 0 &&
				      rx[2] == 0xaa && rx[5] == 0xfe &&
				      rx[7] == 6 && rx[13] == 1 && rx[14] == 1 &&
				      rx[17] == 1 && rx[20] == 0xee && rx[21] == 0xee);
				print("QEMU-TEST: /sys/bbd pressure frame -> ");
				print(ok ? "PASS" : "FAIL");
				print(" n=");
				print_hex(n);
				print("\n");

				show_file("/sys/bbd/mcuCrashBigData");
				n = sc3(SYS_read, sfd, (long)rx, sizeof(rx));
				ok = (n == 22 && rx[0] == 0x14 && rx[1] == 0 &&
				      rx[2] == 0xaa && rx[5] == 0xfe &&
				      rx[7] == 2 && rx[13] == 9 && rx[14] == 1 &&
				      rx[17] == 1 && rx[20] == 0xee && rx[21] == 0xee);
				print("QEMU-TEST: /sys/bbd mcuCrashBigData frame -> ");
				print(ok ? "PASS" : "FAIL");
				print(" n=");
				print_hex(n);
				print("\n");
			}

			if (file_exists("/dev/input/event0")) {
				int efd = open_rw("/dev/input/event0",
						  O_RDONLY | O_NONBLOCK);

				print("QEMU-TEST: open /dev/input/event0 -> ");
				print_hex(efd);
				print("\n");
				write_file("/sys/kernel/debug/xtc_bbd/rx_inject",
					   (const char *)bbd_rx_test,
					   sizeof(bbd_rx_test));
				n = sc3(SYS_read, efd, (long)evbuf,
					sizeof(evbuf));
				{
					unsigned short *u16p = (unsigned short *)evbuf;
					unsigned int *u32p = (unsigned int *)evbuf;

					ok = (n >= 96 &&
					      u16p[4] == 4 && u16p[5] == 1 &&
					      (int)u32p[3] == 1 &&
					      u16p[12] == 4 && u16p[13] == 0 &&
					      u32p[7] == 0x12345678 &&
					      u16p[20] == 4 && u16p[21] == 3 &&
					      (int)u32p[11] == 0x7f &&
					      u16p[28] == 4 && u16p[29] == 4 &&
					      u32p[15] == 0x22222222 &&
					      u16p[36] == 4 && u16p[37] == 7 &&
					      u32p[19] == 0x11111111 &&
					      u16p[44] == 0 && u16p[45] == 0);
				}
				print("QEMU-TEST: BBD HSI parser -> ");
				print(ok ? "PASS" : "FAIL");
				print(" n=");
				print_hex(n);
				print("\n");
				if (efd >= 0)
					sc1(SYS_close, efd);
			}
			if (sfd >= 0)
				sc1(SYS_close, sfd);
		}
	}

	print("\n=== XTC_CLEAN_QEMU_TEST_DONE ===\n");
	sleep_ms(200);

	/* power off */
	sc4(SYS_reboot, 0xfee1dead, 672274793, 0x4321fedc, 0);
	for (;;)
		;
}
