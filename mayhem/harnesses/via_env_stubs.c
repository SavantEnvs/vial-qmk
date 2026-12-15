// Host environment for the VIA/Vial raw-HID target: the keyboard engine, matrix scanner, USB
// stack and bootloader that a real firmware links around via.c/vial.c. These are inert mocks of
// the surrounding firmware, not replacements of the code under test.
#include <stdint.h>
#include "quantum.h"
#include "raw_hid.h"
#include "mousekey.h"
#include "process_auto_shift.h"

keymap_config_t keymap_config;
layer_state_t   default_layer_state;
uint8_t mk_delay, mk_interval, mk_max_speed, mk_time_to_max;
uint8_t mk_wheel_delay, mk_wheel_interval, mk_wheel_max_speed, mk_wheel_time_to_max;

static volatile uint32_t sink;

void raw_hid_send(uint8_t *data, uint8_t length) {
    for (uint8_t i = 0; i < length; i++) sink += data[i];
}
void bootloader_jump(void) {}
void action_exec(keyevent_t event) {
    sink += event.pressed;
}
void clear_keyboard(void) {}
void register_code16(uint16_t code) {
    sink += code;
}
void unregister_code16(uint16_t code) {
    sink += code;
}
void register_code(uint8_t code) {
    sink += code;
}
void unregister_code(uint8_t code) {
    sink += code;
}
void tap_code(uint8_t code) {
    sink += code;
}
void tap_code_delay(uint8_t code, uint16_t delay) {
    sink += code + delay;
}
bool matrix_is_on(uint8_t row, uint8_t col) {
    return false;
}
matrix_row_t matrix_get_row(uint8_t row) {
    return 0;
}
void set_autoshift_timeout(uint16_t timeout) {
    sink += timeout;
}
bool is_flow_tap_key(uint16_t keycode) {
    return false;
}
bool get_chordal_hold_default(keyrecord_t *tap_hold_record, keyrecord_t *other_record) {
    return true;
}
void process_tap_dance_action_on_dance_finished(tap_dance_action_t *action) {}
// Default keymap (normally generated from the keyboard's keymap.c / keymap.json).
uint16_t keycode_at_keymap_location_raw(uint8_t layer_num, uint8_t row, uint8_t column) {
    return layer_num == 0 ? (uint16_t)(KC_A + (row * MATRIX_COLS + column) % 26) : KC_TRNS;
}
