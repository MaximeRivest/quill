// image_demo: render an image file through quill takeover.
// Usage: image_demo /path/to/image.png [fit|fill|stretch] [ordered|fs|threshold|gray]
// Renders once, then waits. Exit: power button, 5-finger tap, or SIGTERM.
//
// `ordered` is the default: pure black/white with Bayer dot-density dithering,
// which looks map-like and avoids unstable gray waveforms.

#include <QImage>
#include <QtGlobal>
#include <stdio.h>
#include <string.h>
#include <vector>

#include "demo_evdev.h"
#include "demo_runtime.h"
#include "demo_surface.h"

static struct quill_surface DISPLAY;

static void put_gray(int x, int y, unsigned char v) {
    quill_surface_store_gray(&DISPLAY, x, y, v);
}

static void clear_white(void) {
    memset(DISPLAY.pixels, 0xff, DISPLAY.size);
}

static int clamp255(int v) {
    return v < 0 ? 0 : (v > 255 ? 255 : v);
}

static int adjusted_luma(QRgb px) {
    int r = qRed(px), g = qGreen(px), b = qBlue(px);
    int l = (r * 30 + g * 59 + b * 11) / 100;
    // Gentle contrast boost around mid-gray. Helps maps/line art survive
    // dithering without turning photos into solid mud.
    l = 128 + (l - 128) * 125 / 100;
    return clamp255(l);
}

static unsigned char ordered_bw(int luma, int x, int y) {
    static const int bayer8[8][8] = {
        { 0,48,12,60, 3,51,15,63}, {32,16,44,28,35,19,47,31},
        { 8,56, 4,52,11,59, 7,55}, {40,24,36,20,43,27,39,23},
        { 2,50,14,62, 1,49,13,61}, {34,18,46,30,33,17,45,29},
        {10,58, 6,54, 9,57, 5,53}, {42,26,38,22,41,25,37,21},
    };
    // Threshold 0..255. Darker luma creates more black pixels.
    int threshold = (bayer8[y & 7][x & 7] * 255 + 31) / 63;
    return luma < threshold ? 0x00 : 0xFF;
}

static void blit_image(const QImage &src, const char *mode, const char *render) {
    clear_white();

    Qt::AspectRatioMode aspect = Qt::KeepAspectRatio;
    if (strcmp(mode, "fill") == 0) aspect = Qt::KeepAspectRatioByExpanding;
    if (strcmp(mode, "stretch") == 0) aspect = Qt::IgnoreAspectRatio;

    QImage scaled = src.convertToFormat(QImage::Format_RGB32)
        .scaled(DISPLAY.width, DISPLAY.height, aspect,
                Qt::SmoothTransformation)
        .convertToFormat(QImage::Format_RGB32);

    int ox = (DISPLAY.width - scaled.width()) / 2;
    int oy = (DISPLAY.height - scaled.height()) / 2;

    // If fill expanded beyond the screen, center-crop while copying.
    int sx0 = ox < 0 ? -ox : 0;
    int sy0 = oy < 0 ? -oy : 0;
    int dx0 = ox > 0 ? ox : 0;
    int dy0 = oy > 0 ? oy : 0;
    int cw = qMin(DISPLAY.width - dx0, scaled.width() - sx0);
    int ch = qMin(DISPLAY.height - dy0, scaled.height() - sy0);

    if (strcmp(render, "fs") == 0) {
        // Floyd-Steinberg error diffusion. Also pure black/white; more organic
        // than ordered dithering, but noisier for slow e-ink refreshes.
        std::vector<int> lum(cw * ch);
        for (int y = 0; y < ch; y++) {
            const QRgb *row = (const QRgb *)scaled.constScanLine(sy0 + y);
            for (int x = 0; x < cw; x++) lum[y * cw + x] = adjusted_luma(row[sx0 + x]);
        }
        for (int y = 0; y < ch; y++) {
            for (int x = 0; x < cw; x++) {
                int old = lum[y * cw + x];
                int out = old < 128 ? 0 : 255;
                int err = old - out;
                put_gray(dx0 + x, dy0 + y, (unsigned char)out);
                if (x + 1 < cw) lum[y * cw + x + 1] += err * 7 / 16;
                if (y + 1 < ch) {
                    if (x > 0) lum[(y + 1) * cw + x - 1] += err * 3 / 16;
                    lum[(y + 1) * cw + x] += err * 5 / 16;
                    if (x + 1 < cw) lum[(y + 1) * cw + x + 1] += err / 16;
                }
            }
        }
        return;
    }

    for (int y = 0; y < ch; y++) {
        const QRgb *row = (const QRgb *)scaled.constScanLine(sy0 + y);
        for (int x = 0; x < cw; x++) {
            int luma = adjusted_luma(row[sx0 + x]);
            unsigned char v;
            if (strcmp(render, "gray") == 0) {
                v = (unsigned char)luma;
            } else if (strcmp(render, "threshold") == 0) {
                v = luma < 150 ? 0x00 : 0xFF;
            } else {
                v = ordered_bw(luma, dx0 + x, dy0 + y);
            }
            put_gray(dx0 + x, dy0 + y, v);
        }
    }
}

int main(int argc, char **argv) {
    if (argc < 2) {
        fprintf(stderr, "usage: image_demo /path/to/image.png [fit|fill|stretch] [ordered|fs|threshold|gray]\n");
        return 2;
    }
    const char *mode = argc >= 3 ? argv[2] : "fit";
    const char *render = argc >= 4 ? argv[3] : "ordered";

    struct quill_demo_runtime runtime;
    if (quill_demo_runtime_init(&runtime, "image_demo") != 0) return 1;
    if (quill_demo_surface(&runtime, &DISPLAY) != 0) {
        quill_demo_runtime_close(&runtime);
        return 1;
    }

    QImage img(argv[1]);
    if (img.isNull()) {
        fprintf(stderr, "image_demo: could not load image: %s\n", argv[1]);
        quill_demo_runtime_close(&runtime);
        return 1;
    }
    fprintf(stderr, "image_demo: loaded %s (%dx%d), mode=%s render=%s\n", argv[1], img.width(), img.height(), mode, render);

    blit_image(img, mode, render);
    quill_swap(0, 0, DISPLAY.width, DISPLAY.height, 3, 1);

    quill_demo_runtime_open_inputs(&runtime, QUILL_INPUT_EXIT_DEVICES);
    quill_demo_wait_for_exit(&runtime);

    quill_demo_runtime_close(&runtime);
    fprintf(stderr, "image_demo: bye\n");
    return 0;
}
