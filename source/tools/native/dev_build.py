"""The one development build of Meda2 ReCore: the exe Meda2Studio and the desktop shortcut use.

    py -3.12 tools/native/dev_build.py [--check] [--lang en-US]

Copies this repository's sources over the build tree (../Medabots/build/scratch/native_mods; by content, so an older
file date does not matter), builds with the fonts and icons of Medabots-Translation/assets (Japanese included) and
puts the result at build_native/medabots_ja_fontes.exe. build_native/source.txt says which commit it is.
--check only tells whether that exe matches the sources (exit 1 when it does not).
"""
import argparse
import hashlib
import os
import shutil
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
BRAIN = ROOT.parent
TREE = BRAIN / "Medabots/build/scratch/native_mods"
OUT = TREE / "build_native"
TRANSLATION = BRAIN / "Medabots-Translation/translation"
EXE = OUT / "medabots_ja_fontes.exe"
DIRS = ("platform/pc", "src", "include", "tools/native", "mods_example", "docs")


def sources():
    r = subprocess.run(["git", "-C", str(ROOT), "ls-files", "-co", "--exclude-standard", "--", *DIRS],
                       capture_output=True, text=True, encoding="utf-8", check=True)
    return [f for f in r.stdout.splitlines() if "/tests/" not in f and (ROOT / f).is_file()]


def digest(files):
    """What the exe is made from: the C, headers, generators and translations (not tests or docs)."""
    h = hashlib.sha1()
    for f in sorted(files):
        if f.startswith(("platform/", "src/", "include/")) or (f.startswith("tools/native/")
                                                               and not f.endswith("dev_build.py")):
            h.update(f.encode() + b"\0" + (ROOT / f).read_bytes().replace(b"\r\n", b"\n") + b"\0")
    for f in sorted(TRANSLATION.rglob("*")):   # the languages' texts and screen art are built in too
        if f.is_file():
            h.update(f.relative_to(TRANSLATION).as_posix().encode() + b"\0" + f.read_bytes() + b"\0")
    return h.hexdigest()


def commit():
    g = lambda *a: subprocess.run(["git", "-C", str(ROOT), *a], capture_output=True, text=True).stdout.strip()
    return g("rev-parse", "--short", "HEAD") + (" + local changes" if g("status", "--porcelain", "-uno") else "")


def current(files):
    s = OUT / "source.txt"
    return EXE.exists() and s.exists() and s.read_text(encoding="utf-8").splitlines()[:1] == [digest(files)]


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--check", action="store_true")
    ap.add_argument("--lang", default="en-US")
    a = ap.parse_args()
    files = sources()
    if current(files):
        if not a.check:
            EXE.touch()   # the Studio compares dates (a git checkout makes the same sources look newer)
        print(f"up to date: {EXE}")
        return 0
    if a.check:
        print(f"OLD: {EXE} is not the current sources; run tools/native/dev_build.py")
        return 1

    n = 0
    for f in files:
        dst = TREE / f
        data = (ROOT / f).read_bytes()
        if not dst.exists() or dst.read_bytes() != data:
            dst.parent.mkdir(parents=True, exist_ok=True)
            dst.write_bytes(data)
            n += 1
    # build.py compiles every .c it finds: one that left the repository must leave the tree too
    keep = set(files)
    for d in ("src", "platform/pc"):
        for c in (TREE / d).rglob("*.c"):
            if c.relative_to(TREE).as_posix() not in keep:
                print("removed:", c.relative_to(TREE).as_posix())
                c.unlink()
    print(f"{n} files copied to {TREE}")

    A = BRAIN / "Medabots-Translation/assets"
    F = A / "fonts"
    R, NS, JP = F / "Roboto-VariableFont_wdth,wght.ttf", F / "noto-sans/NotoSans[wdth,wght].ttf", F / "NotoSansJP[wght].ttf"
    faces = ";".join((f"NOTO SANS={NS}@500,100", f"ROBOTO={R}@500,100", f"ROBOTO CONDENSED={R}@300,75",
                      f"ROBOTO THIN={R}@100,100", f"ATKINSON={F}/AtkinsonHyperlegibleNext-Regular.ttf",
                      f"OPENMONO={F}/OpenMono-Regular.ttf",
                      f"FUSION PIXEL={F}/fusion-pixel-10px-proportional-latin.ttf!px=10,7"))
    env = dict(os.environ, MEDABOTS_UI_FALLBACK_FONT=str(F / "OpenMono-Regular.ttf"), MEDABOTS_DIR=str(BRAIN / "Medabots"))
    old, kept = OUT / "medabots.exe", OUT / "medabots.keep"
    if old.exists():
        old.replace(kept)   # build.py writes medabots.exe; the tree's own one comes back below
    r = subprocess.run([sys.executable, "tools/native/build.py", "--no-rom", "--lang", a.lang,
                        "--ui-font", f"{NS}@400,96", "--ui-msg-font", f"{NS}@300,75", "--ui-title-font", f"{NS}@800,70",
                        "--ui-label-font", str(F / "Silkscreen-Regular.ttf"),
                        "--ui-icons", str(A / "icons/switch-button-icons"),
                        "--ui-icons-kenney", str(A / "icons/kenney-input-prompts"), "--ui-msg-faces", faces,
                        "--ui-kana-font", f"{JP}@500", "--ui-kana-title-font", f"{JP}@800~0.7",
                        "--ui-kana-pixel-fonts", f"8={F}/fusion-pixel/8px/fusion-pixel-8px-proportional-ja.ttf;"
                                                 f"10={F}/fusion-pixel/10px/fusion-pixel-10px-proportional-ja.ttf"],
                       cwd=TREE, env=env)
    ok = r.returncode == 0 and old.exists()
    if ok:
        shutil.move(old, EXE)
        (OUT / "source.txt").write_text(f"{digest(files)}\n{commit()}\n", encoding="utf-8")
    elif old.exists():
        old.unlink()
    if kept.exists():
        kept.replace(old)
    print(f"built {EXE} ({commit()})" if ok else "BUILD FAILED: the old exe stays")
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
