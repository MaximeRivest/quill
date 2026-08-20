// color_image_demo: render a PNG/JPEG/etc. through quill's verified color path.
// Usage: color_image_demo /path/to/image.png [fit|fill|stretch] [full]
// Exit: power button, 5-finger tap, or SIGTERM.

#include <QImage>
#include <QtGlobal>
#include <stdio.h>
#include <string.h>

#include "demo_evdev.h"
#include "demo_runtime.h"
#include "demo_surface.h"

static struct quill_surface DISPLAY;

static void put_rgb(int x, int y, unsigned char r, unsigned char g, unsigned char b) {
    quill_surface_store_rgb(&DISPLAY, x, y, r, g, b);
}

static void clear_white(void) {
    for (int y = 0; y < DISPLAY.height; y++)
        for (int x = 0; x < DISPLAY.width; x++)
            put_rgb(x, y, 255, 255, 255);
}

static void blit_image(const QImage &src, const char *mode) {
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
    int sx0 = ox < 0 ? -ox : 0, sy0 = oy < 0 ? -oy : 0;
    int dx0 = ox > 0 ? ox : 0, dy0 = oy > 0 ? oy : 0;
    int cw = qMin(DISPLAY.width - dx0, scaled.width() - sx0);
    int ch = qMin(DISPLAY.height - dy0, scaled.height() - sy0);

    for (int y = 0; y < ch; y++) {
        const QRgb *row = (const QRgb *)scaled.constScanLine(sy0 + y);
        for (int x = 0; x < cw; x++) {
            QRgb px = row[sx0 + x];
            put_rgb(dx0 + x, dy0 + y, qRed(px), qGreen(px), qBlue(px));
        }
    }
}

int main(int argc, char **argv) {
    if (argc < 2) { fprintf(stderr, "usage: color_image_demo /path/to/image.png [fit|fill|stretch] [full]\n"); return 2; }
    const char *mode = argc >= 3 ? argv[2] : "fit";
    int full = argc >= 4 ? atoi(argv[3]) : 0;

    struct quill_demo_runtime runtime;
    if (quill_demo_runtime_init(&runtime, "color_image_demo") != 0) return 1;
    if (quill_demo_surface(&runtime, &DISPLAY) != 0) {
        quill_demo_runtime_close(&runtime);
        return 1;
    }
    int color_result = quill_demo_require_color(&runtime, &DISPLAY);
    if (color_result != 0) {
        quill_demo_runtime_close(&runtime);
        return color_result;
    }
    fprintf(stderr, "color_image_demo: image=%s mode=%s full=%d\n",
            argv[1], mode, full);

    QImage img(argv[1]);
    if (img.isNull()) {
        fprintf(stderr, "color_image_demo: could not load %s\n", argv[1]);
        quill_demo_runtime_close(&runtime);
        return 1;
    }
    blit_image(img, mode);
    quill_swap_ex(0, 0, DISPLAY.width, DISPLAY.height,
                  QUILL_MODE_COLOR4, full, QUILL_CONTENT_COLOR);
    quill_process_events();

    quill_demo_runtime_open_inputs(&runtime, QUILL_INPUT_EXIT_DEVICES);
    quill_demo_wait_for_exit(&runtime);
    quill_demo_runtime_close(&runtime);
    return 0;
}
