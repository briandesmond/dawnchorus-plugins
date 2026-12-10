#!/usr/bin/env python3
"""Editor screenshots for this product; see ../../seabed/tools/snap.py.
Ask Brian before accepting new pictures (--update)."""
import os, runpy, sys
HERE = os.path.dirname(os.path.abspath(__file__))
sys.argv = [sys.argv[0], os.path.dirname(HERE)] + sys.argv[1:]
runpy.run_path(os.path.join(HERE, "..", "..", "seabed", "tools", "snap.py"), run_name="__main__")
