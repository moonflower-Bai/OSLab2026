"""Boot a temporary kernel with policy checks and the unmodified priority program."""
from pathlib import Path
import re
import shutil
import subprocess
import sys
import tempfile


def boot(policy, qemu):
    with tempfile.TemporaryDirectory(prefix="lab6-weighted-") as tmp:
        root = Path(tmp)
        for name in ("kern", "tools", "libs", "user"):
            shutil.copytree(name, root / name)
        shutil.copy("Makefile", root)
        shutil.copy(f"tools/check_{policy}.c", root / "kern/schedule")
        init = root / "kern/init/init.c"
        hook = "    sched_init();"
        if init.read_text().count(hook) != 1:
            raise RuntimeError("Cannot locate sched_init()")
        init.write_text(init.read_text().replace(
            hook, hook + "\n    extern void check_policy(void);\n    check_policy();"))
        build = subprocess.run(["make", "-j4", "build-priority", "SCHED=" + policy],
                               cwd=root, capture_output=True, text=True)
        if build.returncode:
            raise RuntimeError(build.stderr)
        # The stock init process panics after its final memory check.
        try:
            log = subprocess.run([qemu, "-machine", "virt", "-nographic", "-bios", "default",
                                  "-kernel", "bin/ucore.img"], cwd=root, timeout=8, stdin=subprocess.DEVNULL,
                                 stdout=subprocess.PIPE, stderr=subprocess.STDOUT).stdout
        except subprocess.TimeoutExpired as exc:
            log = exc.stdout or b""
        return log.decode(errors="replace")


def check(policy, log):
    markers = ("sched class: " + policy + "_scheduler", policy + " checks PASS",
               "all user-mode processes have quit.", "init check memory pass.")
    counts = [int(v) for v in re.findall(r"main: pid \d+, acc (\d+),", log)]
    if (not all(m in log for m in markers) or len(counts) != 5 or min(counts) == 0
            or "user panic" in log or "kernel panic" in log.split(markers[-1])[0]):
        raise RuntimeError(log[-2400:])
    for line in log.splitlines():
        if line.startswith(("sched class:", policy + " checks", "main: pid", "sched result:")):
            print(line)
    shares = [v / sum(counts) for v in counts]
    print("CPU work shares:", " ".join(f"{s:.1%}" for s in shares))
    # Account for the initial slice, timer granularity and host variation.
    if any(abs(s - w / 15) > 0.08 for w, s in enumerate(shares, 1)):
        raise RuntimeError("priority workload outside 8 percentage point tolerance")


if __name__ == "__main__":
    name, emulator = sys.argv[1:]
    check(name, boot(name, emulator))
