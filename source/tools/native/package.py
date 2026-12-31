"""The release package of the PC build: a folder and its zip, checked by release_audit.py against the ROMs given.

  meda2recore-<version>/
    meda2recore.exe (the build's medabots.exe), SDL2.dll, funcs.txt, native.txt (the exe's symbol map: crash reports), patches/*.bps
    packs/*.rcp (the Shingata / Navi recipes: tools/native/pack_recipe.py)
    README.txt, LEIAME.txt, THIRD_PARTY.txt, LICENSE.txt, licenses/
    docs/MODS.md, docs/MODS.pt-BR.md, docs/wiki/, mods_example/, mods/example_ruleset (on)
  meda2recore-<version>-win64.zip, SHA256SUMS.txt
  with --linux DIR (the build_native folder of a Linux build, tools/native/linux/build.sh): the same folder with
  meda2recore, lib/libSDL2-2.0.so.0 and that build's funcs.txt and native.txt, meda2recore-<version>-linux64.tar.gz

Nothing else from the build folder goes in (no game image, cache, saves, options, portable.txt). What may be in it
(docs/superpowers/specs/2026-12-10-pacotes-rom-design.md, the rule of 11/12/2026): the game's own versions (Rokusho /
Metabee USA and Europe, Spain, Medarot 2 Core Japan: --same), never another game (Shingata Medarot, Medarot Navi:
--rom), in the exe or inside the patches.

Usage: py -3.12 tools/native/package.py --tree TREE --version 1.0 --out DIR --rom ROM [--rom ROM ...]
       [--same ROM ...] [--issues URL] [--linux DIR]"""
import argparse
import hashlib
import shutil
import sys
import tarfile
import zipfile
from pathlib import Path

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
sys.path.insert(0, str(HERE))
import release_audit  # noqa: E402

BUILD_FILES = ("medabots.exe", "SDL2.dll", "funcs.txt", "native.txt")
LINUX_FILES = ("medabots", "lib/libSDL2-2.0.so.0", "funcs.txt", "native.txt")
PRODUCT, SLUG = "Meda2 ReCore", "meda2recore"
EXE_AS = {"medabots.exe": "meda2recore.exe", "medabots": "meda2recore"}   # the product's name; the build keeps its own


def text_file(src, dst, version, issues, eol="\r\n"):
    s = src.read_text(encoding="utf-8").replace("\r\n", "\n").replace("{VERSION}", version)   # (a CRLF checkout)
    pad = "=" * len(f"{PRODUCT} {version}")
    s = s.replace("=====================", pad, 1)
    s = s.replace("{ISSUES}", f"\nBugs and ideas: {issues}\n" if issues else "")
    dst.write_text(s.replace("\n", eol), encoding="utf-8", newline="")


def build(tree, version, out, roms, issues=None, log=print, same=(), linux=None):
    tree, out = Path(tree).resolve(), Path(out).resolve()
    z = package(tree / "build_native", version, out, "win64", roms, issues, log, same)
    made = [z]
    if linux:
        made.append(package(Path(linux).resolve(), version, out, "linux64", roms, issues, log, same))
    sums = out / "SHA256SUMS.txt"
    sums.write_bytes("".join(f"{hashlib.sha256(p.read_bytes()).hexdigest()}  {p.name}\n" for p in made).encode())
    for p in made:
        log(f"{p} ({p.stat().st_size // 1024} KB), {sums.name}")
    return z


def package(bn, version, out, system, roms, issues, log, same):
    """One system's folder and its archive, from the build_native folder bn."""
    name = f"{SLUG}-{version}"
    stage = out / system / name
    win = system.startswith("win")
    eol = "\r\n" if win else "\n"
    if stage.exists():
        shutil.rmtree(stage)
    stage.mkdir(parents=True)
    for f in BUILD_FILES if win else LINUX_FILES:
        (stage / f).parent.mkdir(exist_ok=True)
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
    text_file(rel / "README.txt", stage / "README.txt", version, issues, eol)
    text_file(rel / "LEIAME.txt", stage / "LEIAME.txt", version, issues, eol)
    text_file(rel / "THIRD_PARTY.txt", stage / "THIRD_PARTY.txt", version, issues, eol)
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

    if not win:
        z = out / f"{name}-{system}.tar.gz"

        def entry(ti):   # the program can be run as it is unpacked; no owner of the packing machine
            ti.uid = ti.gid = 0
            ti.uname = ti.gname = ""
            ti.mode = 0o755 if ti.isdir() or ti.name == f"{name}/{SLUG}" or ".so" in ti.name else 0o644
            return ti
        with tarfile.open(z, "w:gz", compresslevel=9) as tf:
            tf.add(stage, name, filter=entry)
        return z
    z = out / f"{name}-{system}.zip"
    with zipfile.ZipFile(z, "w", zipfile.ZIP_DEFLATED, compresslevel=9) as zf:
        for p in sorted(stage.rglob("*")):
            if p.is_file():
                zf.write(p, Path(name) / p.relative_to(stage))
    return z


def main(argv):
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--tree", required=True)
    ap.add_argument("--version", required=True)
    ap.add_argument("--out", required=True)
    ap.add_argument("--rom", action="append", required=True)
    ap.add_argument("--same", action="append", default=[])
    ap.add_argument("--issues")
    ap.add_argument("--linux")
    a = ap.parse_args(argv)
    build(a.tree, a.version, a.out, a.rom, a.issues, same=a.same, linux=a.linux)
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
