// color_mode_compare: side-by-side Paper Pro color waveform comparison.
//
// Draws the same color test pattern in vertical panels, then refreshes each
// panel with a different EPScreenMode through EPContentType::Color. This makes
// mode differences visible on one page instead of relying on memory.
//
// Usage: color_mode_compare [full_refresh] [content_type]
//   full_refresh: 1 default
//   content_type: 1=Color default, 0=Mono control

#define _POSIX_C_SOURCE 200809L

#include <stdio.h>
#include <stdlib.h>
#include <sys/time.h>

#include "demo_evdev.h"
#include "demo_runtime.h"
#include "demo_surface.h"

static struct quill_surface DISPLAY;

static long long now_ms(void) {
    struct timeval tv; gettimeofday(&tv, NULL);
    return (long long)tv.tv_sec * 1000 + tv.tv_usec / 1000;
}
static unsigned char clamp8(int v) { return v < 0 ? 0 : (v > 255 ? 255 : (unsigned char)v); }
static void put_rgb(int x, int y, unsigned char r, unsigned char g, unsigned char b) {
    quill_surface_store_rgb(&DISPLAY, x, y, r, g, b);
}
static void fill_rect(int x0, int y0, int w, int h, unsigned char r, unsigned char g, unsigned char b) {
    for (int y = y0; y < y0 + h && y < DISPLAY.height; y++)
        for (int x = x0; x < x0 + w && x < DISPLAY.width; x++)
            put_rgb(x, y, r, g, b);
}

// Tiny 3x5 digit glyphs for labels: 0..9 plus M.
static const unsigned char D[10][5] = {
    {7,5,5,5,7},{2,6,2,2,7},{7,1,7,4,7},{7,1,7,1,7},{5,5,7,1,1},
    {7,4,7,1,7},{7,4,7,5,7},{7,1,1,1,1},{7,5,7,5,7},{7,5,7,1,7}
};
static void draw_digit(int x, int y, int d, int scale) {
    if (d < 0 || d > 9) return;
    for (int row = 0; row < 5; row++) for (int col = 0; col < 3; col++)
        if (D[d][row] & (1 << (2 - col))) fill_rect(x + col * scale, y + row * scale, scale, scale, 0, 0, 0);
}
static void draw_mode_label(int cx, int y, int mode) {
    int s = 12;
    // draw crude M: two vertical bars + peak
    fill_rect(cx - 54, y, s, 5*s, 0,0,0); fill_rect(cx - 18, y, s, 5*s, 0,0,0);
    fill_rect(cx - 42, y + s, s, s, 0,0,0); fill_rect(cx - 30, y + 2*s, s, s, 0,0,0);
    draw_digit(cx + 6, y, mode, s);
}

static void draw_panel(int x0, int pw, int mode) {
    fill_rect(x0, 0, pw, DISPLAY.height, 255,255,255);
    // frame
    fill_rect(x0, 0, pw, 4, 0,0,0);
    fill_rect(x0, DISPLAY.height-4, pw, 4, 0,0,0);
    fill_rect(x0, 0, 4, DISPLAY.height, 0,0,0);
    fill_rect(x0+pw-4, 0, 4, DISPLAY.height, 0,0,0);
    draw_mode_label(x0 + pw/2, 48, mode);

    struct C { unsigned char r,g,b; } bars[] = {{255,255,255},{0,0,0},{255,0,0},{0,255,0},{0,0,255},{255,255,0},{255,0,255},{0,255,255}};
    int nb = 8, y0 = 150, bh = DISPLAY.height * 22 / 100, bw = pw / nb;
    for (int i = 0; i < nb; i++) fill_rect(x0 + i*bw, y0, (i == nb-1 ? pw - i*bw : bw), bh, bars[i].r, bars[i].g, bars[i].b);
    fill_rect(x0, y0 + bh, pw, 4, 0,0,0);

    int gy = y0 + bh + 55, gh = DISPLAY.height - gy - 90;
    for (int y = 0; y < gh; y++) for (int x = 0; x < pw; x++) {
        int r = x * 255 / (pw - 1);
        int g = y * 255 / (gh - 1 > 0 ? gh - 1 : 1);
        int b = 255 - ((x + y) * 255 / (pw + gh - 2));
        put_rgb(x0 + x, gy + y, clamp8(r), clamp8(g), clamp8(b));
    }
}

int main(int argc, char **argv) {
    struct quill_demo_runtime runtime;
    if (quill_demo_runtime_init(&runtime, "color_mode_compare") != 0) return 1;
    int full = argc > 1 ? atoi(argv[1]) : 1;
    int content = argc > 2 ? atoi(argv[2]) : 1;
    int modes[] = {1, 3, 4, 5};
    int nm = (int)(sizeof modes / sizeof modes[0]);
    if (quill_demo_surface(&runtime, &DISPLAY) != 0) {
        quill_demo_runtime_close(&runtime);
        return 1;
    }
    int color_result = quill_demo_require_color(&runtime, &DISPLAY);
    if (color_result != 0) {
        quill_demo_runtime_close(&runtime);
        return color_result;
    }
    fprintf(stderr, "color_mode_compare: full=%d content=%s\n",
            full, content ? "Color" : "Mono");
    quill_demo_runtime_open_inputs(&runtime, QUILL_INPUT_EXIT_DEVICES);
    int pw = DISPLAY.width / nm;
    for (int i = 0; i < nm; i++)
        draw_panel(i * pw,
                   i == nm - 1 ? DISPLAY.width - i * pw : pw,
                   modes[i]);
    for (int i = 0; i < nm; i++) {
        int x = i * pw;
        int width = i == nm - 1 ? DISPLAY.width - i * pw : pw;
        long long t0 = now_ms();
        unsigned long token = quill_swap_ex(x, 0, width, DISPLAY.height,
                                            modes[i], full, content);
        long long dt = now_ms() - t0;
        fprintf(stderr, "color_mode_compare: mode=%d rect=%d,%d token=%lu call_ms=%lld\n", modes[i], x, width, token, dt);
        quill_process_events();
        if (quill_demo_wait(&runtime, 350)) goto done;
    }
    quill_demo_wait_for_exit(&runtime);
done:
    quill_demo_runtime_close(&runtime);
    return 0;
}
