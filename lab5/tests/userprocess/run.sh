#!/bin/sh
set -eu

cd "$(dirname "$0")/../.."

CC=${RISCV_CC:-riscv64-unknown-elf-gcc}
LD=${RISCV_LD:-riscv64-unknown-elf-ld}
OBJCOPY=${RISCV_OBJCOPY:-riscv64-unknown-elf-objcopy}
QEMU=${QEMU:-qemu-system-riscv64}

tmp=$(mktemp -d "${TMPDIR:-/tmp}/lab5-userprocess-test.XXXXXX")
trap 'rm -rf "$tmp"' EXIT HUP INT TERM

CFLAGS="-mcmodel=medany -O2 -std=gnu99 -Wno-unused -fno-builtin -Wall -nostdinc"
CFLAGS="$CFLAGS -fno-stack-protector -ffunction-sections -fdata-sections -g"
# Linux-hosted RISC-V compilers may default to PIE; the kernel enters before
# paging and must not depend on a GOT.
CFLAGS="$CFLAGS -fno-pie -fno-pic"
INCLUDES="-Ilibs -Ikern/debug -Ikern/driver -Ikern/trap -Ikern/mm"
INCLUDES="$INCLUDES -Ikern/sync -Ikern/process -Ikern/schedule -Ikern/syscall"

objs=
for src in \
    kern/init/entry.S \
    tests/userprocess/test.c \
    kern/driver/console.c \
    kern/driver/dtb.c \
    kern/driver/intr.c \
    kern/libs/stdio.c \
    kern/mm/default_pmm.c \
    kern/mm/kmalloc.c \
    kern/mm/pmm.c \
    kern/mm/vmm.c \
    kern/process/entry.S \
    kern/process/switch.S \
    kern/trap/trapentry.S \
    kern/schedule/sched.c \
    libs/hash.c \
    libs/printfmt.c \
    libs/string.c
do
    obj="$tmp/$(echo "$src" | tr '/' '_').o"
    "$CC" $CFLAGS $INCLUDES -c "$src" -o "$obj"
    objs="$objs $obj"
done

"$LD" -m elf64lriscv -nostdlib --gc-sections -T tools/kernel.ld \
    -o "$tmp/test.elf" $objs
"$OBJCOPY" "$tmp/test.elf" --strip-all -O binary "$tmp/test.img"

set +e
if command -v timeout >/dev/null 2>&1; then
    timeout -s KILL 20 "$QEMU" -machine virt -nographic -bios default \
        -m 128M -kernel "$tmp/test.img" >"$tmp/qemu.log" 2>&1
else
    "$QEMU" -machine virt -nographic -bios default \
        -m 128M -kernel "$tmp/test.img" >"$tmp/qemu.log" 2>&1
fi
set -e

cat "$tmp/qemu.log"
grep -q "M2 USER MODE PASS" "$tmp/qemu.log"
