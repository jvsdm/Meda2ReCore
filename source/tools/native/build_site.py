"""The setup page (web/setup) with a release's packages: a folder ready for GitHub Pages.

The page makes a player's ready-to-play copy in the browser: the package below plus setup/game.bin (their ROM through
the package's own patches), setup/language.txt and maybe setup/save.sav, which the game takes on its first start
(platform/pc/port_first_run.c, port_setup_folder). No game data goes in the site: the packages are the release's.

  index.html, *.js, fonts/, logo.png, kofi.svg, setup.json (version, packages with size and SHA-256, the ROMs)
  packages/win64.bin, linux64.bin (the .zip and the .tar.gz: a name no server unpacks on the way), patches/*.bps

Usage: py -3.12 tools/native/build_site.py --packages DIR --version V --out DIR
DIR: package.py's folder. A package whose game does not know setup/ (1.1-beta-1 and older) is refused."""
import argparse
import hashlib
import json
import shutil
import sys
import tarfile
import zipfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
WEB = ROOT / "web" / "setup"
NAMES = {None: "Medabots: Rokusho Version (USA)", "metabee_us.bps": "Medabots: Metabee Version (USA)",
         "rokusho_eu.bps": "Medabots: Rokusho Version (Europe)",
         "rokusho_eu_gbatemp.bps": "Medabots: Rokusho Version (Europe, other dump)",
         "metabee_eu.bps": "Medabots: Metabee Version (Europe)"}


def crcs(bps):
    """The CRC32 of a BPS patch's source and result."""
    return (int.from_bytes(bps[-12:-8], "little"), int.from_bytes(bps[-8:-4], "little"))


def result_size(bps):
    """The size a BPS patch's result has: the second number after "BPS1"."""
    at, nums = 4, []
    while len(nums) < 2:
        n, shift = 0, 1
        while True:
            x = bps[at]
            at += 1
            n += (x & 0x7F) * shift
            if x & 0x80:
                break
            shift <<= 7
            n += shift
        nums.append(n)
    return nums[1]


def patches_and_exe(path):
    if path.suffix == ".zip":
        with zipfile.ZipFile(path) as z:
            got = {n: z.read(n) for n in z.namelist() if n.endswith((".bps", "/meda2recore.exe"))}
    else:
        with tarfile.open(path) as t:
            got = {m.name: t.extractfile(m).read() for m in t if m.isfile() and m.name.endswith((".bps", "/meda2recore"))}
    exe = next(v for k, v in got.items() if not k.endswith(".bps"))
    return {Path(k).name: v for k, v in got.items() if k.endswith(".bps")}, exe


def build(packages, version, out):
    packages, out = Path(packages), Path(out)
    files = {"win64": packages / f"meda2recore-{version}-win64.zip", "linux64": packages / f"meda2recore-{version}-linux64.tar.gz"}
    patches = None
    for system, p in files.items():
        got, exe = patches_and_exe(p)
        if b"setup/game.bin" not in exe:
            raise SystemExit(f"{p.name}: this game does not know the setup/ folder")
        if patches is not None and got != patches:
            raise SystemExit("the two packages have different patches")
        patches = got
    unknown = set(patches) - set(NAMES) - {"medabots.bps"}
    if unknown:
        raise SystemExit(f"no name for the ROM of {sorted(unknown)}: add it to NAMES")

    if out.exists() and any(out.iterdir()) and not (out / "setup.json").exists():
        raise SystemExit(f"{out} is not a site made here")
    if out.exists():
        shutil.rmtree(out)
    shutil.copytree(WEB, out)
    (out / ".nojekyll").write_bytes(b"")
    (out / "packages").mkdir()
    (out / "patches").mkdir()
    for n, b in patches.items():
        (out / "patches" / n).write_bytes(b)
    data = {"version": version, "imageSize": result_size(patches["medabots.bps"]), "packages": {}, "roms": []}
    for system, p in files.items():
        b = p.read_bytes()
        (out / "packages" / f"{system}.bin").write_bytes(b)
        data["packages"][system] = {"file": f"packages/{system}.bin", "size": len(b), "sha256": hashlib.sha256(b).hexdigest()}
    for patch, name in NAMES.items():
        if patch is None or patch in patches:
            r = {"name": name, "crc32": f"{crcs(patches[patch or 'medabots.bps'])[0]:08X}"}
            data["roms"].append({**r, "patch": patch} if patch else r)
    (out / "setup.json").write_text(json.dumps(data, indent=1), encoding="utf-8", newline="\n")
    print(f"{out}: {version}, {sum(p.stat().st_size for p in out.rglob('*') if p.is_file()) / 1e6:.1f} MB")


def main(argv):
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--packages", required=True)
    ap.add_argument("--version", required=True)
    ap.add_argument("--out", required=True)
    a = ap.parse_args(argv)
    build(a.packages, a.version, a.out)
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
