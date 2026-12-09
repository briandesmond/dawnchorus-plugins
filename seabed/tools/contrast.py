#!/usr/bin/env python3
"""Seabed: WCAG 2.2 AA contrast for every colour the AA pass changed.

  python3 contrast.py            tables for Shoal and Swell, exit 1 on any fail
  python3 contrast.py --derive   also re-derive each new colour and check it is
                                 the LOWEST one that passes (no spare margin)

How a new colour is derived (the rules the pass was done to):
  * Text needs 4.5:1, icons and step markers 3:1 (WCAG 1.4.3 / 1.4.11).
  * A token that sits on several grounds must pass on the hardest of them,
    which on this dark theme is the lightest. (The light theme was removed.)
  * The hue is kept: the colour moves along the straight sRGB line from that
    ground through its current value, and stops at the first 8-bit colour that
    reaches the threshold. Rounding picks the passing neighbour closest to it.
  * Step markers are a border drawn at an opacity, i.e. already a point on the
    line from the cell ground to the accent, so their fix is an opacity floor.

Ratios use the WCAG 2.x relative-luminance formula (sRGB, 0.04045 knee).
"""
import itertools, sys

def _lin(v):
    v /= 255
    return v / 12.92 if v <= 0.04045 else ((v + 0.055) / 1.055) ** 2.4

def rgb(h):
    h = h.lstrip('#'); return tuple(int(h[i:i + 2], 16) for i in (0, 2, 4))

def hexc(c): return '#%02x%02x%02x' % tuple(c)

def lum(h):
    r, g, b = rgb(h); return .2126 * _lin(r) + .7152 * _lin(g) + .0722 * _lin(b)

def ratio(a, b):
    x, y = lum(a), lum(b); return (max(x, y) + .05) / (min(x, y) + .05)

def mix(fg, bg, a, trunc=False):
    """fg at opacity a over bg, stored as 8 bits. Compositors differ: Chromium
    truncates (measured), others round, so floors are checked both ways."""
    f, g = rgb(fg), rgb(bg)
    q = int if trunc else round
    return hexc(q(g[i] + a * (f[i] - g[i])) for i in range(3))

def derive(old, grounds, need):
    """Lowest colour on the line ground->old that passes on every ground."""
    hard = min(grounds, key=lambda g: ratio(old, g))
    o, g = rgb(old), rgb(hard)
    t = 1.0
    while t < 30:
        p = [g[i] + t * (o[i] - g[i]) for i in range(3)]
        cands = [hexc(min(255, max(0, int(p[i]) + d[i])) for i in range(3))
                 for d in itertools.product((0, 1), repeat=3)]
        ok = [c for c in cands if min(ratio(c, gr) for gr in grounds) >= need]
        if ok:
            return min(ok, key=lambda c: min(ratio(c, gr) for gr in grounds))
        t += 0.0005
    raise ValueError(old)

def floor_opacity(accent, ground, need=3.0):
    """Lowest opacity (3 decimals) at which accent over ground reaches need."""
    for k in range(1001):
        if min(ratio(mix(accent, ground, k / 1000, t), ground)
               for t in (False, True)) >= need:
            return k / 1000
    raise ValueError(accent)

# ---- the grounds, from seabed/ui/core.css and the product stylesheets ----
D = dict(ground='#0C0A0E', panel='#19141E', inset='#120E16', sunk='#0B090D',
         lane_hover='#0E0C11', lane_sel='#0F0B10')

