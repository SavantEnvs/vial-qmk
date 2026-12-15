#!/usr/bin/env bash
# mayhem/build.sh — build the vial-qmk fuzz harnesses and the upstream unit tests used as the oracle.
#
# QMK's own build (make / the `qmk` Python CLI) targets MCU firmware and needs git submodules, so the
# host-buildable quantum sources are compiled directly here, on QMK's own host "test" platform
# (platforms/test), exactly as upstream's googletest unit tests do.
set -euo pipefail
[ -n "${SOURCE_DATE_EPOCH:-}" ] || unset SOURCE_DATE_EPOCH
: "${SANITIZER_FLAGS=-fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer}"
: "${DEBUG_FLAGS:=-g -gdwarf-3}"
: "${CC:=clang}" ; : "${CXX:=clang++}" ; : "${LIB_FUZZING_ENGINE:=-fsanitize=fuzzer}"
: "${STANDALONE_FUZZ_MAIN:=/opt/mayhem/StandaloneFuzzTargetMain.c}"
: "${MAYHEM_JOBS:=$(nproc)}"
: "${COVERAGE_FLAGS=}"
: "${SRC:=/mayhem}"
cd "$SRC"

OUT="$SRC/mayhem/out"          # build tree (gitignored by mayhem/.gitignore)
rm -rf "$OUT"; mkdir -p "$OUT/obj"

# Coverage instrumentation for the fuzzed project code (libFuzzer runtime is linked separately).
FUZZ_CFLAGS="$SANITIZER_FLAGS $DEBUG_FLAGS -fsanitize=fuzzer-no-link -O1 -std=gnu11"
$CXX $SANITIZER_FLAGS $DEBUG_FLAGS -c mayhem/lsan_off.cc -o "$OUT/lsan_off.o"
$CC $SANITIZER_FLAGS $DEBUG_FLAGS -c "$STANDALONE_FUZZ_MAIN" -o "$OUT/standalone_main.o"

# link_fuzzer <name> <objs...> : libFuzzer binary + run-once standalone reproducer in /mayhem
link_fuzzer() {
  local name="$1"; shift
  $CXX $SANITIZER_FLAGS $DEBUG_FLAGS $LIB_FUZZING_ENGINE "$@" "$OUT/lsan_off.o" -lm -o "$SRC/$name"
  $CXX $SANITIZER_FLAGS $DEBUG_FLAGS -fsanitize=fuzzer-no-link "$OUT/standalone_main.o" "$@" "$OUT/lsan_off.o" -lm -o "$SRC/$name-standalone"
}

# compile <objdir> <flags...> -- <sources...>
compile() {
  local dir="$1"; shift; local flags=()
  while [ "$1" != "--" ]; do flags+=("$1"); shift; done; shift
  mkdir -p "$dir"
  local pids=() objs=()
  for s in "$@"; do
    local o="$dir/$(echo "$s" | tr '/' '_' ).o"
    $CC "${flags[@]}" -c "$s" -o "$o" & pids+=($!)
    objs+=("$o")
    if [ "${#pids[@]}" -ge "$MAYHEM_JOBS" ]; then wait "${pids[0]}"; pids=("${pids[@]:1}"); fi
  done
  for p in "${pids[@]}"; do wait "$p"; done
  COMPILED=("${objs[@]}")
}

# ---- Quantum Painter (QGF images, QFF fonts, drawing primitives) on surface framebuffers ----
QP_INC=(-include mayhem/include/config.h -Imayhem/include -Iquantum -Iquantum/painter -Iquantum/unicode
  -Iquantum/logging -Iquantum/keymap_extras -Iquantum/process_keycode -Iquantum/send_string -Iquantum/nvm -Iquantum/sequencer -Iquantum/audio -Iquantum/bootmagic
  -Iplatforms -Iplatforms/test -Iplatforms/test/drivers -Itmk_core/protocol -Idrivers
  -Idrivers/painter/generic -Idrivers/painter/comms -Imayhem/harnesses)
