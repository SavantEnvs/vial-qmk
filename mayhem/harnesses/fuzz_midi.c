// Fuzz QMK's MIDI input parser (quantum/midi: midi_device.c state machine, midi.c callbacks,
// bytequeue, sysex_tools.c) with bytes as they arrive from the USB host.
// Input: [0] selects chunking; the rest is the MIDI byte stream fed through midi_device_input
// in chunks, each followed by midi_device_process. Sysex payloads delivered to the callback are
// run through sysex_decode/sysex_encode, as a firmware sysex handler does.
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include "midi.h"
#include "midi_device.h"
#include "sysex_tools.h"
#include "bytequeue/interrupt_setting.h"

// Host build: no interrupts to mask (interrupt_setting.c only implements AVR and ChibiOS).
interrupt_setting_t store_and_clear_interrupt(void) {
    return 0;
}
void restore_interrupt_setting(interrupt_setting_t setting) {
    (void)setting;
}

static volatile uint32_t sink;
static void cb1(MidiDevice *d, uint8_t a) {
    sink += a;
}
static void cb2(MidiDevice *d, uint8_t a, uint8_t b) {
    sink += a + b;
}
static void cb3(MidiDevice *d, uint8_t a, uint8_t b, uint8_t c) {
    sink += a + b + c;
}
static void cbv(MidiDevice *d, uint16_t n, uint8_t a, uint8_t b, uint8_t c) {
    sink += n + a + b + c;
}
static void cbsysex(MidiDevice *d, uint16_t start, uint8_t len, uint8_t *data) {
    uint8_t dec[256], enc[512];
    uint16_t n = sysex_decode(dec, data, len);
    if (n > sizeof(dec)) abort();
    uint16_t m = sysex_encode(enc, dec, n);
    sink += start + m;
}
static void cbsend(MidiDevice *d, uint16_t n, uint8_t a, uint8_t b, uint8_t c) {
    sink += n;
}

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
    if (size < 1) return 0;
    MidiDevice dev;
    midi_device_init(&dev);
    midi_device_set_send_func(&dev, cbsend);
    midi_register_cc_callback(&dev, cb3);
    midi_register_noteon_callback(&dev, cb3);
    midi_register_noteoff_callback(&dev, cb3);
    midi_register_aftertouch_callback(&dev, cb3);
    midi_register_pitchbend_callback(&dev, cb3);
    midi_register_songposition_callback(&dev, cb3);
    midi_register_progchange_callback(&dev, cb2);
    midi_register_chanpressure_callback(&dev, cb2);
    midi_register_songselect_callback(&dev, cb2);
    midi_register_tc_quarterframe_callback(&dev, cb2);
    midi_register_realtime_callback(&dev, cb1);
    midi_register_tunerequest_callback(&dev, cb1);
    midi_register_sysex_callback(&dev, cbsysex);
    if (data[0] & 0x80) midi_register_fallthrough_callback(&dev, cbv);
    if (data[0] & 0x40) midi_register_catchall_callback(&dev, cbv);
    size_t chunk = (data[0] & 0x3f) + 1;
    data++;
    size--;
    uint8_t buf[64];
    while (size > 0) {
        size_t n = size < chunk ? size : chunk;
        memcpy(buf, data, n);
        midi_device_input(&dev, (uint8_t)n, buf);
        midi_device_process(&dev);
        data += n;
        size -= n;
    }
    midi_device_process(&dev);
    return 0;
}
