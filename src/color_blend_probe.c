// color_blend_probe: software transparency / color mixing / stacking probe.
//
// There is no hardware alpha in quill/libqsgepaper: the framebuffer is RGB.
// This probe tests whether *software-composited* translucent colors survive the
// Paper Pro color waveform, and whether repeated partial color updates can be
// stacked predictably.
//
// Usage: color_blend_probe [mode] [patch_full] [delay_ms]
//   mode:       default 4
//   patch_full: default 0
//   delay_ms:   default 550
//
// Layout:
//   Top:    single-pass alpha blend over a gray grid: red/green/blue translucent panels overlap.
//   Middle: same area built by sequential partial updates, stacking one layer at a time.
//   Bottom: additive-looking swatches and repeated same-rect stacking.

#define _POSIX_C_SOURCE 200809L

#include <stdio.h>
#include <stdlib.h>
#include <limits.h>
#include <sys/time.h>

#include "demo_cli.h"
#include "demo_evdev.h"
#include "demo_runtime.h"
#include "demo_surface.h"

struct C { unsigned char r, g, b; };

static struct quill_surface DISPLAY;

static long long now_ms(void) { struct timeval tv; gettimeofday(&tv, NULL); return (long long)tv.tv_sec * 1000 + tv.tv_usec / 1000; }
static unsigned char clamp8(int v) { return v < 0 ? 0 : (v > 255 ? 255 : (unsigned char)v); }

static void put_rgb(int x, int y, struct C c) {
    quill_surface_store_rgb(&DISPLAY, x, y, c.r, c.g, c.b);
}
static struct C get_rgb(int x, int y) {
    struct C color = {255, 255, 255};
    quill_surface_load_rgb(&DISPLAY, x, y,
                           &color.r, &color.g, &color.b);
    return color;
}
static struct C blend(struct C dst, struct C src, int alpha) {
    int inv = 255 - alpha;
    return (struct C){
        clamp8((src.r * alpha + dst.r * inv + 127) / 255),
        clamp8((src.g * alpha + dst.g * inv + 127) / 255),
        clamp8((src.b * alpha + dst.b * inv + 127) / 255),
    };
}
static void fill_rect(int x0, int y0, int w, int h, struct C c) {
    for (int y = y0; y < y0 + h && y < DISPLAY.height; y++)
        for (int x = x0; x < x0 + w && x < DISPLAY.width; x++)
            put_rgb(x, y, c);
}
static void alpha_rect(int x0, int y0, int w, int h, struct C c, int alpha) {
    for (int y = y0; y < y0 + h && y < DISPLAY.height; y++)
        for (int x = x0; x < x0 + w && x < DISPLAY.width; x++)
            put_rgb(x, y, blend(get_rgb(x, y), c, alpha));
}
static void frame_rect(int x, int y, int w, int h, int t, struct C c) {
    fill_rect(x, y, w, t, c); fill_rect(x, y + h - t, w, t, c); fill_rect(x, y, t, h, c); fill_rect(x + w - t, y, t, h, c);
}
static void draw_grid_rect(int x0, int y0, int w, int h) {
    for (int y = y0; y < y0 + h && y < DISPLAY.height; y++)
        for (int x = x0; x < x0 + w && x < DISPLAY.width; x++) {
        int v = 238;
        if (((x - x0) % 120) < 3 || ((y - y0) % 120) < 3) v = 185;
        if (((x - x0) % 30) == 0 || ((y - y0) % 30) == 0) v -= 18;
        put_rgb(x, y, (struct C){clamp8(v), clamp8(v), clamp8(v)});
    }
}
static void swap_rect(const char *tag, int x, int y, int w, int h, int mode, int full) {
    long long t0 = now_ms();
    unsigned long tok = quill_swap_ex(x, y, w, h, mode, full, 1);
    fprintf(stderr, "color_blend_probe: %-14s rect=%d,%d %dx%d mode=%d full=%d token=%lu call_ms=%lld\n", tag, x,y,w,h,mode,full,tok,now_ms()-t0);
    quill_process_events();
}

