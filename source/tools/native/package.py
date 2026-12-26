"""The release package of the PC build: a folder and its zip, checked by release_audit.py against the ROMs given.

  meda2recore-<version>/
    meda2recore.exe (the build's medabots.exe), SDL2.dll, funcs.txt, native.txt (the exe's symbol map: crash reports), patches/*.bps
    packs/*.rcp (the Shingata / Navi recipes: tools/native/pack_recipe.py)
    README.txt, LEIAME.txt, THIRD_PARTY.txt, LICENSE.txt, licenses/
    docs/MODS.md, docs/MODS.pt-BR.md, docs/wiki/, mods_example/, mods/example_ruleset (on)
  meda2recore-<version>-win32.zip, SHA256SUMS.txt

Nothing else from the build folder goes in (no game image, cache, saves, options, portable.txt). What may be in it
(docs/superpowers/specs/2026-12-10-pacotes-rom-design.md, the rule of 11/12/2026): the game's own versions (Rokusho /
Metabee USA and Europe, Spain, Medarot 2 Core Japan: --same), never another game (Shingata Medarot, Medarot Navi:
--rom), in the exe or inside the patches.

Usage: py -3.12 tools/native/package.py --tree TREE --version 1.0 --out DIR --rom ROM [--rom ROM ...]
       [--same ROM ...] [--issues URL]"""
import argparse
import hashlib
import shutil
import sys
import zipfile
from pathlib import Path

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
sys.path.insert(0, str(HERE))
import release_audit  # noqa: E402

BUILD_FILES = ("medabots.exe", "SDL2.dll", "funcs.txt", "native.txt")
PRODUCT, SLUG = "Meda2 ReCore", "meda2recore"
EXE_AS = {"medabots.exe": "meda2recore.exe"}   # the product's name; the build keeps its own


def text_file(src, dst, version, issues):
    s = src.read_text(encoding="utf-8").replace("\r\n", "\n").replace("{VERSION}", version)   # (a CRLF checkout)
    pad = "=" * len(f"{PRODUCT} {version}")
    s = s.replace("=====================", pad, 1)
    s = s.replace("{ISSUES}", f"\nBugs and ideas: {issues}\n" if issues else "")
    dst.write_text(s.replace("\n", "\r\n"), encoding="utf-8", newline="")


def build(tree, version, out, roms, issues=None, log=print, same=()):
    tree, out = Path(tree).resolve(), Path(out).resolve()
    bn = tree / "build_native"
    name = f"{SLUG}-{version}"
    stage = out / name
    if stage.exists():
        shutil.rmtree(stage)
    stage.mkdir(parents=True)
    for f in BUILD_FILES:
        shutil.copy(bn / f, stage / EXE_AS.get(f, f))
    (stage / "patches").mkdir()
    for p in sorted((bn / "patches").glob("*.bps")):
        shutil.copy(p, stage / "patches" / p.name)
    if not (stage / "patches" / "medabots.bps").exists():
        raise SystemExit("patches/medabots.bps missing from the build")
    (stage / "packs").mkdir()
    for p in sorted((bn / "packs").glob("*.rcp")):   # the packs' recipes (numbers only: offsets and colour tables)
        shutil.copy(p, stage / "packs" / p.name)
    rel = HERE / "release"
    text_file(rel / "README.txt", stage / "README.txt", version, issues)
    text_file(rel / "LEIAME.txt", stage / "LEIAME.txt", version, issues)
    text_file(rel / "THIRD_PARTY.txt", stage / "THIRD_PARTY.txt", version, issues)
    shutil.copy(ROOT / "LICENSE", stage / "LICENSE.txt")
    shutil.copytree(HERE / "licenses", stage / "licenses")
    (stage / "docs").mkdir()
    for f in ("MODS.md", "MODS.pt-BR.md"):
        shutil.copy(ROOT / "docs" / f, stage / "docs" / f)
    shutil.copytree(ROOT / "docs" / "wiki", stage / "docs" / "wiki")
    shutil.copytree(ROOT / "mods_example", stage / "mods_example")
    # the example ruleset ships on (it only adds a RULES entry): the player sees a mod at work from the first start
    shutil.copytree(ROOT / "mods_example" / "example_ruleset", stage / "mods" / "example_ruleset")

    log(f"audit of {stage}:")
    if release_audit.audit([stage], roms, out=lambda m: log("  " + m), same=same):
        raise SystemExit("the audit found game data: no package")

    z = out / f"{name}-win32.zip"
    with zipfile.ZipFile(z, "w", zipfile.ZIP_DEFLATED, compresslevel=9) as zf:
        for p in sorted(stage.rglob("*")):
            if p.is_file():
                zf.write(p, Path(name) / p.relative_to(stage))
    sums = out / "SHA256SUMS.txt"
    sums.write_bytes(f"{hashlib.sha256(z.read_bytes()).hexdigest()}  {z.name}\n".encode())
    log(f"{z} ({z.stat().st_size // 1024} KB), {sums.name}")
    return z


def main(argv):
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--tree", required=True)
    ap.add_argument("--version", required=True)
    ap.add_argument("--out", required=True)
    ap.add_argument("--rom", action="append", required=True)
    ap.add_argument("--same", action="append", default=[])
    ap.add_argument("--issues")
    a = ap.parse_args(argv)
    build(a.tree, a.version, a.out, a.rom, a.issues, same=a.same)
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
