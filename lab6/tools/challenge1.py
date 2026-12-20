"""Build isolated kernels and summarize the virtual-clock traces."""
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path


def run(policy, qemu):
    with tempfile.TemporaryDirectory(prefix="lab6-c1-") as tmp:
        root = Path(tmp)
        for directory in ("kern", "user", "libs", "tools"):
            shutil.copytree(directory, root / directory)
        shutil.copy("Makefile", root)
        shutil.copy("tools/challenge1.c", root / "kern/schedule")
        build = subprocess.run(["make", "-j4", "SCHED=" + policy, "DEFS=-DCHALLENGE1"],
                               cwd=root, capture_output=True, text=True)
        if build.returncode:
            raise RuntimeError(build.stderr)
        boot = subprocess.run([qemu, "-machine", "virt", "-nographic", "-bios", "default",
                               "-kernel", "bin/ucore.img"], cwd=root, timeout=20,
                              stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                              text=True, errors="replace")
        if boot.returncode or "CHALLENGE1 PASS" not in boot.stdout:
            raise RuntimeError(boot.stdout[-2000:])
        return boot.stdout.splitlines()


def summarize(policy, lines):
    expected = {"rr": "RR_scheduler 123", "fcfs": "FCFS 123",
                "priority": "Priority 213", "sjf": "SJF 321"}
    assert "THREADS " + expected[policy] in lines
    rounds = []
    predictions = [5 * 256] * 3
    for line in lines:
        if line.startswith("THREADS "):
            print(line)
        elif line.startswith("ROUND "):
            _, test, number, elapsed, switches, order = line.split()
            rounds.append((int(test), int(number), int(elapsed), int(switches), int(order), []))
        elif line.startswith("JOB "):
            rounds[-1][-1].append(tuple(map(int, line.split()[1:])))
    assert [(t, r) for t, r, *_ in rounds] == ([(i, 1) for i in range(1, 5)] +
                                               [(5, i) for i in range(1, 7)])
    for test, number, elapsed, switches, order, jobs in rounds:
        n = len(jobs)
        assert n == [3, 6, 6, 12, 3][test - 1]
        assert elapsed == sum(j[1] for j in jobs)
        assert switches >= n - 1
        if policy != "rr":
            assert switches == n - 1
        if test == 4:
            assert switches == (23 if policy == "rr" else 11)
        if test == 3:
            assert jobs[0][2] == (10 if policy == "priority" else 0)
        if test in (1, 5):
            assert order == (321 if policy == "sjf" and number > 1 else 123)
        if test == 5 and policy == "sjf":
            predictions = [(p + b * 256) // 2 for p, b in zip(predictions, (10, 4, 2))]
            assert [j[4] for j in jobs] == predictions
            print("  SJF", number, order, [p / 256 for p in predictions])
        wait = turnaround = response = 0
        shares = []
        for arrival, duration, first, finish, _ in jobs:
            assert arrival <= first <= finish - duration and finish <= elapsed
            turnaround += finish - arrival
            wait += finish - arrival - duration
            response += first - arrival
            shares.append(duration / (finish - arrival))
        fairness = sum(shares)**2 / (n * sum(x*x for x in shares))
        print(f"{policy:8} {test}.{number} {wait/n:6.2f} {turnaround/n:6.2f} "
              f"{response/n:6.2f} {n/elapsed:.4f} {switches:3} {fairness:.3f}")


if __name__ == "__main__":
    if not __debug__:
        sys.exit("Enable Python assertions for challenge1")
    print("policy  case   wait   turn   resp  jobs/tick switches Jain")
    for name in ("rr", "fcfs", "sjf", "priority"):
        summarize(name, run(name, sys.argv[1]))
    print("Challenge 1 PASS")
