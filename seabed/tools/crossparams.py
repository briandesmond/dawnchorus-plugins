#!/usr/bin/env python3
"""A control both products have works the same in both (audit, 2026-12-18).

    crossparams.py PARAMDUMP BINARY_A BINARY_B

Swell's Rate and Hits were continuous where Shoal's were stepped, its
percents were 0..1 where Shoal's were 0..100, and its Shift said "+3" where
Shoal's said "+3 steps". A host shows those differences to anyone who owns
both. This reads both tables the way a host does (paramdump) and compares
every parameter with the same name: range, stepping, the enum flag, and the
text at its minimum, middle and maximum. Defaults may differ: Shoal is drums
at 1/16, Swell a melody at 1/8. A lane parameter counts once (lane 1).
"""
import subprocess, sys

FIELDS = ("min", "max", "default", "stepped", "enum", "text@min", "text@mid", "text@max")
COMPARED = ("min", "max", "stepped", "enum", "text@min", "text@mid", "text@max")


def table(dump, binary):
    out = subprocess.run([dump, binary], capture_output=True, text=True)
    if out.returncode != 0:
        sys.exit("  FAIL  could not read the parameters of %s: %s" % (binary, out.stderr.strip()))
    rows = {}
    for line in out.stdout.splitlines():
        f = line.split("\t")
        if len(f) != 1 + len(FIELDS):
            continue
        rows.setdefault(f[0], dict(zip(FIELDS, f[1:])))   # first occurrence: lane 1
    return rows


def main():
    if len(sys.argv) != 4:
        sys.exit(__doc__)
    dump, a, b = sys.argv[1:]
    ta, tb = table(dump, a), table(dump, b)
    shared = sorted(set(ta) & set(tb))
    bad = []
    for name in shared:
        for k in COMPARED:
            if ta[name][k] != tb[name][k]:
                bad.append("%s %s: %s vs %s" % (name, k, ta[name][k], tb[name][k]))
    if bad:
        print("  FAIL  controls both products have differ:")
        for line in bad:
            print("          " + line)
        return 1
    print("  OK    %d controls both products have work the same in both (%s)" %
          (len(shared), ", ".join(shared)))
    return 0


if __name__ == "__main__":
    sys.exit(main())
