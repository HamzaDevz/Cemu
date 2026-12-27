// SPDX-License-Identifier: GPL-2.0-or-later

// ds4uhid: a DualShock 4 on USB through /dev/uhid, which hid-playstation drives as a real one, motion sensors included
// (vpad.c only has the buttons). Reads commands on stdin until EOF:
//   tap <button> [ms] | key <button> <0|1>       cross circle square triangle l1 r1 l2 r2 share options l3 r3 ps
//                                                 up down left right
//   stick <lx|ly|rx|ry> <0..255>                 centred on 128
//   shake <ms> [hz] [cm]                         shaken by hand, 5 Hz over 4 cm by default
//   sleep <ms>
#include <fcntl.h>
#include <linux/uhid.h>
#include <math.h>
#include <poll.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

static const unsigned char rd[] = {
	0x05, 0x01, 0x09, 0x05, 0xA1, 0x01,
	0x85, 0x01, 0x06, 0x00, 0xFF, 0x09, 0x20, 0x15, 0x00, 0x26, 0xFF, 0x00, 0x75, 0x08, 0x95, 0x3F, 0x81, 0x02,
	0x85, 0x05, 0x09, 0x21, 0x95, 0x1F, 0x91, 0x02,
	0x85, 0x02, 0x09, 0x24, 0x95, 0x24, 0xB1, 0x02,
	0x85, 0x12, 0x09, 0x25, 0x95, 0x0F, 0xB1, 0x02,
	0x85, 0xA3, 0x09, 0x26, 0x95, 0x30, 0xB1, 0x02,
	0xC0};

static const struct
{
	const char* name;
	int byte, mask;
} buttons[] = {{"square", 5, 0x10}, {"cross", 5, 0x20}, {"circle", 5, 0x40}, {"triangle", 5, 0x80}, {"l1", 6, 0x01},
			   {"r1", 6, 0x02}, {"l2", 6, 0x04}, {"r2", 6, 0x08}, {"share", 6, 0x10}, {"options", 6, 0x20}, {"l3", 6, 0x40},
			   {"r3", 6, 0x80}, {"ps", 7, 0x01}};
static const char* const hats[] = {"up", "", "right", "", "down", "", "left"};
static const char* const sticks[] = {"", "lx", "ly", "rx", "ry"};

static volatile unsigned char state[8] = {0, 0x80, 0x80, 0x80, 0x80, 0x08, 0, 0};
static volatile double shakeUntil, shakeHz = 5, shakeCm = 4;

static double now(void)
{
	struct timespec t;
	clock_gettime(CLOCK_MONOTONIC, &t);
	return t.tv_sec + t.tv_nsec / 1e9;
}

static void le16(unsigned char* p, int v)
{
	p[0] = v & 0xff;
	p[1] = (v >> 8) & 0xff;
}

static void press(const char* name, int down)
{
	for (size_t i = 0; i < sizeof(buttons) / sizeof(buttons[0]); i++)
		if (!strcmp(buttons[i].name, name))
			state[buttons[i].byte] = (state[buttons[i].byte] & ~buttons[i].mask) | (down ? buttons[i].mask : 0);
	for (int i = 0; i < 7; i++)
		if (*name && !strcmp(hats[i], name))
			state[5] = (state[5] & 0xf0) | (down ? i : 8);
}

static void* commands(void* unused)
{
	char line[128], name[32];
	while (fgets(line, sizeof(line), stdin))
	{
		int value = 0, ms = 100;
		double hz = 5, cm = 4;
		if (sscanf(line, "tap %31s %d", name, &ms) >= 1)
		{
			press(name, 1);
			usleep(ms * 1000);
			press(name, 0);
		}
		else if (sscanf(line, "key %31s %d", name, &value) == 2)
			press(name, value);
		else if (sscanf(line, "stick %31s %d", name, &value) == 2)
		{
			for (int i = 1; i < 5; i++)
				if (!strcmp(sticks[i], name))
					state[i] = value;
		}
		else if (sscanf(line, "shake %d %lf %lf", &ms, &hz, &cm) >= 1)
		{
			shakeHz = hz;
			shakeCm = cm;
			shakeUntil = now() + ms / 1e3;
			usleep(ms * 1000);
		}
		else if (sscanf(line, "sleep %d", &ms) == 1)
			usleep(ms * 1000);
	}
	exit(0);
}

