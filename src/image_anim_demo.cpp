// image_anim_demo: black/white regional animation experiment for quill takeover.
// Usage: image_anim_demo /path/to/image.png [fit|fill|stretch]
// Renders a dithered image, then fades small regions away/in using only partial
// updates. Exit: power button, 5-finger tap, or SIGTERM.

#include <QImage>
#include <QtGlobal>
#include <stdio.h>
#include <string.h>
#include <stdint.h>
#include <sys/time.h>
#include <vector>

#include "demo_evdev.h"
#include "demo_runtime.h"
#include "demo_surface.h"
static struct quill_surface DISPLAY;
static std::vector<unsigned char> BASE;

static long long now_ms(void) {
    struct timeval tv; gettimeofday(&tv, NULL);
    return (long long)tv.tv_sec * 1000 + tv.tv_usec / 1000;
}

static void put_gray(int x, int y, unsigned char v) {
    quill_surface_store_gray(&DISPLAY, x, y, v);
}

static int clamp255(int v) { return v < 0 ? 0 : (v > 255 ? 255 : v); }
static int adjusted_luma(QRgb px) {
    int l = (qRed(px) * 30 + qGreen(px) * 59 + qBlue(px) * 11) / 100;
    return clamp255(128 + (l - 128) * 125 / 100);
}
static unsigned char ordered_bw(int luma, int x, int y) {
    static const int bayer8[8][8] = {
        { 0,48,12,60, 3,51,15,63}, {32,16,44,28,35,19,47,31},
        { 8,56, 4,52,11,59, 7,55}, {40,24,36,20,43,27,39,23},
        { 2,50,14,62, 1,49,13,61}, {34,18,46,30,33,17,45,29},
        {10,58, 6,54, 9,57, 5,53}, {42,26,38,22,41,25,37,21},
    };
    int threshold = (bayer8[y & 7][x & 7] * 255 + 31) / 63;
    return luma < threshold ? 0x00 : 0xFF;
}
static uint32_t hashxy(int x, int y, int salt) {
    uint32_t h = (uint32_t)x * 0x9E3779B1u ^ (uint32_t)y * 0x85EBCA6Bu ^ (uint32_t)salt * 0xC2B2AE35u;
    h ^= h >> 13; h *= 0x27d4eb2du; return h ^ (h >> 15);
}

static void base_to_fb(void) {
    for (int y = 0; y < DISPLAY.height; y++)
        for (int x = 0; x < DISPLAY.width; x++)
            put_gray(x, y, BASE[(size_t)y * DISPLAY.width + x]);
}

static void render_base(const QImage &src, const char *mode) {
    BASE.assign((size_t)DISPLAY.width * DISPLAY.height, 0xFF);
    Qt::AspectRatioMode aspect = Qt::KeepAspectRatio;
    if (strcmp(mode, "fill") == 0) aspect = Qt::KeepAspectRatioByExpanding;
    if (strcmp(mode, "stretch") == 0) aspect = Qt::IgnoreAspectRatio;
    QImage scaled = src.convertToFormat(QImage::Format_RGB32)
        .scaled(DISPLAY.width, DISPLAY.height, aspect, Qt::SmoothTransformation)
        .convertToFormat(QImage::Format_RGB32);
    int ox = (DISPLAY.width - scaled.width()) / 2;
    int oy = (DISPLAY.height - scaled.height()) / 2;
    int sx0 = ox < 0 ? -ox : 0, sy0 = oy < 0 ? -oy : 0;
    int dx0 = ox > 0 ? ox : 0, dy0 = oy > 0 ? oy : 0;
    int cw = qMin(DISPLAY.width - dx0, scaled.width() - sx0);
    int ch = qMin(DISPLAY.height - dy0, scaled.height() - sy0);
    for (int y = 0; y < ch; y++) {
        const QRgb *row = (const QRgb *)scaled.constScanLine(sy0 + y);
        for (int x = 0; x < cw; x++) {
            int xx = dx0 + x, yy = dy0 + y;
            BASE[(size_t)yy * DISPLAY.width + xx] =
                ordered_bw(adjusted_luma(row[sx0 + x]), xx, yy);
        }
    }
}