QP_DEFS=(-DQUANTUM_PAINTER_ENABLE -DQUANTUM_PAINTER_ANIMATIONS_ENABLE -DQUANTUM_PAINTER_SURFACE_ENABLE -DQUANTUM_PAINTER_DUMMY_COMMS_ENABLE
  -DDEFERRED_EXEC_ENABLE -DSURFACE_NUM_DEVICES=2 -DQUANTUM_PAINTER_SUPPORTS_256_PALETTE=1
  -DQUANTUM_PAINTER_SUPPORTS_NATIVE_COLORS=1 -DPROTOCOL_TEST)
QP_SRC=(quantum/painter/qp.c quantum/painter/qp_comms.c quantum/painter/qp_internal.c quantum/painter/qp_stream.c quantum/painter/qgf.c
  quantum/painter/qff.c quantum/painter/qp_draw_core.c quantum/painter/qp_draw_codec.c
  quantum/painter/qp_draw_circle.c quantum/painter/qp_draw_ellipse.c quantum/painter/qp_draw_image.c
  quantum/painter/qp_draw_text.c drivers/painter/generic/qp_surface_common.c
  drivers/painter/generic/qp_surface_rgb565.c drivers/painter/generic/qp_surface_mono1bpp.c drivers/painter/comms/qp_comms_dummy.c
  quantum/unicode/utf8.c quantum/color.c quantum/deferred_exec.c platforms/test/timer.c)
# qp_draw_circle.c's midpoint algorithm left-shifts its (negative) error term on every circle:
# benign, but it would make every circle input a UBSan abort, so only that check is relaxed here.
# qff.c also loads the descriptor's `has_ascii_table`/`has_unicode_table` file bytes straight into a C
# bool; UBSan's bool check would stop every font input with a non-0/1 byte there, so it is relaxed too.
QP_RELAX=(-fno-sanitize=shift-base,bool)
compile "$OUT/obj/qp" $FUZZ_CFLAGS "${QP_RELAX[@]}" "${QP_INC[@]}" "${QP_DEFS[@]}" -- "${QP_SRC[@]}"
QP_OBJS=("${COMPILED[@]}")
for h in qp_image qp_font qp_draw; do
  compile "$OUT/obj/h_$h" $FUZZ_CFLAGS "${QP_INC[@]}" "${QP_DEFS[@]}" -- "mayhem/harnesses/fuzz_$h.c"
  link_fuzzer "fuzz_$h" "${COMPILED[@]}" "${QP_OBJS[@]}"
done

# ---- MIDI input parser (bytes from the USB host) ----
MIDI_INC=(-Iquantum/midi -Iquantum -Iplatforms -Iplatforms/test)
compile "$OUT/obj/midi" $FUZZ_CFLAGS "${MIDI_INC[@]}" -- quantum/midi/midi.c quantum/midi/midi_device.c \
  quantum/midi/sysex_tools.c quantum/midi/bytequeue/bytequeue.c mayhem/harnesses/fuzz_midi.c
link_fuzzer fuzz_midi "${COMPILED[@]}"

# ---- Wear-leveling log replay over a fuzzed flash image ----
WL_DEFS=(-DBACKING_STORE_WRITE_SIZE=2 -DWEAR_LEVELING_BACKING_SIZE=512 -DWEAR_LEVELING_LOGICAL_SIZE=128)
WL_INC=(-Ilib/fnv -Iquantum/wear_leveling -Iquantum -Iplatforms -Iplatforms/test)
compile "$OUT/obj/wl" $FUZZ_CFLAGS "${WL_DEFS[@]}" "${WL_INC[@]}" -- lib/fnv/hash_32a.c lib/fnv/hash_64a.c \
  quantum/wear_leveling/wear_leveling.c mayhem/harnesses/fuzz_wear_leveling.c
link_fuzzer fuzz_wear_leveling "${COMPILED[@]}"

