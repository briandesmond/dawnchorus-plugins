#!/usr/bin/env python3
"""The words a product uses for itself, checked against seabed/TERMS.md.

Swell once called its Waves choice "Wave" and its Anchor choice "Pattern",
and nothing noticed. This reads the agreed terms and fails when:

  1. user-facing text uses a retired word (TERMS.md, "Retired words"): every
     string literal in the page (ui-product.html/js, seabed's core.js) and in
     the plugin sources the host or the person reads (parameter names, menu
     items, tooltips, preset descriptions, log lines). Comments are skipped,
     and so are literals that are plain identifiers ("anchor.pattern" is a
     saved key, not text anyone reads).
  2. a parameter's name or group differs from the table in TERMS.md "Names".

usage: terms.py <product dir>        (swell/ or shoal/)
"""
import os
import re
import sys
from html.parser import HTMLParser

HERE = os.path.dirname(os.path.abspath(__file__))
SEABED = os.path.dirname(HERE)


def read(path):
    with open(path, encoding="utf-8") as f:
        return f.read()


def terms():
    text = read(os.path.join(SEABED, "TERMS.md"))
    retired, names, section = [], [], None
    for line in text.splitlines():
        if line.startswith("## "):
            section = line[3:].strip().lower()
            continue
        if section == "retired words" and line.startswith("- "):
            retired.append(re.split(r"[:\s]", line[2:].strip(), maxsplit=1)[0].lower())
        if section == "names" and line.startswith("|") and not line.startswith("|---"):
            cells = [c.strip() for c in line.strip("|").split("|")]
            if len(cells) == 4 and cells[0] != "Plugin":
                names.append(cells)
    return retired, names


def literals(src):
    """String literals of C, C++, Objective-C or JavaScript source, with the
    line each starts on. Comments are skipped; template literals are read
    whole (their ${...} parts included, which is harmless here)."""
    out, i, n, line = [], 0, len(src), 1
    while i < n:
        c = src[i]
        if c == "\n":
            line += 1; i += 1; continue
        if src.startswith("//", i):
            j = src.find("\n", i); i = n if j < 0 else j; continue
        if src.startswith("/*", i):
            j = src.find("*/", i + 2); j = n if j < 0 else j + 2
            line += src.count("\n", i, j); i = j; continue
        if c in "\"'`":
            # A quote after a letter or digit is an apostrophe in a C++ digit
            # separator or similar, not a string.
            j, start, buf = i + 1, line, []
            while j < n and src[j] != c:
                if src[j] == "\\" and j + 1 < n:
                    buf.append(src[j + 1]); j += 2; continue
                if src[j] == "\n":
                    line += 1
                    if c != "`": break        # not a string after all
                buf.append(src[j]); j += 1
            out.append((start, "".join(buf)))
            i = j + 1; continue
        if c == "/" and i + 1 < n and src[i + 1] not in "/*":
            # A regular expression in JavaScript: skip to its end so a quote
            # inside it does not start a string.
            k = i - 1
            while k >= 0 and src[k] in " \t": k -= 1
            if k < 0 or src[k] in "(,=:[!&|?{};":
                j = i + 1
                while j < n and src[j] != "/" and src[j] != "\n":
                    j += 2 if src[j] == "\\" else 1
                i = j + 1; continue
        i += 1
    return out


class Text(HTMLParser):
    """Text and attribute values of an HTML file, outside script and style."""
    def __init__(self):
        super().__init__(); self.out = []; self.skip = 0
    def handle_starttag(self, tag, attrs):
        if tag in ("script", "style"): self.skip += 1
        for k, v in attrs:
            if v and k in ("title", "aria-label", "alt", "placeholder", "data-label"):
                self.out.append((self.getpos()[0], v))
    def handle_endtag(self, tag):
        if tag in ("script", "style"): self.skip -= 1
    def handle_data(self, data):
        if not self.skip and data.strip(): self.out.append((self.getpos()[0], data.strip()))


IDENT = re.compile(r"^[A-Za-z0-9_.\-/:#%]+$")


def main():
    if len(sys.argv) != 2:
        print(__doc__); return 2
    root = os.path.abspath(sys.argv[1])
    product = os.path.basename(root.rstrip("/")).capitalize()
    retired, names = terms()
    word = re.compile(r"\b(" + "|".join(map(re.escape, retired)) + r")\b", re.I)
    fails, checks = [], 0

    # 1. Retired words in what people read.
    sources = [os.path.join(root, "ui-product.js"), os.path.join(SEABED, "ui", "core.js")]
    for d in ("src", "include"):
        p = os.path.join(root, d)
        sources += [os.path.join(p, f) for f in sorted(os.listdir(p))
                    if f.endswith((".cpp", ".mm", ".h"))]
    found = []
    for path in sources:
        for ln, s in literals(read(path)):
            if IDENT.match(s) or not word.search(s): continue
            found.append((path, ln, s))
    page = Text(); page.feed(read(os.path.join(root, "ui-product.html")))
    for ln, s in page.out:
        if word.search(s): found.append((os.path.join(root, "ui-product.html"), ln, s))
    checks += 1
    if found:
        fails.append("retired words (%s) in user-facing text:" % ", ".join(retired))
        for path, ln, s in found:
            fails.append("      %s:%d  %r" % (os.path.relpath(path, os.path.dirname(SEABED)), ln, s[:80]))

    # 2. Names and groups the host shows.
    params = read(os.path.join(root, "src", "parameters.cpp"))
    table = {}
    for m in re.finditer(r'set\(ParamID::\w+,\s*"([^"]+)",\s*"([^"]+)",\s*"([^"]+)"', params):
        table[m.group(1)] = (m.group(2), m.group(3))
    for m in re.finditer(r'\{\s*"([a-z][\w.]*)",\s*"([^"]+)",\s*"([^"]+)",\s*[-\d]', params):
        table.setdefault(m.group(1), (m.group(2), m.group(3)))
    # Shoal's lane parameters: key and name only; the host groups them by
    # lane, so TERMS.md writes their group as "Lane N".
    for m in re.finditer(r'\{\s*"([a-z]\w*)",\s*"([^"]+)",\s*[-\d]', params):
        table.setdefault(m.group(1), (m.group(2), "Lane N"))
    for plugin, pid, name, group in names:
        if plugin != product: continue
        checks += 1
        got = table.get(pid)
        if got != (name, group):
            fails.append("%s: expected name %r in group %r, found %r" % (pid, name, group, got))

    for f in fails: print("  FAIL  " + f if not f.startswith("      ") else f)
    if fails: return 1
    print("  OK    %s terms: no retired words, %d checks (seabed/TERMS.md)" % (product, checks))
    return 0


if __name__ == "__main__":
    sys.exit(main())