# ---- the tokens: (name, old, grounds it sits on, threshold) ----
TOKENS = {
  'dark  --ink-faint-text': ('#4B4450', [D['ground'], D['inset'], D['sunk'], D['panel']], 4.5),
  'dark  --ink-dim-text':   ('#776F7E', [D['inset'], D['panel']], 4.5),
  'dark  --ink-faint-icon': ('#4B4450', [D['ground'], D['inset']], 3.0),
}
NEW = {
  # faint text and dim text are ONE token (--ink-dim-text): the two derived
  # values were a step apart, so it takes the dimmer. --derive checks that.
  'dark  --ink-faint-text': '#837c8b',
  'dark  --ink-dim-text':   '#837c8b',
  'dark  --ink-faint-icon': '#645d69',
}
OLD_FLOOR = 0.35 + 0.65 / 127      # velocity 1 under the old curve
# step markers: name -> (old colour, old opacity, new colour, cell ground, floor)
# The floor is the lowest opacity at which the new colour reaches 3:1 on the
# lightest ground that state can sit on.
MARKERS = {
  'Shoal cyan, dimmest step':      ('#3DCAE3', OLD_FLOOR, '#3DCAE3', D['lane_hover'], 0.479),
  'Shoal orange, dimmest step':    ('#E99143', OLD_FLOOR, '#E99143', D['lane_sel'],   0.538),
  'Shoal cyan, muted step (dashed)':   ('#3DCAE3', .34, '#3DCAE3', D['lane_hover'], 0.479),
  'Shoal orange, muted step (dashed)': ('#E99143', .34, '#E99143', D['lane_sel'],   0.538),
  'Shoal cyan, soloed-out lane (now hollow)':   ('#3DCAE3', .25, '#3DCAE3', D['lane_hover'], 0.479),
  'Shoal orange, soloed-out lane (now hollow)': ('#E99143', .25, '#E99143', D['lane_sel'],   0.538),
  'Shoal grey, muted lane':        ('#4B4450', .35, '#645D69', D['lane_sel'],   0.988),
  'Swell cyan, dimmest step':      ('#3DCAE3', OLD_FLOOR, '#3DCAE3', D['sunk'], 0.480),
  'Swell orange, dimmest step':    ('#E99143', OLD_FLOOR, '#E99143', D['sunk'], 0.537),
  'Swell cyan, muted step (dashed)':   ('#3DCAE3', .34, '#3DCAE3', D['sunk'], 0.480),
  'Swell orange, muted step (dashed)': ('#E99143', .34, '#E99143', D['sunk'], 0.537),
}

def T(tok): return TOKENS[tok][0], NEW[tok]

# ---- what each product shows: (element, ground name, ground, token) ----
ROWS = {
 'Shoal': [
  ('Labels, ruler numbers, captions',   'inset',    D['inset'],  'dark  --ink-faint-text'),
  ('Subtitle "Euclidean drum generator"', 'ground', D['ground'], 'dark  --ink-faint-text'),
  ('M/S letters',                       'inset',    D['inset'],  'dark  --ink-faint-text'),
  ('Note names',                        'sunk',     D['sunk'],   'dark  --ink-faint-text'),
  ('Note name, selected row',           'panel',    D['panel'],  'dark  --ink-faint-text'),
  ('Shift and speed values (zero was .55 opacity)', 'sunk', D['sunk'], 'dark  --ink-faint-text'),
  ('Settings menu labels, hint, version', 'panel',  D['panel'],  'dark  --ink-faint-text'),
  ('Unselected rate/division, SEQUENCE', 'inset',   D['inset'],  'dark  --ink-dim-text'),
  ('M/S letters on hover (was --ink-dim)', 'inset', D['inset'],  'dark  --ink-dim-text'),
  ('Settings menu group titles',        'panel',    D['panel'],  'dark  --ink-dim-text'),
  ('Gear icon',                         'ground',   D['ground'], 'dark  --ink-faint-icon'),
  ('"<" Velocity/Random (was .75 opacity)', 'inset', D['inset'], 'dark  --ink-faint-icon'),
  ('Soloed-out lane: pitch, M/S, values (were at .45)', 'sunk', D['sunk'], 'dark  --ink-dim-text'),
  ('Soloed-out lane: note number (was ink at .45)', 'sunk', D['sunk'], 'dark  --ink-dim-text'),
  ('Soloed-out selected lane: number (was orange at .45)', 'panel', D['panel'], 'dark  --ink-dim-text'),
 ],
 'Swell': [
  ('Labels, ruler numbers, BANK',       'inset',    D['inset'],  'dark  --ink-faint-text'),
  ('Subtitle "Duophonic note generator"', 'ground', D['ground'], 'dark  --ink-faint-text'),
  ('Bank cell number on hover',         'sunk',     D['sunk'],   'dark  --ink-faint-text'),
  ('Settings menu labels, hints, MTS status, version', 'panel', D['panel'], 'dark  --ink-faint-text'),
  ('Panel titles, unselected rate/division/bank', 'inset', D['inset'], 'dark  --ink-dim-text'),
  ('Settings menu group titles',        'panel',    D['panel'],  'dark  --ink-dim-text'),
  ('Gear icon',                         'ground',   D['ground'], 'dark  --ink-faint-icon'),
  ('"<" Length/Random, Velocity/Random (was .75)', 'inset', D['inset'], 'dark  --ink-faint-icon'),
  ('Power icon, voice off',             'inset',    D['inset'],  'dark  --ink-faint-icon'),
 ],
}
# the old colour as it actually rendered, where an opacity was applied on top
OLD_RENDERED = {
  'Shift and speed values (zero was .55 opacity)': ('#4B4450', .55),
  '"<" Velocity/Random (was .75 opacity)': ('#4B4450', .75),
  '"<" Length/Random, Velocity/Random (was .75)': ('#4B4450', .75),
  'Soloed-out lane: pitch, M/S, values (were at .45)': ('#837C8B', .45),
  'Soloed-out lane: note number (was ink at .45)': ('#D6CEDD', .45),
  'Soloed-out selected lane: number (was orange at .45)': ('#E99143', .45),
}

