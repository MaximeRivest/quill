#pragma once

#include "quill.h"

#include <stdint.h>
#include <string.h>

static inline int quill_bytes_per_pixel(int format) {
    if (format == QUILL_FORMAT_RGB32) return 4;
    if (format == QUILL_FORMAT_RGB16) return 2;
    return 0;
}

static inline uint16_t quill_rgb16(unsigned char red, unsigned char green,
                                   unsigned char blue) {
    return (uint16_t)(((uint16_t)(red & 0xf8) << 8) |
                      ((uint16_t)(green & 0xfc) << 3) |
                      (blue >> 3));
}

static inline uint16_t quill_rgb16_gray(unsigned char value) {
    return quill_rgb16(value, value, value);
}

static inline int quill_store_rgb(unsigned char *pixel, int format,
                                  unsigned char red, unsigned char green,
                                  unsigned char blue) {
    if (!pixel) return -1;
    if (format == QUILL_FORMAT_RGB32) {
        const uint32_t rgb32 = UINT32_C(0xff000000) |
                               (uint32_t)red << 16 |
                               (uint32_t)green << 8 |
                               blue;
        memcpy(pixel, &rgb32, sizeof rgb32);
        return 0;
    }

    if (format == QUILL_FORMAT_RGB16) {
        const uint16_t rgb16 = quill_rgb16(red, green, blue);
        memcpy(pixel, &rgb16, sizeof rgb16);
        return 0;
    }
    return -1;
}

static inline int quill_load_rgb(const unsigned char *pixel, int format,
                                 unsigned char *red, unsigned char *green,
                                 unsigned char *blue) {
    if (!pixel || !red || !green || !blue) return -1;
    if (format == QUILL_FORMAT_RGB32) {
        uint32_t rgb32;
        memcpy(&rgb32, pixel, sizeof rgb32);
        *red = (unsigned char)(rgb32 >> 16);
        *green = (unsigned char)(rgb32 >> 8);
        *blue = (unsigned char)rgb32;
        return 0;
    }
    if (format == QUILL_FORMAT_RGB16) {
        uint16_t rgb16;
        memcpy(&rgb16, pixel, sizeof rgb16);
        const unsigned int red5 = (rgb16 >> 11) & 0x1f;
        const unsigned int green6 = (rgb16 >> 5) & 0x3f;
        const unsigned int blue5 = rgb16 & 0x1f;
        *red = (unsigned char)((red5 << 3) | (red5 >> 2));
        *green = (unsigned char)((green6 << 2) | (green6 >> 4));
        *blue = (unsigned char)((blue5 << 3) | (blue5 >> 2));
        return 0;
    }
    return -1;
}

static inline int quill_store_gray(unsigned char *pixel, int format,
                                   unsigned char value) {
    return quill_store_rgb(pixel, format, value, value, value);
}
