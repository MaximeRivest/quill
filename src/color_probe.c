// color_probe: experimental Paper Pro color-path probe for quill takeover.
//
// Usage: color_probe [mode] [full_refresh] [content_type]
//   mode:         EP screen mode number; try 4 first, then 3/5/1/0
//   full_refresh: 1 = CompleteRefresh, 0 = NoRefresh
//   content_type: 1 = EPContentType::Color, 0 = Mono
//
// Draws saturated RGB/CMY/YK bars plus gradients into quill's RGB-ish aux
// framebuffer, then calls quill_swap_ex(..., content_type). Exit with power
// button, five-finger tap, SIGTERM, or Ctrl-C when run under a shell.

#define _POSIX_C_SOURCE 200809L

#include <stdio.h>
#include <stdlib.h>

#include "demo_evdev.h"
#include "demo_runtime.h"
#include "demo_surface.h"

static struct quill_surface DISPLAY;

static unsigned char clamp8(int v) { return v < 0 ? 0 : (v > 255 ? 255 : (unsigned char)v); }

static void put_rgb(int x, int y, unsigned char r, unsigned char g, unsigned char b) {
    quill_surface_store_rgb(&DISPLAY, x, y, r, g, b);
}

static void fill_rect_rgb(int x0, int y0, int w, int h, unsigned char r, unsigned char g, unsigned char b) {
    for (int y = y0; y < y0 + h && y < DISPLAY.height; y++)
        for (int x = x0; x < x0 + w && x < DISPLAY.width; x++)
            put_rgb(x, y, r, g, b);
}

static void draw_pattern(void) {
    // White background.
    fill_rect_rgb(0, 0, DISPLAY.width, DISPLAY.height, 255, 255, 255);

    // Top: saturated color bars with black/white references.
    struct C { unsigned char r, g, b; } bars[] = {
        {255,255,255}, {0,0,0}, {255,0,0}, {0,255,0}, {0,0,255},
        {255,255,0}, {255,0,255}, {0,255,255}, {128,128,128}
    };
    int nb = (int)(sizeof bars / sizeof bars[0]);
    int bar_h = DISPLAY.height * 38 / 100;
    int bw = DISPLAY.width / nb;
    for (int i = 0; i < nb; i++) {
        int x0 = i * bw;
        int x1 = (i == nb - 1) ? DISPLAY.width : (i + 1) * bw;
        fill_rect_rgb(x0, 0, x1 - x0, bar_h, bars[i].r, bars[i].g, bars[i].b);
    }

    // Middle: RGB ramps. If true color works, these should differ strongly;
    // if mono conversion dominates, they collapse by luminance.
    int y0 = bar_h + 40;
    int ramp_h = DISPLAY.height * 15 / 100;
    for (int y = 0; y < ramp_h; y++) {
        for (int x = 0; x < DISPLAY.width; x++) {
            int v = x * 255 / (DISPLAY.width - 1);
            if (y < ramp_h / 3) put_rgb(x, y0 + y, clamp8(v), 0, 0);
            else if (y < 2 * ramp_h / 3) put_rgb(x, y0 + y, 0, clamp8(v), 0);
            else put_rgb(x, y0 + y, 0, 0, clamp8(v));
        }
    }

    // Lower: hue-ish 2D field. Useful for spotting channel swaps and whether
    // libqsgepaper consumes RGB at all.
    int gy0 = y0 + ramp_h + 50;
    int gh = DISPLAY.height - gy0 - 80;
    if (gh < 1) gh = 1;
    for (int y = 0; y < gh; y++) {
        for (int x = 0; x < DISPLAY.width; x++) {
            int r = x * 255 / (DISPLAY.width - 1);
            int g = y * 255 / (gh - 1 > 0 ? gh - 1 : 1);
            int b = 255 - ((x + y) * 255 / (DISPLAY.width + gh - 2));
            put_rgb(x, gy0 + y, clamp8(r), clamp8(g), clamp8(b));
        }
    }

    // Thin black frame + separators, so a mono result remains interpretable.
    for (int t = 0; t < 4; t++) {
        fill_rect_rgb(0, t, DISPLAY.width, 1, 0, 0, 0);
        fill_rect_rgb(0, DISPLAY.height - 1 - t, DISPLAY.width, 1, 0, 0, 0);
        fill_rect_rgb(t, 0, 1, DISPLAY.height, 0, 0, 0);
        fill_rect_rgb(DISPLAY.width - 1 - t, 0, 1, DISPLAY.height, 0, 0, 0);
    }
    fill_rect_rgb(0, bar_h, DISPLAY.width, 4, 0, 0, 0);
    fill_rect_rgb(0, y0 + ramp_h, DISPLAY.width, 4, 0, 0, 0);
}

int main(int argc, char **argv) {
    struct quill_demo_runtime runtime;
    if (quill_demo_runtime_init(&runtime, "color_probe") != 0) return 1;
    int mode = argc > 1 ? atoi(argv[1]) : 4;
    int full = argc > 2 ? atoi(argv[2]) : 1;
    int content = argc > 3 ? atoi(argv[3]) : 1;

    if (quill_demo_surface(&runtime, &DISPLAY) != 0) {
        quill_demo_runtime_close(&runtime);
        return 1;
    }
    int color_result = quill_demo_require_color(&runtime, &DISPLAY);
    if (color_result != 0) {
        quill_demo_runtime_close(&runtime);
        return color_result;
    }
    fprintf(stderr, "color_probe: mode=%d full=%d content=%s\n",
            mode, full, content ? "Color" : "Mono");

    draw_pattern();
    unsigned long token = quill_swap_ex(0, 0, DISPLAY.width, DISPLAY.height,
                                        mode, full, content);
    fprintf(stderr, "color_probe: swap token=%lu; exit with power or five-finger tap\n", token);

    quill_demo_runtime_open_inputs(&runtime, QUILL_INPUT_EXIT_DEVICES);
    quill_demo_wait_for_exit(&runtime);
    quill_demo_runtime_close(&runtime);
    fprintf(stderr, "color_probe: bye\n");
    return 0;
}
