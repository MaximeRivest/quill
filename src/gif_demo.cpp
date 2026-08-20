// gif_demo: render an animated GIF/WebP-ish image through quill takeover.
// Usage: gif_demo /path/to/anim.gif [fit|fill|stretch] [ordered|threshold|gray]
// Preloads frames, dithers to black/white, then updates only changed bbox.
// Exit: power button, 5-finger tap, or SIGTERM.

#include <QImage>
#include <QImageReader>
#include <QtGlobal>
#include <stdio.h>
#include <string.h>
#include <stdint.h>
#include <vector>

#include "demo_evdev.h"
#include "demo_runtime.h"
#include "demo_surface.h"
struct Frame { std::vector<unsigned char> px; int delay_ms; };
struct GifLayout { int x, y, width, height; };

static struct quill_surface DISPLAY;
static struct GifLayout ROI;

static void put_gray(int x, int y, unsigned char v) {
    quill_surface_store_gray(&DISPLAY, x, y, v);
}
static int clamp255(int v) { return v < 0 ? 0 : (v > 255 ? 255 : v); }
static int adjusted_luma(QRgb px) {
    int l = (qRed(px) * 30 + qGreen(px) * 59 + qBlue(px) * 11) / 100;
    return clamp255(128 + (l - 128) * 130 / 100);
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

static void compute_roi(int iw, int ih, const char *mode) {
    if (strcmp(mode, "stretch") == 0) {
        ROI = {0, 0, DISPLAY.width, DISPLAY.height};
        return;
    }
    double sx = (double)DISPLAY.width / iw;
    double sy = (double)DISPLAY.height / ih;
    double s = strcmp(mode, "fill") == 0 ? (sx > sy ? sx : sy) : (sx < sy ? sx : sy);
    ROI.width = (int)(iw * s + 0.5);
    ROI.height = (int)(ih * s + 0.5);
    if (ROI.width > DISPLAY.width) ROI.width = DISPLAY.width;
    if (ROI.height > DISPLAY.height) ROI.height = DISPLAY.height;
    ROI.x = (DISPLAY.width - ROI.width) / 2;
    ROI.y = (DISPLAY.height - ROI.height) / 2;
}

static Frame render_frame(const QImage &img, int delay_ms, const char *mode, const char *render) {
    QImage scaled = img.convertToFormat(QImage::Format_RGB32)
        .scaled(ROI.width, ROI.height,
                strcmp(mode, "stretch") == 0
                    ? Qt::IgnoreAspectRatio
                    : Qt::KeepAspectRatioByExpanding,
                Qt::SmoothTransformation)
        .convertToFormat(QImage::Format_RGB32);
    int sx0 = qMax(0, (scaled.width() - ROI.width) / 2);
    int sy0 = qMax(0, (scaled.height() - ROI.height) / 2);
    Frame f; f.delay_ms = delay_ms > 0 ? delay_ms : 100; if (f.delay_ms < 90) f.delay_ms = 90;
    f.px.assign((size_t)ROI.width * ROI.height, 0xFF);
    for (int y = 0; y < ROI.height; y++) {
        const QRgb *row = (const QRgb *)scaled.constScanLine(sy0 + y);
        for (int x = 0; x < ROI.width; x++) {
            int l = adjusted_luma(row[sx0 + x]);
            if (strcmp(render, "gray") == 0)
                f.px[(size_t)y * ROI.width + x] = (unsigned char)l;
            else if (strcmp(render, "threshold") == 0)
                f.px[(size_t)y * ROI.width + x] = l < 150 ? 0x00 : 0xFF;
            else
                f.px[(size_t)y * ROI.width + x] =
                    ordered_bw(l, ROI.x + x, ROI.y + y);
        }
    }
    return f;
}

int main(int argc, char **argv) {
    if (argc < 2) { fprintf(stderr, "usage: gif_demo /path/to/anim.gif [fit|fill|stretch] [ordered|threshold|gray]\n"); return 2; }
    const char *mode = argc >= 3 ? argv[2] : "fit";
    const char *render = argc >= 4 ? argv[3] : "ordered";
    struct quill_demo_runtime runtime;
    if (quill_demo_runtime_init(&runtime, "gif_demo") != 0) return 1;
    if (quill_demo_surface(&runtime, &DISPLAY) != 0) {
        quill_demo_runtime_close(&runtime);
        return 1;
    }

    QImageReader reader(argv[1]);
    if (!reader.canRead()) {
        fprintf(stderr, "gif_demo: cannot read %s: %s\n", argv[1],
                reader.errorString().toUtf8().constData());
        quill_demo_runtime_close(&runtime);
        return 1;
    }
    QSize sz = reader.size(); if (!sz.isValid()) { QImage first = reader.read(); sz = first.size(); reader.setFileName(argv[1]); }
    compute_roi(sz.width(), sz.height(), mode);
    fprintf(stderr,
            "gif_demo: source=%dx%d roi=%d,%d %dx%d mode=%s render=%s\n",
            sz.width(), sz.height(), ROI.x, ROI.y, ROI.width, ROI.height,
            mode, render);

    std::vector<Frame> frames;
    while (reader.canRead()) {
        int delay = reader.nextImageDelay();
        QImage img = reader.read();
        if (img.isNull()) break;
        frames.push_back(render_frame(img, delay, mode, render));
        if (frames.size() >= 180) break; // avoid pathological memory use
    }
    if (frames.empty()) {
        fprintf(stderr, "gif_demo: no frames loaded\n");
        quill_demo_runtime_close(&runtime);
        return 1;
    }
    fprintf(stderr, "gif_demo: loaded %zu frames\n", frames.size());

    memset(DISPLAY.pixels, 0xFF, DISPLAY.size);
    std::vector<unsigned char> prev((size_t)ROI.width * ROI.height, 0xFF);
    quill_demo_runtime_open_inputs(&runtime, QUILL_INPUT_EXIT_DEVICES);

    size_t i = 0, shown = 0;
    while (!quill_demo_quit_requested(&runtime)) {
        Frame &f = frames[i];
        int x0 = ROI.width, y0 = ROI.height, x1 = -1, y1 = -1;
        for (int y = 0; y < ROI.height; y++)
            for (int x = 0; x < ROI.width; x++) {
            size_t pixel_index = (size_t)y * ROI.width + x;
            unsigned char v = f.px[pixel_index];
            if (v != prev[pixel_index]) {
                put_gray(ROI.x + x, ROI.y + y, v);
                prev[pixel_index] = v;
                if (x < x0) x0 = x;
                if (y < y0) y0 = y;
                if (x > x1) x1 = x;
                if (y > y1) y1 = y;
            }
        }
        if (x1 >= x0)
            quill_swap(ROI.x + x0, ROI.y + y0,
                       x1 - x0 + 1, y1 - y0 + 1, 0, 0);
        quill_process_events();
        if (++shown % 120 == 0)
            quill_swap(0, 0, DISPLAY.width, DISPLAY.height, 3, 1);
        if (quill_demo_wait(&runtime, f.delay_ms)) break;
        i = (i + 1) % frames.size();
    }
    quill_demo_runtime_close(&runtime);
    fprintf(stderr, "gif_demo: bye\n");
    return 0;
}
