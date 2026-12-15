// Seed generator for fuzz_wear_leveling (not part of the build): it drives wear_leveling.c through
// the harness's RAM backing store, so each seed starts with a real flash image whose consolidated-area
// hash is valid, followed by an op stream. Each image is checked to replay to the same logical data.
//   cc -DBACKING_STORE_WRITE_SIZE=2 -DWEAR_LEVELING_BACKING_SIZE=512 -DWEAR_LEVELING_LOGICAL_SIZE=128 \
//      -Imayhem/harnesses -Ilib/fnv -Iquantum/wear_leveling -Iquantum -Iplatforms -Iplatforms/test \
//      mayhem/fuzz_wear_leveling/gen_seeds.c lib/fnv/hash_32a.c lib/fnv/hash_64a.c \
//      quantum/wear_leveling/wear_leveling.c -o /tmp/gen && /tmp/gen mayhem/fuzz_wear_leveling/testsuite
#include <stdio.h>
#include "fuzz_wear_leveling.c"

static void emit(const char *path, const uint8_t *ops, size_t nops) {
    uint8_t before[WEAR_LEVELING_LOGICAL_SIZE], after[WEAR_LEVELING_LOGICAL_SIZE], img[sizeof(flash)];
    wear_leveling_read(0, before, sizeof before);
    memcpy(img, flash, sizeof img);
    memset(after, 0xEE, sizeof after);
    wear_leveling_init();
    wear_leveling_read(0, after, sizeof after);
    int nz = 0; for (size_t i = 0; i < sizeof after; i++) nz += after[i] != 0;
    fprintf(stderr, "%s: replay %s, %d nonzero bytes\n", path, memcmp(before, after, sizeof after) ? "MISMATCH" : "ok", nz);
    memcpy(flash, img, sizeof img);
    FILE *f = fopen(path, "wb");
    fwrite(flash, 1, sizeof(flash), f);
    fwrite(ops, 1, nops, f);
    fclose(f);
}
static void w(uint32_t a, const void *v, size_t n) {
    if (wear_leveling_write(a, v, n) == WEAR_LEVELING_FAILED) { fprintf(stderr, "write failed\n"); exit(1); }
}
static void fresh(void) { memset(flash, 0, sizeof(flash)); unlocked = false; wear_leveling_init(); }

int main(int argc, char **argv) {
    const char *dir = argv[1];
    char p[512];
    // suffix op stream: read everything, init (replay), read again, small writes, erase-free.
    const uint8_t ops[] = {2, 0, 0, 128,  3, 0, 0, 0,  2, 0, 0, 128,  0, 5, 0, 2, 0xAA, 0x55,
                           1, 80, 0, 3, 1, 2, 3,  0, 12, 0, 2, 1, 0,  3, 0, 0, 0,  2, 0, 0, 128};
    uint8_t one = 0x42, word01[2] = {1, 0}, zero2[2] = {0, 0}, multi[9] = {1,2,3,4,5,6,7,8,9};

    // 1: one entry of each log type (OPTIMIZED_64, WORD_01, MULTIBYTE) in the write log
    fresh(); w(3, &one, 1); w(10, word01, 2); w(20, zero2, 2); w(70, &one, 1); w(100, multi, 5); w(60, multi, 9);
    snprintf(p, sizeof p, "%s/log_mixed", dir); emit(p, ops, sizeof ops);
    // 2: only multibyte entries, of every length
    fresh(); for (int i = 1; i <= 9; i++) w(64 + 6 * i % 60, multi, i % 6 + 1);
    snprintf(p, sizeof p, "%s/log_multibyte", dir); emit(p, ops, sizeof ops);
    // 3: log filled until it consolidated, then a few more entries
    fresh(); for (int i = 0; i < 80; i++) { uint8_t b[4] = {i, i + 1, i + 2, i + 3}; w((i * 7) % 124, b, 1 + i % 4); }
    snprintf(p, sizeof p, "%s/log_consolidated", dir); emit(p, ops, sizeof ops);
    // 4: whole logical area written at once (multibyte runs), then overwrites at low addresses
    fresh(); { uint8_t all[128]; for (int i = 0; i < 128; i++) all[i] = i * 3; w(0, all, 128); }
    w(0, word01, 2); w(1, &one, 1); w(126, zero2, 2);
    snprintf(p, sizeof p, "%s/log_full_area", dir); emit(p, ops, sizeof ops);
    // 5: consolidated area only (empty write log) after an erase + one write
    fresh(); w(40, multi, 9); wear_leveling_erase(); w(5, &one, 1);
    snprintf(p, sizeof p, "%s/after_erase", dir); emit(p, ops, sizeof ops);
    return 0;
}