static void reply(int fd, struct uhid_event* in)
{
	struct uhid_event out = {0};
	out.type = UHID_GET_REPORT_REPLY;
	out.u.get_report_reply.id = in->u.get_report.id;
	unsigned char* d = out.u.get_report_reply.data;
	int n = 0;
	switch (in->u.get_report.rnum)
	{
	case 0x12: // address
		n = 16;
		d[1] = 0x25; d[2] = 0x4d; d[3] = 0x3c; d[4] = 0x2b; d[5] = 0x1a; d[6] = 0xfe;
		break;
	case 0xa3: // firmware
		n = 49;
		break;
	case 0x02: // calibration of the motion sensors
		n = 37;
		for (int i = 0; i < 3; ++i) { le16(d + 7 + 4 * i, 8000); le16(d + 9 + 4 * i, -8000); }
		le16(d + 19, 540); le16(d + 21, 540);
		for (int i = 0; i < 3; ++i) { le16(d + 23 + 4 * i, 8192); le16(d + 25 + 4 * i, -8192); }
		break;
	default:
		out.u.get_report_reply.err = 5;
	}
	d[0] = in->u.get_report.rnum;
	out.u.get_report_reply.size = n;
	write(fd, &out, sizeof(out));
}

int main(void)
{
	int fd = open("/dev/uhid", O_RDWR | O_CLOEXEC);
	if (fd < 0)
	{
		perror("/dev/uhid");
		return 1;
	}
	struct uhid_event c = {0};
	c.type = UHID_CREATE2;
	strcpy((char*)c.u.create2.name, "Wireless Controller");
	strcpy((char*)c.u.create2.phys, "ds4uhid/0");
	c.u.create2.rd_size = sizeof(rd);
	c.u.create2.bus = BUS_USB;
	c.u.create2.vendor = 0x054c;
	c.u.create2.product = 0x09cc;
	c.u.create2.version = 0x0100;
	memcpy(c.u.create2.rd_data, rd, sizeof(rd));
	if (write(fd, &c, sizeof(c)) < 0)
	{
		perror("UHID_CREATE2");
		return 1;
	}
	pthread_t thread;
	pthread_create(&thread, NULL, commands, NULL);

	double next = now();
	unsigned char counter = 0;
	while (1)
	{
		struct pollfd p = {fd, POLLIN, 0};
		struct uhid_event e;
		if (poll(&p, 1, 1) > 0 && read(fd, &e, sizeof(e)) > 0)
		{
			if (e.type == UHID_GET_REPORT)
				reply(fd, &e);
			else if (e.type == UHID_SET_REPORT)
			{
				struct uhid_event r = {0};
				r.type = UHID_SET_REPORT_REPLY;
				r.u.set_report_reply.id = e.u.set_report.id;
				write(fd, &r, sizeof(r));
			}
		}
		const double t = now();
		if (t < next)
			continue;
		next += 0.004;
		struct uhid_event in = {0};
		in.type = UHID_INPUT2;
		in.u.input2.size = 64;
		unsigned char* r = in.u.input2.data;
		r[0] = 0x01;
		for (int i = 1; i < 8; i++)
			r[i] = state[i];
		r[7] |= (counter++ & 0x3f) << 2;
		r[8] = r[6] & 0x04 ? 0xff : 0;
		r[9] = r[6] & 0x08 ? 0xff : 0;
		const double w = 2 * M_PI * shakeHz;
		double g = t < shakeUntil ? w * w * shakeCm / 100 / 9.81 * sin(w * t) : 0;
		g = g > 3.99 ? 3.99 : g < -3.99 ? -3.99 : g;
		le16(r + 10, (int)(t * 1e6 * 3 / 16)); // sensor clock, 5.33 us
		le16(r + 19, (int)(g * 8192));
		le16(r + 21, 8192); // lying flat
		r[30] = 0x1b;		// cable plugged, battery
		r[33] = 1;
		r[35] = 0x80;
		r[39] = 0x80; // no finger on the touchpad
		write(fd, &in, sizeof(in));
	}
}
