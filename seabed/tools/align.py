#!/usr/bin/env python3
"""Every note sits on the grid, at every window size, at 1x and 2x.

    align.py PRODUCT_DIR

Runs seabed/tools/align.js inside PRODUCT_DIR/ui/ui.html (headless Chrome, via
inpage) at a spread of window sizes and pixel densities, with a few settings
that move notes (Length, Hits, flams), and fails if any note edge is off its
grid line by more than 0.15 of a device pixel. Exit 0 with SKIP when there is
no Chrome, unless HARNESS_REQUIRE_BROWSER=1.
"""
import json, os, subprocess, sys

HERE = os.path.dirname(os.path.abspath(__file__))
SIZES = ["960x600", "1100x800", "1280x720", "1440x900", "1920x1080"]
SCALES = ["1", "2"]

# Swell: (param id, value). 5 Note Length, 4 Hits (share of 32), 11 Humanize, 16 Swing.
SWELL = [
    {"set": [[11, 0], [16, 0]]},
    {"set": [[5, 2.0], [4, 12 / 32]]},
    {"set": [[5, 0.75], [4, 1.0]]},
    {"set": [[5, 0.25], [4, 20 / 32]]},
]
# Shoal: (lane, LaneParam index, value). 3 Hits, 6 Flam Count, 15 Flam Timing.
SHOAL = [
    {"set": []},
    {"set": [[0, 3, 8], [0, 6, 50], [0, 15, 100]], "half": True},
    {"set": [[0, 3, 12], [0, 6, 50], [0, 15, 0]]},
    {"set": [[0, 3, 16], [0, 6, 25], [0, 15, 50]]},
]


def main():
    if len(sys.argv) != 2:
        print(__doc__.strip().splitlines()[2])
        return 2
    page = os.path.join(sys.argv[1], "ui", "ui.html")
    name = os.path.basename(os.path.abspath(sys.argv[1])).capitalize()
    data = json.dumps({"swell": SWELL, "shoal": SHOAL})
    checked, bad = 0, []
    for size in SIZES:
        for scale in SCALES:
            run = subprocess.run([sys.executable, os.path.join(HERE, "inpage"), page,
                                  os.path.join(HERE, "align.js"), "--size", size, "--scale", scale],
                                 input=data, capture_output=True, text=True)
            if run.returncode == 77:
                print("  SKIP  %s grid alignment: no Chrome on this machine" % name)
                return 0
            if run.returncode != 0:
                print("  FAIL  %s grid alignment did not run at %s @%sx: %s"
                      % (name, size, scale, (run.stderr or run.stdout).strip()[-300:]))
                return 1
            r = json.loads(run.stdout)
            checked += r["checked"]
            bad += ["%s @%sx: %s" % (size, scale, b) for b in r["bad"]]
    if bad:
        print("  FAIL  %s grid alignment: %d of %d note edges off the grid" % (name, len(bad), checked))
        for b in bad[:12]:
            print("        " + b)
        return 1
    print("  OK    %s grid alignment: %d note edges on the grid, %d sizes at 1x and 2x"
          % (name, checked, len(SIZES)))
    return 0


if __name__ == "__main__":
    sys.exit(main())