def main():
    bad = 0
    for prod, rows in ROWS.items():
        print(f'\n{prod}\n| Element | Background | Old | New | Ratio | Need |\n|---|---|---|---|---|---|')
        for el, gname, g, tok in rows:
            old, new = T(tok)
            need = TOKENS[tok][2]
            if el in OLD_RENDERED:
                c, a = OLD_RENDERED[el]; old = f'{mix(c, g, a)} ({c} at {a})'
            r = ratio(new, g)
            ok = r >= need
            bad += not ok
            print(f'| {el} | {g} ({gname}) | {old} | {new} | {r:.2f}:1 | {need}{"" if ok else " FAIL"} |')
        print('| **Step markers** | | | | | |')
        for name, (oc, oa, nc, g, fl) in MARKERS.items():
            if not name.startswith(prod): continue
            old, new = mix(oc, g, oa), mix(nc, g, fl, True)
            r = ratio(new, g); ok = r >= 3; bad += not ok
            print(f'| {name[6:]}, opacity {oa:.3f} -> {fl} | {g} | {old} ({ratio(old, g):.2f}) | {new} | {r:.2f}:1 | 3{"" if ok else " FAIL"} |')
    if '--derive' in sys.argv:
        print('\nDerivation check (new must equal the lowest passing value):')
        for tok, (old, grounds, need) in TOKENS.items():
            d = derive(old, grounds, need)
            if 'text' in tok:      # merged: the less-changed of the two derivations
                theme = tok.split()[0]
                pair = [derive(*TOKENS[f'{theme:<5} --ink-{k}-text']) for k in ('faint', 'dim')]
                d = min(pair, key=lum)
            same = d == NEW[tok]; bad += not same
            worst = min(grounds, key=lambda g: ratio(NEW[tok], g))
            print(f'  {"ok  " if same else "FAIL"} {tok:<24} {old} -> {d} (hardest ground {worst}, {min(ratio(NEW[tok], g) for g in grounds):.3f}:1)')
        for name, (oc, oa, acc, g, fl) in MARKERS.items():
            d = floor_opacity(acc, g); same = d == fl; bad += not same
            print(f'  {"ok  " if same else "FAIL"} {name:<24} floor {d} on {g}')
    print('\nall pass' if not bad else f'\n{bad} FAILED')
    return 1 if bad else 0

if __name__ == '__main__':
    sys.exit(main())
