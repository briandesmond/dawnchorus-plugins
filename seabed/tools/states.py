#!/usr/bin/env python3
"""Text and box size hold across states: no control's text changes size, and
no control changes size or moves, when hovered, pressed or selected.

    states.py PRODUCT_DIR

Runs seabed/tools/states.js in the real ui.html (headless Chrome, via
seabed/tools/inpage) for every screenshot scene in PRODUCT_DIR/tools/snap.js,
each as loaded and with every on/off button flipped. Exit 77 (skipped)
without Chrome, unless HARNESS_REQUIRE_BROWSER=1.
"""
import json, os, re, subprocess, sys, tempfile

HERE = os.path.dirname(os.path.abspath(__file__))


def main():
    if len(sys.argv) != 2:
        print(__doc__.strip().splitlines()[3], file=sys.stderr)
        return 2
    product = sys.argv[1]
    ui = os.path.join(product, "ui", "ui.html")
    snap = os.path.join(product, "tools", "snap.js")
    scenes, prelude = ["default"], ""
    if os.path.exists(snap):
        prelude = open(snap, encoding="utf-8").read()
        scenes = re.findall(r"^\s*(\w+):\s*function\s*\(", prelude, re.M) or scenes
    fd, script = tempfile.mkstemp(suffix=".js")
    with os.fdopen(fd, "w", encoding="utf-8") as f:
        f.write(prelude + "\n" + open(os.path.join(HERE, "states.js"), encoding="utf-8").read())
    checks = fails = 0
    try:
        for scene in scenes:
            for flip in (False, True):
                checks += 1
                what = scene + (", toggles flipped" if flip else "")
                run = subprocess.run([sys.executable, os.path.join(HERE, "inpage"), ui, script,
                                      "--size", "960x480"],
                                     input=json.dumps({"scene": scene, "flip": flip}),
                                     capture_output=True, text=True)
                if run.returncode == 77:
                    print("  SKIPPED  no Chrome")
                    return 0
                out = run.stdout.strip()
                if run.returncode != 0 or not out.startswith("OK"):
                    fails += 1
                    print("  FAIL %s" % what)
                    for line in (out or run.stderr.strip()).splitlines()[1:61]:
                        print("       " + line)
                else:
                    print("  ok   %-34s %s controls hold their size"
                          % (what, out.split()[1]))
    finally:
        os.unlink(script)
    print()
    print(("FAIL  %d of %d checks failed" % (fails, checks)) if fails
          else "OK  %d checks, 0 failed" % checks)
    return 1 if fails else 0


if __name__ == "__main__":
    sys.exit(main())
