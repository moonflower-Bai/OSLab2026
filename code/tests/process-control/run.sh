#!/bin/sh
set -eu
cd "$(dirname "$0")/../.."
test_bin=$(mktemp "${TMPDIR:-/tmp}/lab5-process-control.XXXXXX")
trap 'rm -f "$test_bin"' EXIT HUP INT TERM
"${RISCV_LINUX_CC:-riscv64-linux-gnu-gcc}" -static -O2 -std=gnu99 -fno-builtin \
 -ffunction-sections -fdata-sections -Wl,--gc-sections \
 -Itests/process-control -Ilibs -Ikern/debug -Ikern/driver -Ikern/trap -Ikern/mm \
 -Ikern/process -Ikern/schedule -Ikern/syscall \
 tests/process-control/test.c libs/hash.c libs/string.c -o "$test_bin"
"${QEMU_RISCV64:-qemu-riscv64}" "$test_bin"
"${RISCV_LINUX_CC:-riscv64-linux-gnu-gcc}" -static -O2 -std=gnu99 -fno-builtin \
 -ffunction-sections -fdata-sections -Wl,--gc-sections \
 -Ilibs -Ikern/debug -Ikern/driver -Ikern/trap -Ikern/mm -Ikern/sync \
 -Ikern/process -Ikern/schedule -Ikern/syscall \
 tests/process-control/timer.c kern/trap/trap.c libs/string.c -o "$test_bin"
"${QEMU_RISCV64:-qemu-riscv64}" "$test_bin"
