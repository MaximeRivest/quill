// color_partial_probe: answer whether small Paper Pro color regions can be
// updated in-place without repainting the whole screen.
//
// Usage: color_partial_probe [mode] [patch_full] [delay_ms]
//   mode:       color update mode; default 4 (3/4/5 are the useful color modes)
//   patch_full: 0 default; set 1 to force CompleteRefresh for each small patch
//   delay_ms:   delay between patches so the sequence is visible; default 450
//
// What to watch:
//   1. A pastel/grid background is painted full-screen once.
//   2. Small color patches appear one by one using ONLY their dirty rectangle.
//   3. Some patches are erased back to the background using ONLY dirty rects.
// If only the rectangles visibly update and erased cells don't leave awful
// stains, small partial color UI is viable.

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

static long long now_ms(void) {
    struct timeval tv; gettimeofday(&tv, NULL);
    return (long long)tv.tv_sec * 1000 + tv.tv_usec / 1000;
}
static unsigned char clamp8(int v) { return v < 0 ? 0 : (v > 255 ? 255 : (unsigned char)v); }

static void put_rgb(int x, int y, unsigned char r, unsigned char g, unsigned char b) {
    quill_surface_store_rgb(&DISPLAY, x, y, r, g, b);
}

static struct C bg_at(int x, int y) {
    // Low-saturation paper-like gradient plus grid. This makes erase-back
    // ghosts easy to see without using brutal full-screen color bars.
    int r = 238 + x * 12 / (DISPLAY.width > 1 ? DISPLAY.width - 1 : 1) -
            y * 5 / (DISPLAY.height > 1 ? DISPLAY.height - 1 : 1);
    int g = 240 + y * 10 /
            (DISPLAY.height > 1 ? DISPLAY.height - 1 : 1);
    int dimensions = DISPLAY.width + DISPLAY.height;
    int b = 232 + (x + y) * 8 / (dimensions > 2 ? dimensions - 2 : 1);
    if ((x % 180) < 3 || (y % 180) < 3) r = g = b = 205;
    if ((x % 45) == 0 || (y % 45) == 0) { r -= 14; g -= 14; b -= 14; }
    return (struct C){clamp8(r), clamp8(g), clamp8(b)};
}

static void fill_bg_rect(int x0, int y0, int w, int h) {
    for (int y = y0; y < y0 + h && y < DISPLAY.height; y++)
        for (int x = x0; x < x0 + w && x < DISPLAY.width; x++) {
            struct C c = bg_at(x, y);
            put_rgb(x, y, c.r, c.g, c.b);
        }
}
static void fill_rect(int x0, int y0, int w, int h, struct C c) {
    for (int y = y0; y < y0 + h && y < DISPLAY.height; y++)
        for (int x = x0; x < x0 + w && x < DISPLAY.width; x++)
            put_rgb(x, y, c.r, c.g, c.b);
}
static void frame_rect(int x, int y, int w, int h, int t, struct C c) {
    fill_rect(x, y, w, t, c); fill_rect(x, y + h - t, w, t, c);
    fill_rect(x, y, t, h, c); fill_rect(x + w - t, y, t, h, c);
}

static void swap_rect(const char *tag, int x, int y, int w, int h, int mode, int full, int content) {
    long long t0 = now_ms();
    unsigned long tok = quill_swap_ex(x, y, w, h, mode, full, content);
    long long dt = now_ms() - t0;
    fprintf(stderr, "color_partial_probe: %-12s rect=%d,%d %dx%d mode=%d full=%d content=%s token=%lu call_ms=%lld\n",
            tag, x, y, w, h, mode, full, content ? "Color" : "Mono", tok, dt);
    quill_process_events();
}

