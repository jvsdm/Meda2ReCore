"""Builds the GBA ROM of this tree (same code and data addresses the PC build links against).
Uses the toolchain set up by ../Medabots (w64devkit + arm-gcc), like Medabots-Remake."""
import subprocess, sys, os
from pathlib import Path
ROOT = Path(__file__).resolve().parents[2]
# the ../Medabots project (toolchain, ROM finder, data); env MEDABOTS_DIR when this tree is elsewhere (an Expanded
# tree generated under ../Medabots/build/scratch)
MEDABOTS = Path(os.environ.get("MEDABOTS_DIR", ROOT.parent / "Medabots"))
sys.path.insert(0, str(MEDABOTS / "tools"))
import paths
make, env = paths.make_command(dict(os.environ))
sys.exit(subprocess.run(make + sys.argv[1:], cwd=ROOT, env=env).returncode)