# ---- VIA/Vial raw-HID configuration protocol (packets from the USB host) ----
# Feature defines are those builddefs/build_vial.mk + the VIA/dynamic-keymap rules set for a Vial
# keyboard; the EEPROM is the test platform's RAM EEPROM (platforms/test/eeprom.c), sized up so the
# dynamic keymap + macro + Vial areas fit. vial_generated_keyboard_definition.h is generated from a
# small committed vial.json with upstream's own generator, as the make build does.
VIA_GEN="$OUT/via_gen"; mkdir -p "$VIA_GEN"
python3 util/vial_generate_definition.py mayhem/via/vial.json "$VIA_GEN/vial_generated_keyboard_definition.h"
VIA_DEFS=(-DVIA_ENABLE -DRAW_ENABLE -DDYNAMIC_KEYMAP_ENABLE -DVIAL_ENABLE -DNO_DEBUG -DCAPS_WORD_INVERT_ON_SHIFT
  -DTAP_DANCE_ENABLE -DTAPPING_TERM_PER_KEY -DCOMBO_ENABLE -DKEY_OVERRIDE_ENABLE -DCAPS_WORD_ENABLE
  -DLAYER_LOCK_ENABLE -DREPEAT_KEY_ENABLE -DAUTO_SHIFT_ENABLE -DQMK_SETTINGS -DAUTO_SHIFT_NO_SETUP
  -DAUTO_SHIFT_REPEAT_PER_KEY -DAUTO_SHIFT_NO_AUTO_REPEAT_PER_KEY -DPERMISSIVE_HOLD_PER_KEY
  -DHOLD_ON_OTHER_KEY_PRESS_PER_KEY -DQUICK_TAP_TERM_PER_KEY -DRETRO_TAPPING_PER_KEY -DCOMBO_TERM_PER_COMBO
  -DCHORDAL_HOLD -DFLOW_TAP_TERM=321 -DMOUSEKEY_ENABLE -DEXTRAKEY_ENABLE -DMAGIC_ENABLE -DPROTOCOL_TEST
  -DEEPROM_TEST_HARNESS -DEEPROM_CUSTOM -DEEPROM_SIZE=8192)
VIA_INC=(-include mayhem/include/via/config.h -Imayhem/include/via -I"$VIA_GEN" -I. -Iquantum
  -Iquantum/keymap_extras -Iquantum/logging -Iquantum/process_keycode -Iquantum/send_string -Iquantum/nvm
  -Iquantum/sequencer -Iquantum/audio -Iquantum/bootmagic -Iquantum/unicode -Iplatforms -Iplatforms/test
  -Iplatforms/test/drivers -Itmk_core/protocol -Idrivers -Idrivers/eeprom -Iquantum/painter)
compile "$OUT/obj/via" $FUZZ_CFLAGS "${VIA_DEFS[@]}" "${VIA_INC[@]}" -- quantum/via.c quantum/vial.c \
  quantum/dynamic_keymap.c quantum/qmk_settings.c quantum/eeconfig.c quantum/nvm/eeprom/nvm_via.c \
  quantum/nvm/eeprom/nvm_eeconfig.c quantum/nvm/eeprom/nvm_dynamic_keymap.c platforms/test/eeprom.c \
  quantum/bitwise.c platforms/test/timer.c platforms/timer.c quantum/send_string/send_string.c \
  mayhem/harnesses/via_env_stubs.c mayhem/harnesses/fuzz_via_raw_hid.c
link_fuzzer fuzz_via_raw_hid "${COMPILED[@]}"

# ---- Oracle: upstream's own full test suite, i.e. what `make test:all` builds: every unit test that
# builddefs/testlist.mk registers (debounce, encoder, os_detection, sequencer, wear_leveling,
# eeprom_legacy_emulated_flash) plus every tests/**/test.mk keyboard-behaviour suite, compiled with
# upstream's own builddefs/build_test.mk and normal flags (gcc, platforms/test). The top-level Makefile
# only adds a `qmk` CLI check and git-submodule syncing around that, so build_test.mk is invoked per test
# with the same variables it passes. The lib/googletest and lib/printf submodules are not checked out in
# the fork: the Dockerfile caches them at their pinned commits under /opt/toolchains/deps, and LIB_PATH
# points at an overlay of lib/ that adds them. ----
TEST_OUT="$OUT/tests"; QMK_BUILD="$OUT/qmk_build"; LIB_OVERLAY="$OUT/lib"
mkdir -p "$TEST_OUT" "$QMK_BUILD" "$LIB_OVERLAY"
: "${QMK_GTEST_DIR:=/opt/toolchains/deps/googletest-e2239ee6/src}"
: "${QMK_PRINTF_DIR:=/opt/toolchains/deps/printf-c2e3b4e1/src}"
for d in "$QMK_GTEST_DIR/googletest/src/gtest-all.cc" "$QMK_PRINTF_DIR/src/printf/printf.c"; do
  [ -f "$d" ] || { echo "missing cached submodule source $d (see mayhem/Dockerfile)" >&2; exit 1; }