int main(int argc, char **argv) {
    int mode = argc > 1 ? atoi(argv[1]) : 4;
    int patch_full = argc > 2 ? atoi(argv[2]) : 0;
    int delay_ms = 550;
    if (argc > 3 &&
        quill_demo_parse_delay(argv[3], INT_MAX / 2, &delay_ms) != 0) {
        fprintf(stderr, "color_blend_probe: invalid delay_ms: %s\n", argv[3]);
        return 2;
    }
    struct quill_demo_runtime runtime;
    if (quill_demo_runtime_init(&runtime, "color_blend_probe") != 0) return 1;
    if (quill_demo_surface(&runtime, &DISPLAY) != 0) {
        quill_demo_runtime_close(&runtime);
        return 1;
    }
    int color_result = quill_demo_require_color(&runtime, &DISPLAY);
    if (color_result != 0) {
        quill_demo_runtime_close(&runtime);
        return color_result;
    }
    fprintf(stderr, "color_blend_probe: mode=%d patch_full=%d delay=%d\n",
            mode, patch_full, delay_ms);
    quill_demo_runtime_open_inputs(&runtime, QUILL_INPUT_EXIT_DEVICES);

    struct C white={255,255,255}, black={0,0,0}, red={255,0,0}, green={0,210,0}, blue={0,40,255}, yellow={255,230,0};
    fill_rect(0, 0, DISPLAY.width, DISPLAY.height, white);
    frame_rect(35, 60, DISPLAY.width - 70, DISPLAY.height - 120, 5, black);
    int band_h = (DISPLAY.height - 180) / 3;
    int x0 = 100, ww = DISPLAY.width - 200;
    for (int i = 0; i < 3; i++) { int y = 90 + i * band_h; draw_grid_rect(x0, y, ww, band_h - 35); frame_rect(x0, y, ww, band_h - 35, 3, black); }
    swap_rect("base", 0, 0, DISPLAY.width, DISPLAY.height, 4, 1);
    if (quill_demo_wait(&runtime, delay_ms * 2)) goto done;

    // Top: precomposed in memory, then one dirty-rect update for the whole band.
    int yA = 90, hA = band_h - 35;
    alpha_rect(x0 + 80,  yA + 80, ww/2, hA/2, red,   112);
    alpha_rect(x0 + 230, yA + 150, ww/2, hA/2, green, 112);
    alpha_rect(x0 + 390, yA + 220, ww/2, hA/2, blue,  112);
    frame_rect(x0 + 80, yA + 80, ww/2, hA/2, 4, black);
    swap_rect("preblend-band", x0, yA, ww, hA, mode, patch_full);
    if (quill_demo_wait(&runtime, delay_ms * 2)) goto done;

    // Middle: same alpha rectangles, but each layer is a separate partial update.
    int yB = 90 + band_h, hB = band_h - 35;
    alpha_rect(x0 + 80,  yB + 80, ww/2, hB/2, red,   112);
    frame_rect(x0 + 80, yB + 80, ww/2, hB/2, 4, black);
    swap_rect("stack-red", x0 + 80, yB + 80, ww/2, hB/2, mode, patch_full);
    if (quill_demo_wait(&runtime, delay_ms)) goto done;
    alpha_rect(x0 + 230, yB + 150, ww/2, hB/2, green, 112);
    frame_rect(x0 + 230, yB + 150, ww/2, hB/2, 4, black);
    swap_rect("stack-green", x0 + 230, yB + 150, ww/2, hB/2, mode, patch_full);
    if (quill_demo_wait(&runtime, delay_ms)) goto done;
    alpha_rect(x0 + 390, yB + 220, ww/2, hB/2, blue, 112);
    frame_rect(x0 + 390, yB + 220, ww/2, hB/2, 4, black);
    swap_rect("stack-blue", x0 + 390, yB + 220, ww/2, hB/2, mode, patch_full);
    if (quill_demo_wait(&runtime, delay_ms * 2)) goto done;

    // Bottom: stacking in one fixed region. Left-to-right: 25/50/75% alpha;
    // then one box gets repeated red->blue->yellow alpha layers.
    int yC = 90 + 2 * band_h, hC = band_h - 35;
    int box = ww / 6;
    int alphas[] = {64, 128, 192};
    for (int i = 0; i < 3; i++) {
        int bx = x0 + 70 + i * (box + 45);
        alpha_rect(bx, yC + 95, box, hC - 180, red, alphas[i]);
        frame_rect(bx, yC + 95, box, hC - 180, 4, black);
        swap_rect("alpha-swatch", bx, yC + 95, box, hC - 180, mode, patch_full);
        if (quill_demo_wait(&runtime, delay_ms)) goto done;
    }
    int sx = x0 + ww - box - 120, sy = yC + 95, sh = hC - 180;
    struct C seq[] = {red, blue, yellow, green, red, blue};
    for (int i = 0; i < 6; i++) {
        alpha_rect(sx, sy, box, sh, seq[i], 96);
        frame_rect(sx, sy, box, sh, 4, black);
        swap_rect("samebox-stack", sx, sy, box, sh, mode, patch_full);
        if (quill_demo_wait(&runtime, delay_ms)) goto done;
    }

    fprintf(stderr, "color_blend_probe: done. Top=preblend, middle=sequential stacking, bottom=alpha strengths/same-box stack.\n");
    quill_demo_wait_for_exit(&runtime);
done:
    quill_demo_runtime_close(&runtime);
    return 0;
}
