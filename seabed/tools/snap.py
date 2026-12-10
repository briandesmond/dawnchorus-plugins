#!/usr/bin/env python3
"""Editor screenshots: the real ui.html, compared with approved pictures.

    snap.py PRODUCT_DIR             compare every scene with its reference
    snap.py PRODUCT_DIR --update    accept what this build draws (ASK FIRST)

Scenes come from PRODUCT_DIR/tools/snap.js, which defines SCENES = { name:
function(){...} }: each sets the page up (parameters, playhead, a menu open).
Each is drawn in headless Chrome at the design size, 2x, and compared pixel by
pixel with tools/snapshots/<platform>/<name>.png. Fonts render differently
per OS, so each platform keeps its own pictures; CI is darwin.

A scene with no reference yet is written to snapshots/<platform>/new/ and
reported, not failed. A scene that differs is written there too, with a
-diff.png marking the changed pixels in red, and fails. Never accept new
pictures (--update) without asking Brian first: the point of the test is that
the interface changes only when someone meant it to.

Without Chrome it says SKIPPED and passes, unless HARNESS_REQUIRE_BROWSER=1
(CI sets it), when it fails.
"""
import os, shutil, struct, subprocess, sys, tempfile, zlib

HERE = os.path.dirname(os.path.abspath(__file__))
sys.dont_write_bytecode = True   # loading inpage must not leave a __pycache__
W, H, SCALE = 960, 480, 2
TOL = 40            # a channel may differ this much (antialiasing) ...
MAX_PIXELS = 20     # ... and this many pixels may differ at all


def find_chrome():
    import importlib.machinery, importlib.util
    loader = importlib.machinery.SourceFileLoader("inpage", os.path.join(HERE, "inpage"))
    spec = importlib.util.spec_from_loader("inpage", loader)
    mod = importlib.util.module_from_spec(spec)
    loader.exec_module(mod)
    return mod.find_chrome()


# ---- PNG, just enough: 8-bit RGB / RGBA, not interlaced (what Chrome writes) --
def png_read(path):
    data = open(path, "rb").read()
    if data[:8] != b"\x89PNG\r\n\x1a\n":
        raise ValueError(path + ": not a PNG")
    i, idat, w = 8, b"", 0
    while i < len(data):
        n, typ = struct.unpack(">I4s", data[i:i + 8])
        body = data[i + 8:i + 8 + n]
        if typ == b"IHDR":
            w, h, depth, ctype, _, _, inter = struct.unpack(">IIBBBBB", body)
            if depth != 8 or ctype not in (2, 6) or inter:
                raise ValueError(path + ": unsupported PNG (depth %d type %d)" % (depth, ctype))
            bpp = 3 if ctype == 2 else 4
        elif typ == b"IDAT":
            idat += body
        i += 12 + n
    raw = zlib.decompress(idat)
    stride = w * bpp
    out = bytearray(w * h * 3)
    prev = bytearray(stride)
    p = 0
    for y in range(h):
        f = raw[p]; line = bytearray(raw[p + 1:p + 1 + stride]); p += 1 + stride
        if f == 1:
            for x in range(bpp, stride): line[x] = (line[x] + line[x - bpp]) & 255
        elif f == 2:
            for x in range(stride): line[x] = (line[x] + prev[x]) & 255
        elif f == 3:
            for x in range(stride):
                a = line[x - bpp] if x >= bpp else 0
                line[x] = (line[x] + ((a + prev[x]) >> 1)) & 255
        elif f == 4:
            for x in range(stride):
                a = line[x - bpp] if x >= bpp else 0
                b = prev[x]; c = prev[x - bpp] if x >= bpp else 0
                pa, pb, pc = abs(b - c), abs(a - c), abs(a + b - 2 * c)
                pr = a if pa <= pb and pa <= pc else (b if pb <= pc else c)
                line[x] = (line[x] + pr) & 255
        o = y * w * 3
        if bpp == 3:
            out[o:o + w * 3] = line
        else:
            for x in range(w):
                out[o + 3 * x:o + 3 * x + 3] = line[4 * x:4 * x + 3]
        prev = line
    return w, h, out


def png_write(path, w, h, rgb):
    raw = b"".join(b"\x00" + bytes(rgb[y * w * 3:(y + 1) * w * 3]) for y in range(h))
    def chunk(t, b):
        return struct.pack(">I", len(b)) + t + b + struct.pack(">I", zlib.crc32(t + b) & 0xFFFFFFFF)
    with open(path, "wb") as f:
        f.write(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 2, 0, 0, 0))
                + chunk(b"IDAT", zlib.compress(raw, 6)) + chunk(b"IEND", b""))