done
for e in lib/*; do [ -e "$LIB_OVERLAY/${e#lib/}" ] || ln -s "$SRC/$e" "$LIB_OVERLAY/"; done
rm -f "$LIB_OVERLAY/googletest" "$LIB_OVERLAY/printf"
ln -s "$QMK_GTEST_DIR" "$LIB_OVERLAY/googletest"; ln -s "$QMK_PRINTF_DIR" "$LIB_OVERLAY/printf"
# Test list exactly as builddefs/testlist.mk computes it (FULL_TESTS = the tests/**/test.mk suites).
# SRC is this script's env var, but QMK's makefiles append to a make variable of the same name: unset it.
QMK_MAKE=(env -u SRC make -r -R)
LIST_MK=$'ROOT_DIR := ./\ninclude paths.mk\ninclude $(BUILDDEFS_PATH)/testlist.mk\nlist:\n\t@echo $(TEST_LIST)\nfull:\n\t@echo $(FULL_TESTS)\n'
TEST_LIST=$("${QMK_MAKE[@]}" -s -f - list <<<"$LIST_MK")
FULL_TESTS=$("${QMK_MAKE[@]}" -s -f - full <<<"$LIST_MK")
QMK_VARS=(LIB_PATH="$LIB_OVERLAY" BUILD_DIR="$QMK_BUILD" SILENT=false COLOR=false)
if [ -n "$COVERAGE_FLAGS" ]; then QMK_VARS+=(CC=clang EXTRAFLAGS="$COVERAGE_FLAGS" EXTRALDFLAGS="$COVERAGE_FLAGS"); fi
: > "$TEST_OUT/tests.list"
build_qmk_test() {   # <test path from TEST_LIST>; mirrors the top-level Makefile's BUILD_TEST
  local t="$1" name full
  name=$(basename "$t"); full=${t#./tests/}; full=${full//\//_}
  if "${QMK_MAKE[@]}" -f builddefs/build_test.mk TEST="$name" TEST_OUTPUT="$full" TEST_PATH="$t" \
       FULL_TESTS="$FULL_TESTS" "${QMK_VARS[@]}" > "$TEST_OUT/$full.build.log" 2>&1; then
    cp "$QMK_BUILD/test/$full.elf" "$TEST_OUT/$full"
  else
    echo "FAILED to build upstream test $full:" >&2; tail -30 "$TEST_OUT/$full.build.log" >&2; return 1
  fi
}
set -- $TEST_LIST
[ "$#" -gt 0 ] || { echo "upstream test list is empty" >&2; exit 1; }
for t in "$@"; do n=${t#./tests/}; echo "${n//\//_}" >> "$TEST_OUT/tests.list"; done
# The first build also compiles the shared gtest objects; the rest then build in parallel.
build_qmk_test "$1"; shift
pids=()
for t in "$@"; do
  build_qmk_test "$t" & pids+=($!)
  while [ "$(jobs -rp | wc -l)" -ge "$MAYHEM_JOBS" ]; do wait -n || true; done
done
for p in "${pids[@]}"; do wait "$p" 2>/dev/null || true; done
fail=0
for t in $(cat "$TEST_OUT/tests.list"); do [ -x "$TEST_OUT/$t" ] || { echo "upstream test $t was not built" >&2; fail=1; }; done
[ "$fail" -eq 0 ]
