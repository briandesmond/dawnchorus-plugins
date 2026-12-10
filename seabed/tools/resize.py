#!/usr/bin/env python3
"""Resize stress: the real ui.html dragged through many window sizes.

    resize.py PRODUCT_DIR

Runs seabed/tools/resize.js in headless Chrome (seabed/tools/inpage) at 1x and
2x. Fails if the chassis does not fit and centre at the expected scale, if a
second resize at the same size moves anything, or if a size lays out
differently depending on the size before it. Exit 77 (skipped) without Chrome,
unless HARNESS_REQUIRE_BROWSER=1.
"""
import json, os, subprocess, sys

HERE = os.path.dirname(os.path.abspath(__file__))

# Design size, half, double, and the awkward ones: a corner drag off the
# aspect diagonal, odd pixels, very wide, very tall.
SIZES = [[960, 480], [480, 240], [1920, 960], [1233, 517], [1234, 518],
         [700, 900], [2400, 500], [961, 481], [959, 479], [1500, 700],
         [800, 333], [1111, 777], [640, 1000], [1700, 1200]]


def main():
    if len(sys.argv) != 2:
        print(__doc__.strip().splitlines()[2], file=sys.stderr)
        return 2
    ui = os.path.join(sys.argv[1], "ui", "ui.html")
    fails = 0
    for scale in ("1", "2"):
        run = subprocess.run([sys.executable, os.path.join(HERE, "inpage"), ui,
                              os.path.join(HERE, "resize.js"), "--scale", scale,
                              "--size", "2600x1400"],
                             input=json.dumps({"sizes": SIZES}),
                             capture_output=True, text=True)
        if run.returncode == 77:
            print("  SKIPPED  no Chrome")
            return 0
        out = run.stdout.strip()
        if run.returncode != 0 or not out.startswith("OK"):
            fails += 1
            print("  FAIL %sx  window resizing" % scale)
            for line in (out or run.stderr.strip()).splitlines()[:20]:
                print("       " + line)
        else:
            print("  ok   %sx  %s resizes: fits, centred, settles, same however reached"
                  % (scale, out.split()[1]))
    print()
    print(("FAIL  %d of 2 scales failed" % fails) if fails else "OK  2 checks, 0 failed")
    return 1 if fails else 0


if __name__ == "__main__":
    sys.exit(main())
