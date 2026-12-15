// Fuzz the Quantum Painter QFF font loader and text renderer (qff.c, qp_draw_text.c, utf8.c,
// qp_draw_codec.c) through the public API: qp_load_font_mem + qp_textwidth + qp_drawtext.
// Input = QFF file (its own total_file_size bytes) followed by the UTF-8 text to render.
#include "qp_common.h"
#include "qff.h"

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
    uint32_t total;
    if (fuzz_declared_size(data, size, sizeof(qff_font_descriptor_v1_t), &total) != 0) return -1;
    fuzz_qp_setup();
    uint8_t *buf = malloc(total ? total : 1);
    memcpy(buf, data, total);
    size_t tl  = size - total;
    char  *str = malloc(tl + 1);
    memcpy(str, data + total, tl);
    str[tl] = 0;
    painter_font_handle_t font = qp_load_font_mem(buf);
    if (font) {
        qp_textwidth(font, str);
        qp_drawtext(fuzz_rgb565, 0, 0, font, str);
        qp_drawtext_recolor(fuzz_mono, 1, 1, font, str, 0, 0, 255, 0, 0, 0);
        qp_flush(fuzz_rgb565);
        qp_close_font(font);
    }
    free(str);
    free(buf);
    return 0;
}
