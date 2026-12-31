"""The packs (platform/pc/port_packs.c, tools/native/pack_recipe.py) in a folder laid out as the release (the exe,
patches/, packs/*.rcp, portable.txt; no game image):

  0. The reference: the dev exe (build_native, the full image next to it, accepted through packs/image.crc) run the
     same way; its image at the end (--image-dump: with what the game writes at boot, the widescreen's scenes).
  1. The first run with Rokusho (USA) and both packs' ROMs ("pack" in the script: Navi Kuwagata, Shingata Kabuto),
     then the game: both packs present, and the image at the end is the reference byte for byte.
  2. The same with the other versions (Navi Kabuto, Shingata Kuwagata): the same image.
  3. Rokusho only: both packs absent; the image is the reference with the packs' pieces zeroed (where
     build_native/base.gba differs from the full image).
     And the game sees them absent: --bots-dump lists exactly the packs' ids (Shingata 120-179, Navi 182-327,
     from bot_ids.json); with both packs, none.
  4. A file that is no pack's ROM: refused, nothing written.

Usage: py -3.12 tools/native/tests/test_packs.py <tree>"""
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

HERE = Path(__file__).resolve().parent
M = HERE.parents[3] / "Medabots"
ROKUSHO = HERE.parents[2] / "baserom.gba"
NAVI = {"kuwagata": M / "0100 - Medarot Navi - Kuwagata Version (J)(Eurasia).gba",
        "kabuto": M / "0101 - Medarot Navi - Kabuto Version (J)(Eurasia).gba"}
SHIN = {"kabuto": M / "1844 - Shingata Medarot - Kabuto Version (J)(Caravan).gba",
        "kuwagata": M / "1845 - Shingata Medarot - Kuwagata Version (J)(Caravan).gba"}


def package(tree, dst):
    bn = tree / "build_native"
    dst.mkdir(parents=True)
    for f in ("medabots.exe", "SDL2.dll", "funcs.txt", "native.txt"):
        if f != "SDL2.dll" or sys.platform == "win32":   # on Linux the exe finds the system's SDL2
            shutil.copy(bn / f, dst / f)
    shutil.copytree(bn / "patches", dst / "patches")
    (dst / "packs").mkdir()
    for r in (bn / "packs").glob("*.rcp"):
        shutil.copy(r, dst / "packs" / r.name)
    (dst / "portable.txt").write_text("")
    return dst / "medabots.exe"


def run(exe, lines, tmp, tag):
    sf, img = tmp / f"{tag}.txt", tmp / f"{tag}.img"
    sf.write_text("".join(l + "\n" for l in lines), encoding="utf-8")
    r = subprocess.run([str(exe), "--hidden", "--mute", "--frames", "60", "--options", str(exe.parent / "o.ini"),
                        "--first-run-script", str(sf), "--image-dump", str(img), "--bots-dump", str(tmp / f"{tag}.bots")],
                       cwd=exe.parent, capture_output=True, text=True, timeout=600)
    return r, img


def absent(tmp, tag):
    return {int(x) for x in (tmp / f"{tag}.bots").read_text().split()}


