// drawlab: no-AI drawing experiment app for quill takeover.
// Blank paper + live pen ink + solid footstep sprites + delayed segment erase.
// Exit: power button, 5-finger tap, or SIGTERM.

#define _POSIX_C_SOURCE 200809L

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <stdint.h>
#include <linux/input.h>
#include <sys/time.h>

#include "../src/demo_evdev.h"
#include "../src/demo_runtime.h"
#include "../src/demo_surface.h"
#include "../src/pen_input.h"

#define TRAIL 11

struct pt { int x, y, r, valid; };

static struct quill_surface DISPLAY;
static struct quill_pen_transform PEN_TRANSFORM;

static void put_px(int x, int y, int black) {
    quill_surface_store_gray(&DISPLAY, x, y, black ? 0x00 : 0xff);
}

static void stamp(int cx, int cy, int r, int black) {
    for (int dy = -r; dy <= r; dy++)
        for (int dx = -r; dx <= r; dx++)
            if (dx * dx + dy * dy <= r * r)
                put_px(cx + dx, cy + dy, black);
}

static void line(int x0, int y0, int x1, int y1, int r, int black) {
    int dx = abs(x1 - x0), dy = abs(y1 - y0);
    int steps = dx > dy ? dx : dy;
    if (steps < 1) steps = 1;
    for (int i = 0; i <= steps; i++)
        stamp(x0 + (x1 - x0) * i / steps, y0 + (y1 - y0) * i / steps, r, black);
}

static void ellipse(int cx, int cy, int rx, int ry, int black) {
    for (int y = -ry; y <= ry; y++)
        for (int x = -rx; x <= rx; x++)
            if (x*x*ry*ry + y*y*rx*rx <= rx*rx*ry*ry)
                put_px(cx + x, cy + y, black);
}

static void foot(int x, int y, int i) {
    int side = (i & 1) ? 1 : -1;
    int tilt = side * 5;
    ellipse(x, y, 8, 12, 1);
    ellipse(x + side * 8, y - 15, 5, 7, 1);
    ellipse(x + side * 2 + tilt, y - 25, 3, 4, 1);
    ellipse(x + side * 9 + tilt, y - 27, 3, 4, 1);
    ellipse(x + side * 15 + tilt, y - 23, 2, 3, 1);
}

static void dirty_add(int *x0, int *y0, int *x1, int *y1, int x, int y, int m) {
    if (x - m < *x0) *x0 = x - m;
    if (y - m < *y0) *y0 = y - m;
    if (x + m > *x1) *x1 = x + m;
    if (y + m > *y1) *y1 = y + m;
}

int main(void) {
    struct quill_demo_runtime runtime;
    if (quill_demo_runtime_init(&runtime, "drawlab") != 0) return 1;
    if (quill_demo_surface(&runtime, &DISPLAY) != 0) {
        quill_demo_runtime_close(&runtime);
        return 1;
    }
    quill_demo_runtime_open_inputs(&runtime, QUILL_INPUT_PEN | QUILL_INPUT_EXIT_DEVICES);
    int pen_fd = quill_demo_input_fd(&runtime, QUILL_INPUT_ROLE_PEN);
    if (pen_fd < 0) {
        quill_demo_runtime_close(&runtime);
        return 1;
    }
    if (quill_configure_pen(pen_fd, &DISPLAY, "drawlab", &PEN_TRANSFORM) != 0) {
        quill_demo_runtime_close(&runtime);
        return 1;
    }

    memset(DISPLAY.pixels, 0xff, DISPLAY.size);
    quill_swap(0, 0, DISPLAY.width, DISPLAY.height, 3, 1);

    int rx=0, ry=0, pressure=0, touching=0, eraser=0, have=0, lx=-1, ly=-1;
    int last_fx=-9999, last_fy=-9999, fi=0;
    struct pt q[TRAIL]; memset(q, 0, sizeof q); int qn = 0, qi = 0;
    int dx0=1<<30, dy0=1<<30, dx1=-1, dy1=-1;
    struct timeval last_flush = {0,0};

    while (!quill_demo_quit_requested(&runtime)) {
        if (quill_demo_wait(&runtime, 4)) break;
        struct input_event evs[96];
        ssize_t n = read(pen_fd, evs, sizeof evs);
        for (int i = 0; i < (int)((n > 0 ? n : 0) / sizeof(struct input_event)); i++) {
            struct input_event *e = &evs[i];
            if (e->type == EV_ABS && e->code == ABS_X) { rx = e->value; have = 1; }
            else if (e->type == EV_ABS && e->code == ABS_Y) { ry = e->value; have = 1; }
            else if (e->type == EV_ABS && e->code == ABS_PRESSURE) { pressure = e->value; have = 1; }
            else if (e->type == EV_KEY && e->code == BTN_TOOL_RUBBER) eraser = e->value;
            else if (e->type == EV_KEY && e->code == BTN_TOUCH) { touching = e->value; have = 1; }
            else if (e->type == EV_SYN && e->code == SYN_REPORT && have) {
                have = 0;
                int x, y;
                quill_map_pen(&PEN_TRANSFORM, rx, ry, &x, &y);
                if (touching && pressure > 40) {
                    int r = eraser ? 22 : 2 + pressure * 3 / 4096;
                    if (lx >= 0) line(lx, ly, x, y, r, !eraser); else stamp(x, y, r, !eraser);
                    dirty_add(&dx0,&dy0,&dx1,&dy1,x,y,r+36); if (lx >= 0) dirty_add(&dx0,&dy0,&dx1,&dy1,lx,ly,r+36);
                    if (!eraser) {
                        int fdx = x - last_fx, fdy = y - last_fy;
                        if (fdx*fdx + fdy*fdy > 120*120) { foot(x+52, y-38, fi++); last_fx=x; last_fy=y; dirty_add(&dx0,&dy0,&dx1,&dy1,x+52,y-38,42); }
                        struct pt cur = {x,y,r+13,1};
                        if (qn >= TRAIL) {
                            struct pt old = q[qi];
                            struct pt old2 = q[(qi + 1) % TRAIL];
                            if (old.valid) {
                                if (old2.valid) line(old.x, old.y, old2.x, old2.y, old.r, 0); else stamp(old.x, old.y, old.r, 0);
                                dirty_add(&dx0,&dy0,&dx1,&dy1,old.x,old.y,old.r+3);
                                if (old2.valid) dirty_add(&dx0,&dy0,&dx1,&dy1,old2.x,old2.y,old.r+3);
                            }
                        } else qn++;
                        q[qi] = cur; qi = (qi + 1) % TRAIL;
                    }
                    lx=x; ly=y;
                } else {
                    lx=ly=-1; qn=qi=0; memset(q,0,sizeof q); last_fx=last_fy=-9999;
                }
            }
        }
        if (dx1 >= 0) {
            struct timeval now; gettimeofday(&now, NULL);
            long ms = (now.tv_sec-last_flush.tv_sec)*1000 + (now.tv_usec-last_flush.tv_usec)/1000;
            if (ms >= 8) {
                if (dx0 < 0) dx0=0;
                if (dy0 < 0) dy0=0;
                if (dx1 >= DISPLAY.width) dx1=DISPLAY.width-1;
                if (dy1 >= DISPLAY.height) dy1=DISPLAY.height-1;
                quill_swap(dx0, dy0, dx1-dx0+1, dy1-dy0+1, 0, 0);
                dx0=dy0=1<<30; dx1=dy1=-1; last_flush=now;
            }
        }
    }
    quill_demo_runtime_close(&runtime);
    return 0;
}
