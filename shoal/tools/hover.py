#!/usr/bin/env python3
"""Hover and cursor states for this product; see ../../seabed/tools/hover.py."""
import os, runpy, sys
HERE = os.path.dirname(os.path.abspath(__file__))
sys.argv = [sys.argv[0], os.path.dirname(HERE)]
runpy.run_path(os.path.join(HERE, "..", "..", "seabed", "tools", "hover.py"), run_name="__main__")