def main(tree):
    tree = Path(tree).resolve()
    bn = tree / "build_native"
    if not (bn / "packs").is_dir() or not list((bn / "packs").glob("*.rcp")):
        return "no build_native/packs/*.rcp: the build did not split the packs (their ROMs missing?)"
    if not all(p.exists() for p in list(NAVI.values()) + list(SHIN.values())):
        print("ok: the packs' ROMs are not here: nothing to check")
        return None
    full = (bn / "medabots_rokusho.gba").read_bytes()
    base = (bn / "base.gba").read_bytes()
    tmp = Path(tempfile.mkdtemp(prefix="mb_packs_"))
    try:
        ref_img = tmp / "ref.img"
        r = subprocess.run([str(bn / "medabots.exe"), "--hidden", "--mute", "--frames", "60", "--options",
                            str(tmp / "ref.ini"), "--image-dump", str(ref_img)], cwd=bn, capture_output=True, text=True,
                           timeout=600)
        if r.returncode or not ref_img.exists():
            return f"reference (dev image): exit {r.returncode}: {r.stderr[-300:]}"
        ref = ref_img.read_bytes()
        expect_none = bytes(b if b != f else x for b, f, x in zip(base, full, ref))
        for k, (nv, sh) in enumerate([("kuwagata", "kabuto"), ("kabuto", "kuwagata")]):
            exe = package(tree, tmp / f"p{k}")
            r, img = run(exe, [f"drop {ROKUSHO}", f"pack {NAVI[nv]}", f"pack {SHIN[sh]}", "play"], tmp, f"p{k}")
            if r.returncode:
                return f"packs {nv}/{sh}: exit {r.returncode}: {r.stderr[-300:]}"
            for pack in ("navi", "shingata"):
                if f"pack {pack}: present" not in r.stderr:
                    return f"packs {nv}/{sh}: {pack} not present: {r.stderr[-300:]}"
            if absent(tmp, f"p{k}"):
                return f"packs {nv}/{sh}: bots absent with both packs: {sorted(absent(tmp, f'p{k}'))[:8]}"
            got = img.read_bytes()
            if got != ref:
                diff = next(i for i in range(min(len(got), len(ref))) if got[i] != ref[i]) if len(got) == len(ref) else -1
                return f"packs {nv}/{sh}: the image differs from the reference (first at 0x{diff:X}, sizes {len(got)}/{len(ref)})"
        exe = package(tree, tmp / "none")
        r, img = run(exe, [f"drop {ROKUSHO}", "play"], tmp, "none")
        if r.returncode:
            return f"no packs: exit {r.returncode}: {r.stderr[-300:]}"
        for pack in ("navi", "shingata"):
            if f"pack {pack}: absent" not in r.stderr:
                return f"no packs: {pack} not absent: {r.stderr[-300:]}"
        import json
        ids = json.loads((tree / "bot_ids.json").read_text(encoding="utf-8"))
        want = {v for key, v in ids.items() if key.startswith(("shingata/", "navi/"))}
        if absent(tmp, "none") != want:
            got_abs = absent(tmp, "none")
            return f"no packs: absent ids {len(got_abs)}, want {len(want)} (extra {sorted(got_abs - want)[:5]}, missing {sorted(want - got_abs)[:5]})"
        if img.read_bytes() != expect_none:
            return "no packs: the image is not the reference without the packs' pieces"
        exe = package(tree, tmp / "bad")
        r, img = run(exe, [f"drop {ROKUSHO}", f"pack {exe.parent / 'funcs.txt'}", "play"], tmp, "bad")
        if r.returncode or (exe.parent / "packs" / "navi.bin").exists() or "imported from" in r.stderr:
            return "a file that is no pack's ROM was taken"
        # a corrupted pack file (right header and build, an entry whose length wraps 32 bits): the game still starts
        import struct
        exe = package(tree, tmp / "corrupt")
        crc = struct.unpack_from("<I", (exe.parent / "patches/medabots.bps").read_bytes(), -8)[0]
        (exe.parent / "packs" / "navi.bin").write_bytes(
            b"MBPAK1\0\0" + struct.pack("<III", crc, 2, 0x100) + struct.pack("<I", 0xFFFFFFF0) + bytes(16)
            + struct.pack("<II", 0xFFFFFF00, 8) + bytes(8))
        r, img = run(exe, [f"drop {ROKUSHO}", "play"], tmp, "corrupt")
        if r.returncode:
            return f"a corrupted pack file: exit {r.returncode} (the game must start, the pack absent)"
        # a pack file made for another build: the first-run screen asks for its ROM again (as with no file), not OK
        shots = []
        for tag, stale in (("nofile", False), ("stale", True)):
            exe = package(tree, tmp / tag)
            if stale:
                (exe.parent / "packs" / "navi.bin").write_bytes(b"MBPAK1\0\0" + struct.pack("<III", crc ^ 1, 0, 0))
            shot = tmp / f"{tag}.bmp"
            run(exe, [f"drop {ROKUSHO}", f"shot {shot}", "quit"], tmp, tag)
            shots.append(shot.read_bytes() if shot.exists() else b"")
        if not shots[0] or shots[0] != shots[1]:
            return "a pack file made for another build shows on the first-run screen as imported"
        print("ok: both packs from either version give the full image; none: the base image; a wrong ROM refused; "
              "a corrupted pack file ignored; a stale one asked for again")
        return None
    finally:
        shutil.rmtree(tmp, ignore_errors=True)


if __name__ == "__main__":
    if len(sys.argv) < 2:
        print(__doc__)
        sys.exit(2)
    err = main(sys.argv[1])
    if err:
        print("FAIL: " + err)
        sys.exit(1)
