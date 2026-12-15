#!/usr/bin/env python3
"""Seabed: a static audit of a plugin's generated interface.

Runs against ui/ui.html -- what actually ships -- not the fragments it is
staged from, so a staging step that drops something is caught too.

Everything here is checked by reading the file rather than by rendering it.
That is a deliberate limit: it cannot tell you something looks bad, only that
a rule the two products agreed on is being broken. What it is good at is the
class of bug that has actually bitten repeatedly here -- a value hardcoded
instead of tokenised, a theme missing a colour, a control with no cursor, one
product quietly diverging from the other.

  python3 ui_audit.py <product-dir> [--peer <other-product-dir>]
"""
import re, sys, pathlib, collections, subprocess, tempfile, shutil

passed = failed = 0
def check(ok, what, detail=""):
    global passed, failed
    print(f"  {'ok  ' if ok else 'FAIL'} {what:<58} {detail}")
    if ok: passed += 1
    else:  failed += 1

def load(root):
    ui = pathlib.Path(root) / "ui" / "ui.html"
    src = ui.read_text()
    css = src[src.index("<style>") + 7: src.index("</style>")]
    js  = src[src.index("<script>") + 8: src.rindex("</script>")]
    return src, css, js

def tokens_in(block):
    return dict(re.findall(r"(--[\w-]+)\s*:\s*([^;]+);", block))

def root_block(css):
    m = re.search(r":root\{(.*?)\n  \}", css, re.S)
    return m.group(1) if m else ""

def theme_blocks(css):
    """Every block that redefines tokens for a theme: the [data-theme] stamps
       and the prefers-color-scheme media queries."""
    out = {}
    for m in re.finditer(r'(:root\[data-theme="(\w+)"\][^{]*)\{(.*?)\n  \}', css, re.S):
        out.setdefault(m.group(2), "")
        out[m.group(2)] += m.group(3)
    for m in re.finditer(r'@media\s*\(prefers-color-scheme:\s*(\w+)\)\s*\{(.*?)\n  \}\s*\n  \}', css, re.S):
        out.setdefault("system-" + m.group(1), "")
        out["system-" + m.group(1)] += m.group(2)
    return out

