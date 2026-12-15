// Fuzz the Quantum Painter QGF image loader + decoder (qgf.c, qp_draw_image.c, qp_draw_codec.c:
// palettes, RLE, delta frames) through the public API: qp_load_image_mem + qp_drawimage.
#include "qp_common.h"
#include "qgf.h"

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
    uint32_t total;
    if (fuzz_declared_size(data, size, sizeof(qgf_graphics_descriptor_v1_t), &total) != 0) return -1;
    fuzz_qp_setup();
    // Exact-size heap copy so ASan sees any read past the declared file.
    uint8_t *buf = malloc(total ? total : 1);
    memcpy(buf, data, total);
    // Trailing bytes (after the file) pick the draw position and recolour.
    const uint8_t *tail = data + total;
    size_t         tl   = size - total;
    uint16_t       x = tl > 0 ? tail[0] : 0, y = tl > 1 ? tail[1] : 0;
    painter_image_handle_t img = qp_load_image_mem(buf);
    if (img) {
        qp_drawimage(fuzz_rgb565, x, y, img);
        qp_drawimage(fuzz_mono, x, y, img);
        if (tl > 2) qp_drawimage_recolor(fuzz_rgb565, y, x, img, tail[2], 255, 255, 0, 0, 0);
        qp_flush(fuzz_rgb565);
        qp_close_image(img);
    }
    free(buf);
    return 0;
}
