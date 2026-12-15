// Fuzz QMK's wear-leveling layer (quantum/wear_leveling/wear_leveling.c): the write log is replayed
// from flash at init, so the flash contents are untrusted (corrupted/partially written/hostile).
// Input: the first WEAR_LEVELING_BACKING_SIZE bytes are the backing flash; the rest is a stream
// of ops: [op][addr lo][addr hi][len][data...] driving write/read/erase/init.
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <stdbool.h>
#include "wear_leveling.h"
#include "wear_leveling_internal.h"

static uint8_t flash[WEAR_LEVELING_BACKING_SIZE];
static bool    unlocked;

// RAM-backed driver implementing the backing-store contract (wear_leveling_internal.h). The
// contract (and upstream's mock, tests/backing_mocks.cpp:119, which fails the test the same way)
// requires aligned, in-bounds addresses and an unlocked store for writes, so a violation by
// wear_leveling.c is a library bug and aborts. Known case: log playback of a MULTIBYTE entry
// (wear_leveling.c:513) reads its second word past the end of the store when the entry's first word
// is the last one in the log, so check() aborts with this frame on top; the defect is in wear_leveling.c.
static void check(uint32_t address) {
    if (address % BACKING_STORE_WRITE_SIZE || address + BACKING_STORE_WRITE_SIZE > WEAR_LEVELING_BACKING_SIZE) abort();
}
bool backing_store_init(void) {
    return true;
}
bool backing_store_unlock(void) {
    unlocked = true;
    return true;
}
bool backing_store_erase(void) {
    memset(flash, 0, sizeof(flash));
    return true;
}
bool backing_store_write(uint32_t address, backing_store_int_t value) {
    check(address);
    if (!unlocked) abort();
    memcpy(flash + address, &value, sizeof(value));
    return true;
}
bool backing_store_lock(void) {
    unlocked = false;
    return true;
}
bool backing_store_read(uint32_t address, backing_store_int_t *value) {
    check(address);
    memcpy(value, flash + address, sizeof(*value));
    return true;
}

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
    if (size < WEAR_LEVELING_BACKING_SIZE) return -1;
    memcpy(flash, data, WEAR_LEVELING_BACKING_SIZE);
    unlocked = false;
    data += WEAR_LEVELING_BACKING_SIZE;
    size -= WEAR_LEVELING_BACKING_SIZE;
    uint8_t buf[WEAR_LEVELING_LOGICAL_SIZE];
    wear_leveling_init();
    while (size >= 4) {
        uint8_t  op   = data[0];
        uint32_t addr = (uint32_t)(data[1] | (data[2] << 8)) % WEAR_LEVELING_LOGICAL_SIZE;
        size_t   len  = data[3] % (WEAR_LEVELING_LOGICAL_SIZE - addr + 1);
        data += 4;
        size -= 4;
        switch (op & 3) {
            case 0:
            case 1: {
                size_t n = len < size ? len : size;
                memcpy(buf, data, n);
                memset(buf + n, 0, len - n);
                wear_leveling_write(addr, buf, len);
                data += n;
                size -= n;
                break;
            }
            case 2: wear_leveling_read(addr, buf, len); break;
            case 3: (op & 4) ? wear_leveling_erase() : wear_leveling_init(); break;
        }
    }
    return 0;
}
