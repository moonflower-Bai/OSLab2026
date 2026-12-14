#!/bin/sh
set -eu

repo_root=$(cd "$(dirname "$0")/../../.." && pwd)
tmp=$(mktemp -d "${TMPDIR:-/tmp}/lab6-init-verify.XXXXXX")
trap 'rm -rf "$tmp"' EXIT

tar -C "$repo_root/lab6" --exclude=obj --exclude=bin --exclude=.git -cf - . | tar -C "$tmp" -xf -

# Inject minimal temporary scheduling stubs ONLY into the isolated copy
# so we can verify Lab2-Lab5 prerequisites end-to-end without implementing Lab6 exercises.
cat <<'EOF' > "$tmp/kern/schedule/default_sched.c"
#include <defs.h>
#include <list.h>
#include <proc.h>
#include <assert.h>
#include <default_sched.h>

static void stub_init(struct run_queue *rq)
{
    list_init(&(rq->run_list));
    rq->proc_num = 0;
}

static void stub_enqueue(struct run_queue *rq, struct proc_struct *proc)
{
    list_add_before(&(rq->run_list), &(proc->run_link));
    proc->rq = rq;
    rq->proc_num++;
}

static void stub_dequeue(struct run_queue *rq, struct proc_struct *proc)
{
    list_del_init(&(proc->run_link));
    rq->proc_num--;
}

static struct proc_struct *stub_pick_next(struct run_queue *rq)
{
    list_entry_t *le = list_next(&(rq->run_list));
    if (le != &(rq->run_list))
    {
        return le2proc(le, run_link);
    }
    return NULL;
}

static void stub_proc_tick(struct run_queue *rq, struct proc_struct *proc)
{
    (void)rq;
    proc->need_resched = 1;
}

struct sched_class default_sched_class = {
    .name = "init_verify_stub",
    .init = stub_init,
    .enqueue = stub_enqueue,
    .dequeue = stub_dequeue,
    .pick_next = stub_pick_next,
    .proc_tick = stub_proc_tick,
};
EOF

python3 - "$tmp" <<'PY'
import sys
from pathlib import Path

root = Path(sys.argv[1])

proc_c = root / "kern/process/proc.c"
text = proc_c.read_text(encoding="utf-8")
marker = "//lab6 function1-1 YOUR CODE update alloc_proc"
assert marker in text
proc_c.write_text(
    text.replace(marker, "list_init(&proc->run_link);", 1),
    encoding="utf-8",
)

trap_c = root / "kern/trap/trap.c"
text = trap_c.read_text(encoding="utf-8")
marker = "//lab6 function1-2 YOUR CODE update interrupt_handler"
assert marker in text
trap_c.write_text(
    text.replace(marker, "if (current != NULL) sched_class_proc_tick(current);", 1),
    encoding="utf-8",
)
PY

run_case() {
    name="$1"
    target="$2"
    shift 2
    log="$tmp/${name}.log"

    if [ -n "$target" ]; then
        rm -f "$tmp/obj/kern/process/proc.o" "$tmp/bin/kernel" "$tmp/bin/ucore.img"
        make -C "$tmp" -j2 "$target" >/dev/null
    else
        make -C "$tmp" -j2 >/dev/null
    fi

    python3 - "$tmp/bin/ucore.img" "$log" <<'PY'
import subprocess
import sys

img, log = sys.argv[1], sys.argv[2]
cmd = [
    "qemu-system-riscv64",
    "-machine", "virt",
    "-nographic",
    "-bios", "default",
    "-kernel", img,
    "-monitor", "none",
    "-no-reboot",
]
try:
    proc = subprocess.run(cmd, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=15)
    out = proc.stdout.decode("utf-8", errors="replace")
except subprocess.TimeoutExpired as exc:
    out = (exc.stdout or b"").decode("utf-8", errors="replace")
with open(log, "w", encoding="utf-8") as f:
    f.write(out)
PY

    for pattern in "$@"; do
        if ! grep -Fq "$pattern" "$log"; then
            echo "[FAIL] $name missing: $pattern" >&2
            cat "$log" >&2
            exit 1
        fi
    done
    if grep -Eq "user panic at .*" "$log"; then
        echo "[FAIL] $name triggered user panic" >&2
        cat "$log" >&2
        exit 1
    fi
    echo "[PASS] $name"
}

run_case "exit" "" \
    "memory management: default_pmm_manager" \
    "check_alloc_page() succeeded!" \
    "check_pgdir() succeeded!" \
    "check_boot_pgdir() succeeded!" \
    "kmalloc_init() succeeded!" \
    "check_vma_struct() succeeded!" \
    "check_vmm() succeeded." \
    "++ setup timer interrupts" \
    'kernel_execve: pid = 2, name = "exit".' \
    "exit pass." \
    "all user-mode processes have quit." \
    "init check memory pass."

run_case "forktest" "build-forktest" \
    'kernel_execve: pid = 2, name = "forktest".' \
    "I am child 31" \
    "I am child 0" \
    "forktest pass." \
    "all user-mode processes have quit." \
    "init check memory pass."

echo "Lab6 isolated baseline verification PASSED."
