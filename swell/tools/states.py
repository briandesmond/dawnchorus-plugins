#!/usr/bin/env python3
"""Text and box size across states for this product; see ../../seabed/tools/states.py."""
import os, runpy, sys
HERE = os.path.dirname(os.path.abspath(__file__))
sys.argv = [sys.argv[0], os.path.dirname(HERE)]
runpy.run_path(os.path.join(HERE, "..", "..", "seabed", "tools", "states.py"), run_name="__main__")