def compare(a, b):
    """Pixels that differ by more than TOL in any channel, and a diff image."""
    (w, h, x), (w2, h2, y) = a, b
    if (w, h) != (w2, h2):
        return None, None
    n = 0
    diff = bytearray(len(x))
    for i in range(0, len(x), 3):
        if (abs(x[i] - y[i]) > TOL or abs(x[i + 1] - y[i + 1]) > TOL
                or abs(x[i + 2] - y[i + 2]) > TOL):
            n += 1
            diff[i] = 255
        else:
            g = (y[i] + y[i + 1] + y[i + 2]) // 12   # the new picture, dimmed
            diff[i] = diff[i + 1] = diff[i + 2] = g
    return n, diff


def shoot(chrome, ui, scenes_js, name, out):
    page = open(ui, encoding="utf-8").read()
    inject = ("<script>\n" + open(scenes_js, encoding="utf-8").read() + "\n</script>\n"
              "<script>window.addEventListener('load', () => setTimeout(() => {\n"
              "  SCENES[" + repr(name) + "]();\n"
              "}, 200));</script>\n")
    at = page.rfind("</body>")
    page = page[:at] + inject + page[at:] if at >= 0 else page + inject
    fd, tmp = tempfile.mkstemp(suffix=".html", dir=os.path.dirname(os.path.abspath(ui)))
    try:
        with os.fdopen(fd, "w", encoding="utf-8") as f:
            f.write(page)
        subprocess.run(
            [chrome, "--headless", "--no-sandbox", "--disable-gpu", "--hide-scrollbars",
             "--disable-background-networking", "--disable-component-update", "--no-first-run",
             "--font-render-hinting=none", "--disable-lcd-text",
             "--force-device-scale-factor=%d" % SCALE, "--window-size=%d,%d" % (W, H),
             "--virtual-time-budget=5000", "--screenshot=" + out,
             "file://" + os.path.abspath(tmp)],
            capture_output=True, text=True, timeout=180)
    finally:
        os.unlink(tmp)
    return os.path.exists(out)


def scene_names(js):
    # Names are the keys of SCENES, one per line as `  name: function(){`.
    import re
    return re.findall(r"^\s*([a-z][a-z0-9_]*)\s*:\s*function", open(js, encoding="utf-8").read(), re.M)


def main():
    args = sys.argv[1:]
    update = "--update" in args
    args = [a for a in args if a != "--update"]
    if len(args) != 1:
        print(__doc__.strip().splitlines()[2], file=sys.stderr)
        return 2
    prod = args[0]
    ui = os.path.join(prod, "ui", "ui.html")
    js = os.path.join(prod, "tools", "snap.js")
    plat = "darwin" if sys.platform == "darwin" else sys.platform
    ref_dir = os.path.join(prod, "tools", "snapshots", plat)
    new_dir = os.path.join(ref_dir, "new")
    chrome = find_chrome()
    if not chrome:
        print("  SKIPPED  no Chrome")
        return 1 if os.environ.get("HARNESS_REQUIRE_BROWSER") == "1" else 0

    if os.path.isdir(new_dir):
        shutil.rmtree(new_dir)
    fails, fresh, ok = [], [], 0
    for name in scene_names(js):
        os.makedirs(new_dir, exist_ok=True)
        shot = os.path.join(new_dir, name + ".png")
        if not shoot(chrome, ui, js, name, shot):
            fails.append(name); print("  FAIL %-10s Chrome made no screenshot" % name); continue
        ref = os.path.join(ref_dir, name + ".png")
        if update:
            shutil.copyfile(shot, ref); print("  wrote %s" % os.path.relpath(ref, prod)); continue
        if not os.path.exists(ref):
            fresh.append(name); print("  new  %-10s no reference yet: %s" % (name, os.path.relpath(shot, prod)))
            continue
        a, b = png_read(ref), png_read(shot)
        n, diff = compare(a, b)
        if n is None:
            fails.append(name); print("  FAIL %-10s size changed: %dx%d, was %dx%d" % (name, b[0], b[1], a[0], a[1]))
        elif n > MAX_PIXELS:
            png_write(os.path.join(new_dir, name + "-diff.png"), b[0], b[1], diff)
            fails.append(name); print("  FAIL %-10s %d pixels changed (diff: %s)"
                                      % (name, n, os.path.relpath(os.path.join(new_dir, name + "-diff.png"), prod)))
        else:
            os.remove(shot); ok += 1
            print("  ok   %-10s matches its reference (%d pixels within antialiasing)" % (name, n))
    if update:
        shutil.rmtree(new_dir, ignore_errors=True)
        return 0
    if not fails and not fresh:
        shutil.rmtree(new_dir, ignore_errors=True)
    print()
    if fails:
        print("  The editor now looks different. Ask before accepting; then run")
        print("  snap.py <product> --update and commit tools/snapshots/%s/." % plat)
        print("FAIL  %d of %d scenes changed" % (len(fails), ok + len(fails) + len(fresh)))
        return 1
    print("OK  %d scenes match%s" % (ok, (", %d new without a reference" % len(fresh)) if fresh else ""))
    return 0


if __name__ == "__main__":
    sys.exit(main())
