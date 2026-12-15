// Shared Quantum Painter setup for the fuzz harnesses: host-side stubs that a real keyboard
// firmware would provide, plus one statically-allocated surface per format.
#pragma once
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include "qp.h"
#include "qp_surface.h"
#include "debug.h"

debug_config_t debug_config;
// Display-timeout bookkeeping hook normally supplied by quantum/keyboard.c.
uint32_t last_input_activity_elapsed(void) {
    return 0;
}

#define FUZZ_SURF_W 64
#define FUZZ_SURF_H 48
static uint8_t           fuzz_rgb565_buf[SURFACE_REQUIRED_BUFFER_BYTE_SIZE(FUZZ_SURF_W, FUZZ_SURF_H, 16)];
static uint8_t           fuzz_mono_buf[SURFACE_REQUIRED_BUFFER_BYTE_SIZE(FUZZ_SURF_W, FUZZ_SURF_H, 1)];
static painter_device_t  fuzz_rgb565;
static painter_device_t  fuzz_mono;

// Surfaces live in a fixed-size device table, so they are created once; every input starts
// from a cleared framebuffer (qp_clear), so no drawing state carries over between inputs.
static void fuzz_qp_setup(void) {
    if (!fuzz_rgb565) {
        fuzz_rgb565 = qp_make_rgb565_surface(FUZZ_SURF_W, FUZZ_SURF_H, fuzz_rgb565_buf);
        fuzz_mono   = qp_make_mono1bpp_surface(FUZZ_SURF_W, FUZZ_SURF_H, fuzz_mono_buf);
        if (!qp_init(fuzz_rgb565, QP_ROTATION_0) || !qp_init(fuzz_mono, QP_ROTATION_0)) abort();
    }
    qp_clear(fuzz_rgb565);
    qp_clear(fuzz_mono);
}

// QGF/QFF descriptor: block header (5 bytes), magic (3), version (1), total_file_size (4).
// qp_load_image_mem/qp_load_font_mem take no length: their contract (qp.h) is a buffer holding a
// whole file, whose size the descriptor's total_file_size declares. A buffer shorter than the size
// it declares breaks that precondition, so such inputs are rejected rather than read out of bounds.
// The loaders read the whole fixed-size descriptor before they know the file size (qgf.c/qff.c
// *_get_total_size), so a declared size below the descriptor size is likewise not a valid file.
static int fuzz_declared_size(const uint8_t *data, size_t size, size_t min_size, uint32_t *out) {
    if (size < 13) return -1;
    uint32_t total;
    memcpy(&total, data + 9, sizeof(total));
    if (total > size || total < min_size) return -1;
    *out = total;
    return 0;
}
