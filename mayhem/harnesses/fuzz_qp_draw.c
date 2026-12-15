// Fuzz the Quantum Painter drawing primitives (qp_draw_core.c, qp_draw_circle.c,
// qp_draw_ellipse.c, surface drivers) through the public qp_* API.
// Input = a stream of 13-byte ops: opcode, 4 x uint16 args, h, s, v, filled.
// Opcode bits: 0x07 = primitive, 0x80 = mono1bpp surface (else rgb565), 0x40 = raw uint16 args.
// Args are taken modulo 128 (twice the surface size, so clipping is still hit), so most ops draw
// a few hundred pixels and run fast. Bit 0x40 keeps the full uint16 range reachable, which the
// qp_rect (w * h) and qp_ellipse (int32 aa/bb/delta at large sizes) overflows need. A raw op
// can walk tens of thousands of rows, so the cost of raw mode is bounded without clamping values:
//  - bit 0x40 is honoured only on the FIRST op of an input (later ops are always masked), and
//  - only for qp_rect and qp_ellipse, the primitives whose arithmetic overflows at large sizes.
//    qp_line with an endpoint >= 32768 never terminates (qp_draw_core.c:203 compares int16 x with
//    uint16 x1), which would turn every such input into a 5 s timeout; it and the other
//    primitives stay masked.
// A raw filled qp_rect streams w*h pixels through the surface (up to 2^31, minutes per op), so it
// is filled only when that costs nothing: w*h <= RECT_FILL_MAX, or w*h > INT32_MAX, where
// qp_draw_core.c:278 overflows `w * h` (int) before anything is drawn. Otherwise it is outlined.
// Two more library costs are bounded here, both documented in the PR:
//  - A filled qp_circle/qp_ellipse whose left edge crosses x=0 (x < radius) wraps each row's start
//    to ~65535 in qp_circle_helper_impl/qp_ellipse_helper_impl, so every row streams ~65k pixels:
//    one such op at radius 127 takes ~0.3-0.4 s. Those ops, and every raw-mode ellipse, are drawn
//    as outlines (the ellipse int32 overflow is in the size arithmetic, before any drawing).
//  - qp_ellipse with sizex == sizey == 0 never terminates (qp_draw_ellipse.c:86, bb*dx <= aa*dy
//    is 0 <= 0 forever). That op is skipped, so it does not turn inputs into 5 s timeouts.
// At most MAX_OPS ops run per input; later bytes are ignored.
#include "qp_common.h"

#define OP_SIZE 13
#define MAX_OPS 8
#define RECT_FILL_MAX 16384u

static uint16_t rd16(const uint8_t *p) {
    return (uint16_t)(p[0] | (p[1] << 8));
}

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
    fuzz_qp_setup();
    for (int ops = 0; ops < MAX_OPS && size >= OP_SIZE; ops++) {
        painter_device_t dev  = (data[0] & 0x80) ? fuzz_mono : fuzz_rgb565;
        uint8_t          prim = data[0] & 0x07;
        bool             raw  = ops == 0 && (data[0] & 0x40) && (prim == 2 || prim == 4);
        uint16_t         mask = raw ? 0xFFFF : 0x7F;
        uint16_t a = rd16(data + 1) & mask, b = rd16(data + 3) & mask, c = rd16(data + 5) & mask, d = rd16(data + 7) & mask;
        uint8_t  h = data[9], s = data[10], v = data[11];
        bool     filled = data[12] & 1;
        if (raw && prim == 2 && filled) {
            uint64_t w = (uint64_t)(a > c ? a - c : c - a) + 1, hh = (uint64_t)(b > d ? b - d : d - b) + 1;
            filled = w * hh <= RECT_FILL_MAX || w * hh > INT32_MAX;
        }
        if (prim == 3 || prim == 4) {
            if (filled && (raw || a < c)) filled = false;
        }
        switch (prim) {
            case 0: qp_setpixel(dev, a, b, h, s, v); break;
            case 1: qp_line(dev, a, b, c, d, h, s, v); break;
            case 2: qp_rect(dev, a, b, c, d, h, s, v, filled); break;
            case 3: qp_circle(dev, a, b, c, h, s, v, filled); break;
            case 4:
                if (c != 0 || d != 0) qp_ellipse(dev, a, b, c, d, h, s, v, filled);
                break;
            case 5: qp_set_viewport_offsets(dev, a, b); break;
            case 6: qp_flush(dev); break;
            case 7: qp_surface_draw(fuzz_mono, fuzz_rgb565, a, b, filled); break;
        }
        data += OP_SIZE;
        size -= OP_SIZE;
    }
    qp_set_viewport_offsets(fuzz_rgb565, 0, 0);
    qp_set_viewport_offsets(fuzz_mono, 0, 0);
    qp_flush(fuzz_rgb565);
    qp_flush(fuzz_mono);
    return 0;
}
