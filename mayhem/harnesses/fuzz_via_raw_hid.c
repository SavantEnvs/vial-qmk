// Fuzz the VIA/Vial raw-HID configuration protocol (quantum/via.c -> vial.c: keymaps, macros,
// tap dance/combo/key-override/alt-repeat entries, QMK settings, EEPROM-backed state) with packets
// as the USB host sends them. Input: [0] flags (bit0: start unlocked), then 32-byte HID reports,
// each delivered through raw_hid_receive() as the firmware's USB stack does.
#include <stdint.h>
#include <string.h>
#include "quantum.h"
#include "raw_hid.h"
#include "via.h"
#include "vial.h"
#include "dynamic_keymap.h"

#define REPORT_SIZE 32 // RAW_EPSIZE: the HID report size the USB stack always delivers

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
    if (size < 1) return 0;
    // Every input starts from a factory-reset EEPROM (keymaps, macros, Vial entries, settings).
    via_eeprom_set_valid(false);
    via_init();
    vial_init();
    // Reset the rest of the state an earlier input can leave behind: the test platform's clock
    // (read by id_uptime and the unlock timer), and vial.c's unlock state. vial_unlock_counter and
    // vial_unlock_timer are file-static, so they are put back to a fixed value the way a host does it,
    // with a vial_unlock_start report (counter = VIAL_UNLOCK_COUNTER_MAX, timer = timer_read() = 0),
    // then the in-progress flag is cleared. Without this, one input's unlock_start changed how the
    // next input's reports were filtered in raw_hid_receive.
    timer_clear();
    uint8_t reset[REPORT_SIZE] = {id_vial_prefix, vial_unlock_start};
    vial_unlock_in_progress    = 0;
    raw_hid_receive(reset, REPORT_SIZE);
    vial_unlock_in_progress = 0;
    timer_clear();
    vial_unlocked = data[0] & 1;
    data++;
    size--;
    uint8_t report[REPORT_SIZE];
    while (size > 0) {
        size_t n = size < REPORT_SIZE ? size : REPORT_SIZE;
        memset(report, 0, sizeof(report));
        memcpy(report, data, n);
        raw_hid_receive(report, REPORT_SIZE);
        data += n;
        size -= n;
    }
    return 0;
}
