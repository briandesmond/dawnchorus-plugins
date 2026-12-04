#!/usr/bin/env python3
"""Assemble ui/ui.html from the shared seabed core plus Swell's own layer.

The bundle needs one standalone document, so this is where the pieces are
joined. Order matters: seabed's stylesheet first so the product can override
it, and seabed's script before the product's, which calls into it.

ONE <style> element, deliberately: tools/theme.py reads the first style block
in the generated file and every token has to be inside it.

Editing ui/ui.html directly is pointless -- it is generated.
"""
import os

SEABED = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'seabed', 'ui')
read = lambda *p: open(os.path.join(*p)).read()

doc = (
'<!DOCTYPE html>\n<html lang="en">\n<head>\n'
'<meta charset="utf-8">\n'
'<meta name="viewport" content="width=960,initial-scale=1">\n'
'<meta http-equiv="Content-Security-Policy" content="default-src \'none\'; '
"style-src 'unsafe-inline'; script-src 'unsafe-inline'; img-src data:;\">\n"
'<title>Swell</title>\n</head>\n<body>\n'
'<style>\n'
'/* ---- shared: ../seabed/ui/core.css ---- */\n' + read(SEABED, 'core.css') +
'\n/* ---- Swell: ui-product.css ---- */\n' + read('ui-product.css') +
'</style>\n'
+ read('ui-product.html') +
'<script>\n'
'/* ---- shared: ../seabed/ui/core.js ---- */\n' + read(SEABED, 'core.js') +
'\n/* ---- shared: ../seabed/ui/size.js ---- */\n' + read(SEABED, 'size.js') +
'\n/* ---- Swell: ui-product.js ---- */\n' + read('ui-product.js') +
'</script>\n'
'</body>\n</html>\n')

open('ui/ui.html', 'w').write(doc)
print('ui/ui.html %d bytes' % len(doc))
