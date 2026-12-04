"""Every colour is a token, and all three Appearance modes define all of them.

The bug this exists for: the wordmark carried a hardcoded #EDF3F9. On the dark
theme it was invisible for the right reason -- it was nearly the ink colour --
and on light it was invisible for the wrong one, white on near-white. It had
never been a token, so it could not follow a theme that did not exist yet.

Two more went the same way: the body background and the header gradient. All
three were found by eye after the light theme was already built, which is the
expensive way to find them.

Run against ui/ui.html -- what actually ships -- not the source it is staged
from, so a staging step that drops something is caught too.
"""
import re, sys, pathlib

ui = pathlib.Path(__file__).resolve().parent.parent / "ui" / "ui.html"
src = ui.read_text()
css = src[src.index("<style>"):src.index("</style>")]

passed = failed = 0
def check(ok, what, detail=""):
    global passed, failed
    print(f"  {'ok  ' if ok else 'FAIL'} {what:<52} {detail}")
    if ok: passed += 1
    else:  failed += 1

# --- 1. no colour is written anywhere but a token definition ---------------
# A hex literal is fine on the right of `--name:`; anywhere else it is a colour
# that cannot follow the theme.
stray = []
for line in css.split("\n"):
    for m in re.finditer(r"#[0-9A-Fa-f]{6}\b", line):
        before = line[:m.start()]
        if re.search(r"--[A-Za-z-]+\s*:\s*[^;]*$", before):
            continue                      # a token being defined
        stray.append(line.strip()[:70])
check(not stray, "every colour in the stylesheet is a token",
      f"{len(stray)} stray" + (f": {stray[0]}" if stray else ""))

# --- 2. all three modes define the same token set --------------------------
def tokens_in(block):
    """Only tokens whose VALUE is a colour.

    Matching on the NAME was a trap: --radius-panel contains "panel" and was
    read as a colour that the light theme had failed to define. A token is a
    colour if it holds one, which is the only test that cannot be fooled by
    what something is called."""
    out = set()
    for name, value in re.findall(r"(--[A-Za-z-]+)\s*:\s*([^;]+)", block):
        if re.match(r"\s*(#[0-9A-Fa-f]{3,8}|rgba?\()", value):
            out.add(name)
    return out

def block_after(marker):
    i = css.find(marker)
    if i < 0: return ""
    j = css.index("}", i)
    return css[i:j]

base  = tokens_in(block_after(":root{"))
light = tokens_in(block_after(':root[data-theme="light"]{'))
system= tokens_in(block_after(':root:not([data-theme="dark"]){'))

colourish = base                      # already filtered to colours by value
check(bool(light) and colourish <= light | {"--on","--on-bg"},
      "the light theme defines every colour the dark one does",
      f"dark {len(colourish)}, light {len(light)}, missing "
      f"{sorted(colourish - light) or 'none'}")
check(light == system, "the system media query matches the explicit light theme",
      f"differ: {sorted(light ^ system) or 'none'}")

# --- 3. the three modes are reachable and named ----------------------------
js = src[src.index("</style>"):]
check('["System","Light","Dark"]' in js or '"System","Light","Dark"' in js,
      "Appearance offers System, Light and Dark", "")
check('removeAttribute("data-theme")' in js,
      "System removes the stamp so it follows the machine live",
      "rather than freezing a resolved value at load")
# A bare substring search for "gold" was too broad once shared code arrived:
# seabed/ui/core.js names WEYL_A "the golden ratio conjugate", which is a
# mathematical constant and not a trace of an appearance. Look for the markers
# the appearance actually had -- its selector and its quoted value -- which
# still catches a reintroduction and stops flagging the word.
gold_markers = [".gold", "'gold'", '"gold"', "data-appearance"]
found = [m for m in gold_markers if m in css or m in js]
check(not found, "no trace of the retired Gold appearance", ", ".join(found))

print(f"\n{'FAIL' if failed else 'OK  '}  {passed+failed} checks, {failed} failed")
sys.exit(1 if failed else 0)