def audit(root, peer=None):
    name = pathlib.Path(root).name
    src, css, js = load(root)
    print(f"\n  {name.upper()}  interface audit")

    # ---- 1. colour ------------------------------------------------------
    stray = []
    for line in css.split("\n"):
        for m in re.finditer(r"#[0-9A-Fa-f]{6}\b", line):
            if re.search(r"--[A-Za-z-]+\s*:\s*[^;]*$", line[:m.start()]):
                continue
            stray.append(line.strip()[:60])
    check(not stray, "every colour in the stylesheet is a token",
          f"{len(stray)} stray" + (f": {stray[0]}" if stray else ""))

    jshex = [l.strip()[:60] for l in js.split("\n")
             if re.search(r'["\']#[0-9A-Fa-f]{6}', l)]
    check(not jshex, "and no colour is written in the script", f"{len(jshex)} stray")

    # ---- 1b. the script must PARSE, and must not read ahead of itself -----
    # Nothing else in this suite executes the page. Three times in one day the
    # plugin opened as empty panels because the script died at load: twice a
    # temporal-dead-zone ReferenceError (a const read by an earlier top-level
    # statement), once a SyntaxError from a regex edit that stopped at a comma
    # inside a lambda. Every other check here passed both times.
    node = shutil.which("node")
    if node:
        with tempfile.NamedTemporaryFile("w", suffix=".js", delete=False) as tf:
            tf.write(js); tmp = tf.name
        r = subprocess.run([node, "--check", tmp], capture_output=True, text=True)
        pathlib.Path(tmp).unlink(missing_ok=True)
        check(r.returncode == 0, "the assembled script parses",
              r.stderr.strip().split("\n")[-1][:70] if r.returncode else "")
    else:
        check(True, "the assembled script parses", "(node not found; skipped)")

    # Declared tables match their declared counts. Shoal's LANE_SPEC had 15
    # rows under LANE_PARAMS = 16 for a whole afternoon: every lane past the
    # first read its ranges one slot late, notes capped at 32, velocity moved
    # in five steps, Motion lost a direction, and nothing said why. A count
    # that is declared twice must agree with itself.
    import re as _re
    for table, count in (("LANE_SPEC", "LANE_PARAMS"), ("GLOBAL_SPEC", "GLOBAL_COUNT")):
        mt = _re.search(r"const\s+" + table + r"\s*=\s*\[(.*?)\];", js, _re.S)
        mc = _re.search(r"\b" + count + r"\s*=\s*(\d+)", js)
        if not (mt and mc): continue
        rows = sum(1 for l in mt.group(1).split("\n") if l.strip().startswith("{"))
        check(rows == int(mc.group(1)), f"{table} has as many rows as {count} declares",
              f"{rows} rows vs {count} = {mc.group(1)}")

    # TDZ: a const/let declared at top level, read by a top-level statement
    # that runs BEFORE the declaration. Function declarations hoist; these do
    # not, and `typeof` does not guard them -- it throws too.
    lines = js.split("\n")
    decl = {}
    for i, l in enumerate(lines):
        m = re.match(r"(?:const|let)\s+([A-Za-z_$][\w$]*)", l)
        if m: decl.setdefault(m.group(1), i)
    early = []
    for i, l in enumerate(lines):
        if not l or l[0] in " \t}/*" or re.match(r"(?:function|const|let|var|class|import)\b", l):
            continue
        for name, at in decl.items():
            if at > i and re.search(r"(?<![.\w$])" + re.escape(name) + r"(?![\w$])", l):
                early.append(f"{name} used L{i+1}, declared L{at+1}")
    check(not early, "no top-level statement reads a const/let declared later",
          early[0] if early else "")

    # ---- 2. themes ------------------------------------------------------
    base = tokens_in(root_block(css))
    themes = theme_blocks(css)
    # One theme, dark, since the light theme was removed on 2026-12-09. Any
    # theme block that comes back must still define every colour.
    check(not themes, "one theme: dark (the light theme was removed)",
          ", ".join(sorted(themes)) or "dark only")
    colour_like = {k for k, v in base.items()
                   if re.match(r"^\s*(#|rgb)", v)}
    for tname, block in sorted(themes.items()):
        missing = sorted(colour_like - set(tokens_in(block)))
        check(not missing, f"theme '{tname}' defines every colour the base does",
              f"missing {missing[:4]}" if missing else f"{len(colour_like)} colours")

    # ---- 3. type --------------------------------------------------------
    scale = {k for k in base if k in ("--label", "--value", "--title", "--brand")}
    check(len(scale) == 4, "the four type sizes are tokens", ", ".join(sorted(scale)))
    raw = []
    for m in re.finditer(r"font-size:\s*([^;}]+)", css):
        v = m.group(1).strip()
        if v.startswith("var(") or v == "inherit":
            continue
        raw.append(v)
    counts = collections.Counter(raw)
    # A handful of one-off sizes are legitimate -- a 7px gutter caption, a
    # dropdown the OS draws outside the page -- but they should be countable.
    check(len(counts) <= 3, "font sizes come from the scale, with few exceptions",
          ", ".join(f"{v}x{c}" for v, c in counts.most_common()) or "none")

    # ---- 4. the pointer contract ---------------------------------------
    scrub = re.search(r"\.sb-scrub[^{]*\{[^}]*cursor:\s*ns-resize", css) or \
            re.search(r"\.knob,\.sb-scrub\{cursor:ns-resize\}", css)
    check(bool(scrub), "things you drag vertically say so (ns-resize)")
    clickable = re.search(r"\.seg button[^{]*,[^{]*\{[^}]*cursor:\s*pointer", css) or \
                re.search(r"cursor:pointer", css)
    check(bool(clickable), "things you click say so (pointer)")
    check("sb-scrub:hover" in css.replace(" ", ""),
          "a scrubbable value brightens on hover, as a clickable one does")

    # ---- 5. states ------------------------------------------------------
    check(".inert" in css, "a control with nothing to do is drawn as inert")
    check("focus-visible" in css, "keyboard focus is visible")
    check("prefers-reduced-motion" in css, "motion can be turned off")

    # ---- 6. lighting ----------------------------------------------------
    anim = re.findall(r"@keyframes\s+([\w-]+)\{(.*?)\}", css, re.S)
    bad = [n for n, body in anim
           if re.search(r"box-shadow|filter|width|height|left|top", body)]
    check(not bad, "animations touch only opacity/transform", f"{bad}" if bad else "")
    # `void el.offsetWidth` is the reflow-to-restart-an-animation idiom, and
    # inside a transform-scaled subtree it re-resolves text onto different
    # subpixels -- the cause of a real label shimmer here. Reading offsetWidth
    # to MEASURE something is fine and common, so only the void form is flagged.
    restart = re.findall(r"void\s+[\w.]*offsetWidth", js)
    check(not restart, "no animation is restarted by forcing a layout",
          f"{len(restart)} site(s)")

    # ---- 6b. flicker ----------------------------------------------------
    # Everything sits inside transform: scale(k). A compositing layer created
    # and destroyed in that subtree makes WebKit re-rasterize it, and text
    # lands on different subpixels each time -- a very faint label shimmer
    # while steps fire. Promote once and keep it promoted.
    check("will-change:transform" in css.replace(" ", ""),
          "the scaled chassis is permanently composited")
    animated = re.findall(r"([.#][\w-]+(?:::\w+)?)\{[^}]*animation:", css)
    pinned = [a for a in animated
              if re.search(re.escape(a) + r"\{[^}]*will-change", css.replace("\n", " "))]
    check("will-change:opacity" not in css.replace(" ", ""),
          "the animated overlay does NOT keep a layer per note",
          "will-change on every note = hundreds of compositor layers; the window lagged")

    # ---- 6c. velocity ---------------------------------------------------
    # A quiet step has to look quiet standing still, not only when it fires.
    vel = re.search(r"(?:opacity|--op):\s*(?:max\([^,]*,\s*)?calc\(\s*\.?(\d*\.?\d+)\s*\+\s*\.?(\d*\.?\d+)", css)
    velv = re.search(r"(?:opacity|const op)\s*=\s*(?:Math\.max\([^,]*,\s*)?\(?0?\.(\d+)\s*\+\s*0?\.(\d+)", js)
    check(bool(vel) or bool(velv), "velocity changes how a step is drawn at rest",
          "css" if vel else ("js" if velv else "NOT DRAWN"))

    # The page's Weyl stream numbers ARE the engine's enum. They were written
    # out by hand as 0..6 while the enum starts at 1, so every "how many of
    # them, and which" answer on screen came from a different Weyl position
    # than the engine played: Shoal drew flams on the wrong hit. A number that
    # exists in two languages is checked in one place.
    th = pathlib.Path(root) / "include" / "types.h"
    if th.exists():
        src = th.read_text()
        me = re.search(r"enum class Stream\s*:\s*int\s*\{(.*?)\}", src, re.S)
        mj = re.search(r"const STREAM = \{([^}]*)\}", js)
        if me and mj:
            want, nxt = {}, 0
            for tok in re.sub(r"//[^\n]*", "", me.group(1)).replace("\n", " ").split(","):
                tok = tok.strip()
                if not tok: continue
                if "=" in tok:
                    name, v = tok.split("="); name, nxt = name.strip(), int(v.strip())
                else:
                    name = tok
                want[name] = nxt; nxt += 1
            got = {k.strip(): int(v) for k, v in re.findall(r"(\w+)\s*:\s*(\d+)", mj.group(1))}
            check(got == want, "the page's Weyl streams are the engine's enum",
                  f"page {got} vs engine {want}")

    # ---- 6d. the lane gutter --------------------------------------------
    # A product with a per-lane comparison gutter has a rule about what may go
    # in it: what the figure IS, not what happens to it. The rule is written
    # beside .lsig in the stylesheet; this is what stops it drifting.
    if ".lsig" in css and "mkDrag(" in js:
        want = ["ROTATE", "SPEED"]   # Shift and Speed; LP keeps the ROTATE name
        got = re.findall(r"mkDrag\(\s*\"[^\"]*\",\s*LP\.(\w+)", js)
        check(got == want, "the lane gutter carries exactly what moves the figure, and no counts",
              f"{got}")
    elif ".lsig" in css:
        # Swell: one Shift per row of the graph, and nothing else.
        got = re.findall(r'className = "lsig"', js)
        ids = re.findall(r"shiftReadout\((P\.\w+|ROW_SHIFT\[)", js)
        check(len(got) == 1 and "P.SHIFT_ANCHOR" in js and len(ids) == 2,
              "the gutter carries each row's Shift and nothing else", f"{len(got)} builder(s), {ids}")
    if ".lsig" in css:
        check("WHAT BELONGS IN THE RIGHT GUTTER" in css,
              "and the rule for it is written down beside the styles")

    # ---- 6e. the strike --------------------------------------------------
    # A fired step has to pop, and opacity cannot do it at full velocity --
    # there is no headroom. So the recipe is shared, and each half is checked.
    check("sb-flare" in css, "the strike uses seabed's shared animation")
    # The flare lives in seabed's core.css since 2026-12-15 (one recipe for
    # every product, colours from --tone-*): a tight core and a wider halo.
    two_stop = re.findall(r"0 0 \dpx var\(--[\w-]*glow[^)]*\),\s*0 0 \d+px", css)
    check(len(two_stop) >= 1, "the flare is a tight core plus a halo, not one blur",
          f"{len(two_stop)} rule(s)")
    # The token's own definition is the one legitimate place the literal
    # appears -- same rule as the hex check above.
    loose = [l.strip()[:50] for l in css.split("\n")
             if "rgba(228,237,246" in l
             and not re.search(r"--[A-Za-z-]+\s*:\s*[^;]*rgba\(228,237,246", l)]
    check("var(--playhead)" in css and not loose,
          "the playhead wash is the shared token, not a hand-mixed rgba",
          loose[0] if loose else "")
    check("--lit" in js or "--lit" in css,
          "the flare scales with how hard the note was hit")

    # ---- 7. sharpness and sizing ---------------------------------------
    for fn in ("fitPlugin", "snapSpacing", "snapColumns", "snapRows", "snapFlexRow"):
        check(f"Seabed.{fn}" in js, f"device-pixel pass: {fn}")
    check("--design-w" in css and "--design-h" in css,
          "the chassis size is declared as tokens")

    # ---- 8. parity ------------------------------------------------------
    # The bottom row reads Steps, the note panels, Motion, then Feel, in both
    # products (Brian, 2026-12-10): Rotate carries each note's own settings,
    # so it acts on finished notes and comes after them.
    titles = [re.sub(r"<[^>]+>", "", t).strip()
              for t in re.findall(r'class="ptitle">(.*?)</div>', load(root)[0])]
    row = titles[-5:]
    want = {"swell": ["Steps", "Notes", "Range", "Motion", "Feel"],
            "shoal": ["Steps", "Dynamics", "Flam", "Motion", "Feel"]}.get(name)
    check(row == want if want else (row[:1] == ["Steps"] and row[-2:] == ["Motion", "Feel"]),
          "bottom row reads Steps, note panels, Motion, Feel", " ".join(row))

    # The top panel has no title; its header opens on Rate (Brian, 2026-12-10).
    head = re.search(r'id="seq"[^>]*>\s*<div class="phead">\s*(<div class="[^"]+">)', load(root)[0])
    check(bool(head) and "ptitle" not in head.group(1),
          "the top panel has no title; its header opens on Rate",
          head.group(1) if head else "no #seq header")

    if peer:
        pname = pathlib.Path(peer).name
        _, pcss, pjs = load(peer)
        pbase = tokens_in(root_block(pcss))
        shared = set(base) & set(pbase)
        differ = sorted(k for k in shared
                        if base[k].strip() != pbase[k].strip()
                        and k not in ("--design-w", "--design-h", "--gutter", "--cell"))
        check(not differ, f"shared tokens match {pname}",
              f"differ: {differ[:4]}" if differ else f"{len(shared)} shared")

        # (Each may floor it for 3:1 contrast -- max(floor, curve) -- and the
        # floors differ by ground; the curve itself must still match.)
        # Velocity must map to brightness the SAME way in both, or a step at
        # 64 means two different things depending which plugin you are in.
        # The fill follows velocity too (28% x vel^2, 2026-12-14): same top in both.
        def velcurve(c, j):
            f = re.search(r"--fill:\s*calc\(\s*(\d+)%", c) or re.search(r'"--fill",\s*\(\s*(\d+)\s*\*', j)
            f = f.group(1) if f else None
            m = re.search(r"(?:opacity|--op):\s*(?:max\([^,]*,\s*)?calc\(\s*\.(\d+)\s*\+\s*\.(\d+)", c)
            if m: return (m.group(1), m.group(2), f)
            m = re.search(r"(?:opacity|const op)\s*=\s*(?:Math\.max\([^,]*,\s*)?\(?0\.(\d+)\s*\+\s*0\.(\d+)", j)
            return (m.group(1), m.group(2), f) if m else None
        a, b = velcurve(css, js), velcurve(pcss, pjs)
        check(a is not None and a == b, f"the velocity curve matches {pname}",
              f"{a} vs {b}")

        # ...and open in the same one. Shoal defaulted to System while Swell
        # defaulted to Dark, so on a light Mac the pair disagreed about what
        # they looked like before you touched anything.
        #
        # Read from src/parameters.cpp, not the page: one product declares the
        # default in its page table and the other takes whatever the plugin
        # sends, so the C++ is the only place both actually agree to look.
        def appearance_default(root):
            try:
                src = (pathlib.Path(root) / "src" / "parameters.cpp").read_text()
            except OSError:
                return None
            i = src.find("global.appearance")
            if i < 0: return None
            m = re.search(r"[,\s](\d+)(?:\.\d+)?\s*,", src[i:i + 220])
            return m.group(1) if m else None
        da, db = appearance_default(root), appearance_default(peer)
        check(da is not None and da == db,
              f"opens in the same theme as {pname}", f"{da} vs {db}")

        # Both must offer the same themes.
        pthemes = set(theme_blocks(pcss))
        check(set(themes) == pthemes, f"the same themes exist as in {pname}",
              f"{sorted(themes)} vs {sorted(pthemes)}")

    return failed

if __name__ == "__main__":
    root = sys.argv[1]
    peer = None
    if "--peer" in sys.argv:
        peer = sys.argv[sys.argv.index("--peer") + 1]
    audit(root, peer)
    print(f"\n  {'FAIL' if failed else 'OK  '}  {passed + failed} checks, {failed} failed\n")
    sys.exit(1 if failed else 0)