int main(int argc, char **argv) {
    int mode = argc > 1 ? atoi(argv[1]) : 4;
    int patch_full = argc > 2 ? atoi(argv[2]) : 0;
    int delay_ms = 450;
    if (argc > 3 &&
        quill_demo_parse_delay(argv[3], INT_MAX / 2, &delay_ms) != 0) {
        fprintf(stderr, "color_partial_probe: invalid delay_ms: %s\n", argv[3]);
        return 2;
    }
    struct quill_demo_runtime runtime;
    if (quill_demo_runtime_init(&runtime, "color_partial_probe") != 0) return 1;
    if (quill_demo_surface(&runtime, &DISPLAY) != 0) {
        quill_demo_runtime_close(&runtime);
        return 1;
    }
    int color_result = quill_demo_require_color(&runtime, &DISPLAY);
    if (color_result != 0) {
        quill_demo_runtime_close(&runtime);
        return color_result;
    }
    fprintf(stderr,
            "color_partial_probe: patch_mode=%d patch_full=%d delay=%dms\n",
            mode, patch_full, delay_ms);
    quill_demo_runtime_open_inputs(&runtime, QUILL_INPUT_EXIT_DEVICES);

    fill_bg_rect(0, 0, DISPLAY.width, DISPLAY.height);
    // Three horizontal experiment bands.
    struct C black = {0,0,0};
    frame_rect(40, 80, DISPLAY.width - 80, DISPLAY.height - 160, 5, black);
    for (int y = DISPLAY.height / 3; y < DISPLAY.height;
         y += DISPLAY.height / 3)
        fill_rect(40, y, DISPLAY.width - 80, 5, black);
    swap_rect("base-full", 0, 0, DISPLAY.width, DISPLAY.height, 4, 1, 1);
    if (quill_demo_wait(&runtime, delay_ms * 2)) goto done;

    struct C cols[] = {{255,0,0},{0,180,0},{0,0,255},{255,220,0},{255,0,220},{0,210,230},{0,0,0},{255,255,255}};
    int n = (int)(sizeof cols / sizeof cols[0]);
    int margin = 90;
    int cell = (DISPLAY.width - 2 * margin) / n;
    int sw = cell - 24;
    if (sw > 180) sw = 180;
    int sh = DISPLAY.height / 8;

    // Band 1: clean small color additions.
    int y1 = 145;
    for (int i = 0; i < n; i++) {
        int x = margin + i * cell + 12;
        fill_rect(x, y1, sw, sh, cols[i]);
        frame_rect(x, y1, sw, sh, 3, black);
        swap_rect("add", x, y1, sw, sh, mode, patch_full, 1);
        if (quill_demo_wait(&runtime, delay_ms)) goto done;
    }

    // Band 2: color additions on a non-white/grid background, then erase every
    // other patch back to exact background. Final ghosts are the important data.
    int y2 = DISPLAY.height / 3 + 120;
    for (int i = 0; i < n; i++) {
        int x = margin + i * cell + 12;
        fill_rect(x, y2, sw, sh, cols[(i + 2) % n]);
        frame_rect(x, y2, sw, sh, 3, black);
        swap_rect("overwrite", x, y2, sw, sh, mode, patch_full, 1);
        if (quill_demo_wait(&runtime, delay_ms / 2)) goto done;
    }
    for (int i = 0; i < n; i += 2) {
        int x = margin + i * cell + 12;
        fill_bg_rect(x, y2, sw, sh);
        frame_rect(x, y2, sw, sh, 3, black);
        swap_rect("erase-bg", x, y2, sw, sh, mode, patch_full, 1);
        if (quill_demo_wait(&runtime, delay_ms)) goto done;
    }

    // Band 3: repeated same-rectangle color churn, then erase to background.
    // If partial color accumulates ugly ghosts, this cell will reveal it.
    int x3 = DISPLAY.width / 2 - sw;
    int y3 = 2 * DISPLAY.height / 3 + 130;
    int w3 = sw * 2;
    int h3 = sh + 70;
    for (int round = 0; round < 3; round++) {
        for (int i = 0; i < 6; i++) {
            fill_rect(x3, y3, w3, h3, cols[i]);
            frame_rect(x3, y3, w3, h3, 4, black);
            swap_rect("churn", x3, y3, w3, h3, mode, patch_full, 1);
            if (quill_demo_wait(&runtime, delay_ms)) goto done;
        }
    }
    fill_bg_rect(x3, y3, w3, h3);
    frame_rect(x3, y3, w3, h3, 4, black);
    swap_rect("churn-erase", x3, y3, w3, h3, mode, patch_full, 1);

    fprintf(stderr, "color_partial_probe: done; inspect patches/erased cells for local ghosting. Exit with power or five-finger tap.\n");
    quill_demo_wait_for_exit(&runtime);
done:
    quill_demo_runtime_close(&runtime);
    return 0;
}
