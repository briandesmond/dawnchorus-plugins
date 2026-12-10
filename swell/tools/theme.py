"""Every colour is a token, and there is one theme: dark.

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

# --- 2. one theme --------------------------------------------------------
# The light theme was removed on 2026-12-09: the window is always dark. A
# stray light block or an Appearance control would offer a theme that is no
# longer maintained -- and no longer checked for contrast.
js = src[src.index("</style>"):]
check('data-theme="light"' not in css and "prefers-color-scheme" not in css,
      "no light theme in the stylesheet", "")
check(not re.search(r'settingsField\([^)]*"Appearance"', js),
      "no Appearance control in the settings menu", "")
check('setAttribute("data-theme", "dark")' in js,
      "the window is stamped dark", "")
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
