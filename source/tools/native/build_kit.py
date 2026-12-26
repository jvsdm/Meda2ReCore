"""Makes the source build kit: what tools/native/build.py --kit needs to build the exe from the public source alone.

    py -3.12 tools/native/build_kit.py --tree TREE --out DIR [--zip FILE]

TREE is a build tree that build.py has just built (the development one: ../Medabots/build/scratch/native_mods). The
kit holds what that build made from the game image and the translations, the same things the release's exe already
carries inside it:

  generated/      build_native/*.c (the screens' and the game's text in each language, the name grid, the rulesets,
                  the mod tables...), compiled into the exe
  include/        include/constants/bots_generated.h (the image's bot count and ids)
  arm_syms.tsv    name, GBA address, nm type, 1 when it is data: every symbol of the GBA ELF (addresses, no bytes)
  cppflags.txt    the image's -D options (NUM_MEDABOTS, the EXP_* switches)
  patches/        Medabots - Rokusho (USA) -> this image, and the other releases -> Rokusho (USA) (as in the release)
  packs/          the Shingata / Navi recipes (offsets and colour tables, as in the release)
  KIT.txt         which source commit and which image (CRC32) it is for

No ROM, no image and no save go in; the kit is checked for them before the zip is written.
"""
import argparse
import shutil
import subprocess
import sys
import zipfile
import zlib
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
GENERATED = ("ui_text*.c", "game_text*.c", "name_grid.c", "rulesets.c", "form_panel.c", "wide_scenes.c",
             "mod_tables.c", "pack_ids.c", "kana_font.c")


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--tree", required=True, type=Path)
    ap.add_argument("--out", required=True, type=Path)
    ap.add_argument("--zip", type=Path)
    a = ap.parse_args()
    tree, out = a.tree.resolve(), a.out.resolve()
    bn = tree / "build_native"
    if out.exists():
        shutil.rmtree(out)
    (out / "generated").mkdir(parents=True)
    n = 0
    for pat in GENERATED:
        for f in sorted(bn.glob(pat)):
            shutil.copy2(f, out / "generated" / f.name)
            n += 1
    (out / "include/constants").mkdir(parents=True)
    shutil.copy2(tree / "include/constants/bots_generated.h", out / "include/constants/bots_generated.h")

    sys.path.insert(0, str(ROOT / "tools/native"))
    import build
    build.ROOT = tree
    build.MEDABOTS = Path(build.os.environ.get("MEDABOTS_DIR", tree.parents[2]))
    build.ARM_NM = build.MEDABOTS / "tools/arm-gcc/bin/arm-none-eabi-nm.exe"
    arm, owner = build.arm_symbols(), build.data_symbols()
    with open(out / "arm_syms.tsv", "w", encoding="utf-8", newline="\n") as f:
        for name, (addr, t) in sorted(arm.items()):
            f.write(f"{name}\t{addr:08X}\t{t}\t{int(owner.get(name, True))}\n")
    defines = [t for line in (tree / "Makefile").read_text(errors="ignore").splitlines()
               if line.startswith("CPPFLAGS") and ":=" in line for t in line.split(":=", 1)[1].split()
               if t.startswith("-D")]
    (out / "cppflags.txt").write_text(" ".join(defines) + "\n", encoding="utf-8")
    for d in ("patches", "packs"):
        (out / d).mkdir()
        for f in sorted((bn / d).glob("*.bps" if d == "patches" else "*.rcp")):
            shutil.copy2(f, out / d / f.name)
    img = (tree / "medabots_rokusho.gba").read_bytes()
    base = bn / "base.gba"
    crc = zlib.crc32(base.read_bytes() if base.exists() else img)
    commit = subprocess.run(["git", "-C", str(ROOT), "rev-parse", "--short", "HEAD"], capture_output=True,
                            text=True).stdout.strip()
    (out / "KIT.txt").write_text(
        f"Meda2 ReCore source build kit\nsource commit: {commit}\nimage CRC32: {crc:08x}\n"
        f"generated files: {n}\nsymbols: {len(arm)}\n"
        "Use: py -3.12 tools/native/build.py --kit <this folder> (see SOURCE.md)\n", encoding="utf-8")

    # nothing of a ROM: no file the size of a cartridge, no image or save by name, no ROM header
    bad = []
    for f in out.rglob("*"):
        if f.is_file():
            head = f.read_bytes()[:0xC0]
            if f.suffix.lower() in (".gba", ".bin", ".sav") or (len(head) >= 0xB0 and head[0xB2:0xB3] == b"\x96"):
                bad.append(f)
    if bad:
        sys.exit("refused: " + ", ".join(str(b) for b in bad))
    print(f"kit: {n} generated files, {len(arm)} symbols, image {crc:08x}, commit {commit} -> {out}")
    if a.zip:
        with zipfile.ZipFile(a.zip, "w", zipfile.ZIP_DEFLATED, compresslevel=9) as z:
            for f in sorted(out.rglob("*")):
                if f.is_file():
                    z.write(f, (out.name + "/" + f.relative_to(out).as_posix()))
        print(f"zip: {a.zip} ({a.zip.stat().st_size:,} B)")


if __name__ == "__main__":
    main()
