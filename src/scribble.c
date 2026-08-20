// scribble: C1 milestone demo. Raw pen -> vendor e-ink engine, xochitl stopped.
// Draw with the pen (pressure-width ink), eraser tip erases, stylus writes.
// Exit: hold the pen's side button OR press the power button OR SIGTERM.
//
// This measures the floor: evdev-to-glass with nothing in between.

#define _POSIX_C_SOURCE 200809L

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <stdint.h>
#include <linux/input.h>
#include <sys/time.h>

#include "demo_evdev.h"
#include "demo_runtime.h"
#include "demo_surface.h"
#include "pen_input.h"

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
    int steps = (dx > dy ? dx : dy);
    if (steps < 1) steps = 1;
    for (int i = 0; i <= steps; i++)
        stamp(x0 + (x1 - x0) * i / steps, y0 + (y1 - y0) * i / steps, r, black);
}

int main(void) {
    struct quill_demo_runtime runtime;
    if (quill_demo_runtime_init(&runtime, "scribble") != 0) return 1;

    if (quill_demo_surface(&runtime, &DISPLAY) != 0) {
        quill_demo_runtime_close(&runtime);
        return 1;
    }

    quill_demo_runtime_open_inputs(&runtime, QUILL_INPUT_PEN | QUILL_INPUT_EXIT_DEVICES);
    int pen_fd = quill_demo_input_fd(&runtime, QUILL_INPUT_ROLE_PEN);
    if (pen_fd < 0) {
        fprintf(stderr, "scribble: no pen!\n");
        quill_demo_runtime_close(&runtime);
        return 1;
    }
    if (quill_configure_pen(pen_fd, &DISPLAY, "scribble", &PEN_TRANSFORM) != 0) {
        quill_demo_runtime_close(&runtime);
        return 1;
    }

    // White page, full flashing refresh once.
    memset(DISPLAY.pixels, 0xff, DISPLAY.size);
    quill_swap(0, 0, DISPLAY.width, DISPLAY.height,
               /*Quality3*/ 3, /*full*/ 1);

    int rx = 0, ry = 0, pressure = 0, touching = 0, eraser = 0, side_btn = 0;
    int lx = -1, ly = -1;
    int have = 0;
    // dirty rect
    int dx0 = 1 << 30, dy0 = 1 << 30, dx1 = -1, dy1 = -1;
    struct timeval last_flush = {0, 0};

    while (!quill_demo_quit_requested(&runtime)) {
        if (quill_demo_wait(&runtime, 5)) break;
        struct input_event evs[64];

        ssize_t n = read(pen_fd, evs, sizeof evs);
        int frames = (n > 0) ? (int)(n / sizeof(struct input_event)) : 0;
        for (int i = 0; i < frames; i++) {
            struct input_event *e = &evs[i];
            if (e->type == EV_ABS && e->code == ABS_X) { rx = e->value; have = 1; }
            else if (e->type == EV_ABS && e->code == ABS_Y) { ry = e->value; have = 1; }
            else if (e->type == EV_ABS && e->code == ABS_PRESSURE) { pressure = e->value; have = 1; }
            else if (e->type == EV_KEY && e->code == BTN_TOOL_RUBBER) eraser = e->value;
            else if (e->type == EV_KEY && e->code == BTN_STYLUS) side_btn = e->value;
            else if (e->type == EV_KEY && e->code == BTN_TOUCH) { touching = e->value; have = 1; }
            else if (e->type == EV_SYN && have) {
                have = 0;
                int x, y;
                quill_map_pen(&PEN_TRANSFORM, rx, ry, &x, &y);
                if (touching && pressure > 40) {
                    int r = eraser ? 22 : 2 + pressure * 3 / 4096;
                    if (lx >= 0) line(lx, ly, x, y, r, !eraser);
                    else stamp(x, y, r, !eraser);
                    int m = r + 2;
                    if (x - m < dx0) dx0 = x - m;
                    if (y - m < dy0) dy0 = y - m;
                    if (x + m > dx1) dx1 = x + m;
                    if (y + m > dy1) dy1 = y + m;
                    if (lx >= 0) {
                        if (lx - m < dx0) dx0 = lx - m;
                        if (ly - m < dy0) dy0 = ly - m;
                        if (lx + m > dx1) dx1 = lx + m;
                        if (ly + m > dy1) dy1 = ly + m;
                    }
                    lx = x; ly = y;
                } else {
                    lx = ly = -1;
                }
                if (side_btn && !touching)
                    quill_demo_request_quit(&runtime); // side button in hover = quit
            }
        }

        // Flush dirty ink immediately — this is the latency experiment:
        // no coalescing beyond one poll cycle (~5ms).
        if (dx1 >= 0) {
            struct timeval now;
            gettimeofday(&now, NULL);
            long ms = (now.tv_sec - last_flush.tv_sec) * 1000 + (now.tv_usec - last_flush.tv_usec) / 1000;
            if (ms >= 8) {
                if (dx0 < 0) dx0 = 0;
                if (dy0 < 0) dy0 = 0;
                if (dx1 >= DISPLAY.width) dx1 = DISPLAY.width - 1;
                if (dy1 >= DISPLAY.height) dy1 = DISPLAY.height - 1;
                quill_swap(dx0, dy0, dx1 - dx0 + 1, dy1 - dy0 + 1, /*fastest*/ 0, 0);
                dx0 = dy0 = 1 << 30;
                dx1 = dy1 = -1;
                last_flush = now;
            }
        }
    }

    quill_demo_runtime_close(&runtime);
    fprintf(stderr, "scribble: bye\n");
    return 0;
}
