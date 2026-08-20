#pragma once

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

// quill C ABI: direct access to the reMarkable e-paper engine.
// Lifecycle:
//   quill_init();
//   unsigned char *fb = quill_buffer();
//   write RGB/mono pixels into fb;
//   quill_swap*() dirty rectangles to glass.

#define QUILL_CONTENT_MONO  0
#define QUILL_CONTENT_COLOR 1

#define QUILL_FORMAT_RGB32 4
#define QUILL_FORMAT_RGB16 7

enum quill_model {
    QUILL_MODEL_UNKNOWN = 0,
    QUILL_MODEL_REMARKABLE_2,
    QUILL_MODEL_PAPER_PRO,
};

enum quill_capability {
    QUILL_CAPABILITY_COLOR = 1u << 0,
};

enum quill_pen_orientation {
    QUILL_PEN_ORIENTATION_UNKNOWN = -1,
    QUILL_PEN_DIRECT = 0,
    QUILL_PEN_ROTATE_270,
};

// Canonical display view. A successful quill_init() guarantees that the
// returned surface has a supported format and coherent geometry, stride, and
// QImage-reported logical byte span. An unprofiled geometry is exposed as
// QUILL_MODEL_UNKNOWN with no capabilities and no pen orientation, allowing
// generic mono discovery while gated features remain unavailable. The vendor's
// external-buffer contract supplies the backing storage, which remains
// vendor-owned. Obtain this view through quill_get_surface(); callers cannot
// validate fabricated storage.
struct quill_surface {
    unsigned char *pixels;
    int width;
    int height;
    int stride;
    int format;
    int bytes_per_pixel;
    size_t size;
    enum quill_model model;
    unsigned int capabilities;
    enum quill_pen_orientation pen_orientation;
};

// Observed useful screen modes. The reMarkable 2 is monochrome; the color
// modes and content type below are meaningful only on the Paper Pro.
#define QUILL_MODE_FASTEST 0  // low-latency mono ink on RM2 and Paper Pro
#define QUILL_MODE_FAST    1  // grayscale/mono
#define QUILL_MODE_COLOR3  3  // color-capable
#define QUILL_MODE_COLOR4  4  // color-capable; default color mode
#define QUILL_MODE_COLOR5  5  // color-capable

int quill_init(void);
int quill_width(void);
int quill_height(void);
int quill_stride(void);
int quill_format(void);
unsigned char *quill_buffer(void);

// Copies the initialized surface into `surface`. Returns zero on success.
int quill_get_surface(struct quill_surface *surface);
int quill_supports_color(void);

// Raw swap. content_type: QUILL_CONTENT_MONO or QUILL_CONTENT_COLOR.
// Rectangles are clipped to the panel. Beware: full_refresh may be promoted
// to a panel-wide operation by the vendor backend even for a small rectangle;
// use the semantic partial wrappers for interactive/local cleanup work.
unsigned long quill_swap_ex(int x, int y, int w, int h,
                            int mode, int full_refresh, int content_type);

// Compatibility wrapper: mono update, same behavior as the original quill API.
unsigned long quill_swap(int x, int y, int w, int h, int mode, int full_refresh);

// Semantic wrappers learned from on-device probes.
unsigned long quill_swap_mono_fast(int x, int y, int w, int h);
unsigned long quill_swap_mono_quality(int x, int y, int w, int h);
unsigned long quill_swap_color(int x, int y, int w, int h);
unsigned long quill_swap_color_full(int x, int y, int w, int h);

void quill_process_events(void);

#ifdef __cplusplus
}
#endif