static void fade_rect(int x0, int y0, int rw, int rh, int phase, int phases, int salt, bool reveal) {
    for (int y = y0; y < y0 + rh && y < DISPLAY.height; y++)
        for (int x = x0; x < x0 + rw && x < DISPLAY.width; x++) {
        int keep = (int)(hashxy(x, y, salt) % phases);
        bool show_base = reveal ? (keep <= phase) : (keep > phase);
        put_gray(x, y,
                 show_base ? BASE[(size_t)y * DISPLAY.width + x] : 0xFF);
    }
}

int main(int argc, char **argv) {
    if (argc < 2) { fprintf(stderr, "usage: image_anim_demo /path/to/image.png [fit|fill|stretch]\n"); return 2; }
    const char *mode = argc >= 3 ? argv[2] : "fit";
    struct quill_demo_runtime runtime;
    if (quill_demo_runtime_init(&runtime, "image_anim_demo") != 0) return 1;
    if (quill_demo_surface(&runtime, &DISPLAY) != 0) {
        quill_demo_runtime_close(&runtime);
        return 1;
    }
    QImage img(argv[1]);
    if (img.isNull()) {
        fprintf(stderr, "image_anim_demo: could not load %s\n", argv[1]);
        quill_demo_runtime_close(&runtime);
        return 1;
    }

    render_base(img, mode);
    base_to_fb();
    quill_swap(0, 0, DISPLAY.width, DISPLAY.height, 3, 1);
    quill_demo_runtime_open_inputs(&runtime, QUILL_INPUT_EXIT_DEVICES);

    const int phases = 12;
    int rw = DISPLAY.width / 4, rh = DISPLAY.height / 6;
    int rects[][2] = {
        {DISPLAY.width / 10, DISPLAY.height / 6},
        {DISPLAY.width * 58 / 100, DISPLAY.height / 6},
        {DISPLAY.width / 7, DISPLAY.height * 56 / 100},
        {DISPLAY.width * 56 / 100, DISPLAY.height * 54 / 100},
        {DISPLAY.width * 38 / 100, DISPLAY.height * 35 / 100},
    };
    int nrects = (int)(sizeof rects / sizeof rects[0]);
    int cycle = 0;
    while (!quill_demo_quit_requested(&runtime)) {
        int a = cycle % nrects, b = (cycle + 2) % nrects;
        long long t0 = now_ms();
        for (int p = 0; p < phases && !quill_demo_quit_requested(&runtime); p++) {
            long long fs = now_ms();
            fade_rect(rects[a][0], rects[a][1], rw, rh, p, phases, cycle * 17 + 1, false);
            fade_rect(rects[b][0], rects[b][1], rw, rh, p, phases, cycle * 17 + 9, true);
            quill_swap(rects[a][0], rects[a][1], rw, rh, 0, 0);
            quill_swap(rects[b][0], rects[b][1], rw, rh, 0, 0);
            quill_process_events();
            fprintf(stderr, "image_anim_demo: frame %d swap+draw=%lldms\n", p, now_ms() - fs);
            quill_demo_wait(&runtime, 70);
        }
        if (quill_demo_quit_requested(&runtime)) break;
        fprintf(stderr, "image_anim_demo: cycle %d %.2f fps-ish\n", cycle, phases * 1000.0 / (double)(now_ms() - t0 + 1));
        if (quill_demo_wait(&runtime, 450)) break;
        // Repaint full base every few cycles to reset accumulated ghosting.
        if (++cycle % 6 == 0) {
            base_to_fb();
            quill_swap(0, 0, DISPLAY.width, DISPLAY.height, 3, 1);
        }
    }
    quill_demo_runtime_close(&runtime);
    fprintf(stderr, "image_anim_demo: bye\n");
    return 0;
}
