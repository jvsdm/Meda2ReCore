"""tools/native/package.py on the tree's build: the zip holds the exe, its files, the patches, the texts and the
licences; the audit runs inside (--rom: Shingata Medarot and Medarot Navi, the other games; --same: the game's own
versions next to ../Medabots); README.txt says the version.

The Shingata and Navi content is in the packs (docs/superpowers/specs/2026-12-10-pacotes-rom-design.md): nothing of
it may be in the package, the patches included.

Usage: py -3.12 tools/native/tests/test_package.py <tree>"""
import shutil
import sys
import tempfile
import zipfile
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent))
import package  # noqa: E402

M = HERE.parents[3] / "Medabots"
OTHER = [M / "0100 - Medarot Navi - Kuwagata Version (J)(Eurasia).gba",
         M / "0101 - Medarot Navi - Kabuto Version (J)(Eurasia).gba",
         M / "1844 - Shingata Medarot - Kabuto Version (J)(Caravan).gba",
         M / "1845 - Shingata Medarot - Kuwagata Version (J)(Caravan).gba"]
SAME = [HERE.parents[2] / "baserom.gba", M / "Medabots - Metabee (USA).gba", M / "Medabots - Rokusho (Europe).gba",
        M / "Medabots - Metabee (Europe).gba", M / "Medabots - Metabee (Spain).gba",
        M / "0939 - Medabots - Rokusho Version (E)(GBATemp).gba", M / "Medarot 2 Core - Kabuto Version.gba",
        M / "Medarot 2 Core - Kuwagata Version.gba"]
MUST = ["meda2recore.exe", "SDL2.dll", "funcs.txt", "native.txt", "patches/medabots.bps", "packs/navi.kuwagata.rcp",
        "packs/shingata.kabuto.rcp", "README.txt", "LEIAME.txt",
        "THIRD_PARTY.txt", "LICENSE.txt", "licenses/OFL-1.1.txt", "docs/MODS.md", "mods_example/sample_bot/manifest.json"]
NEVER = (".gba", ".sav", ".elf", "game.bin", "portable.txt", "options.ini")


def main(tree):
    other = [str(r) for r in OTHER if r.exists()]
    same = [str(r) for r in SAME if r.exists()]
    if not other:
        print("ok: no Shingata / Navi ROM here: nothing to check against")
        return None
    tmp = Path(tempfile.mkdtemp(prefix="mb_pkg_"))
    log = []
    try:
        try:
            z = package.build(tree, "9.9", tmp, other, log=log.append, same=same)
        except SystemExit:
            flagged = [m for m in log if "bytes of" in m or "must not" in m]
            return "package refused: " + "; ".join(m.strip()[:160] for m in flagged)
        names = zipfile.ZipFile(z).namelist()
        root = "meda2recore-9.9/"
        for m in MUST:
            if root + m not in names:
                return f"{m} not in the zip"
        bad = [n for n in names if n.lower().endswith(NEVER)]
        if bad:
            return f"must not ship: {bad}"
        readme = zipfile.ZipFile(z).read(root + "README.txt").decode("utf-8")
        raw = zipfile.ZipFile(z).read(root + "README.txt")
        if b"\r\r\n" in raw or raw.count(b"\n") != raw.count(b"\r\n"):
            return "README.txt: line ends are not CRLF throughout"
        if "Meda2 ReCore 9.9" not in readme or "AI disclaimer" not in readme:
            return "README.txt: no version or no AI disclaimer"
        print(f"ok: {len(names)} files, audit clean, README with version and AI disclaimer")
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
