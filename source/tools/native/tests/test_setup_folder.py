"""The setup/ folder of a package made by the setup page (web/setup): the game image, the language and a save, ready
before the first start (platform/pc/port_first_run.c, port_setup_folder; port_import.c).

  1. setup/game.bin, language.txt (pt-BR) and save.sav: no first-run screen, the frames run, options.ini says pt-BR,
     saves/slot01.sav is the save; language.txt and save.sav are now *.done, and no game.bin was written elsewhere.
  2. The same folder again, the language changed since: it stays, and no second copy of the save.
  3. A save already in slot 1: the page's goes to slot 2. Every slot taken: it waits in setup/.
  4. A file that is no save: no slot, no crash. A damaged setup/game.bin: the first-run screen.

Usage: py -3.12 tools/native/tests/test_setup_folder.py <tree>"""
import shutil
import sys
import tempfile
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from test_first_run import ROKUSHO_US, package, run  # noqa: E402

SLOTS = 10


def main(tree):
    tree = Path(tree).resolve()
    save = (tree.parent / "wide_test" / "t.sav").read_bytes()
    tmp = Path(tempfile.mkdtemp(prefix="mb_setup_"))
    try:
        exe = package(tree, tmp / "make")   # the image, as the game itself makes it
        run(exe, [f"drop {ROKUSHO_US}", "play"], tmp=tmp)
        image = (exe.parent / "game.bin").read_bytes()

        def fresh(name, **files):
            exe = package(tree, tmp / name)
            d = exe.parent / "setup"
            d.mkdir()
            for k, v in {"game.bin": image, **files}.items():
                (d / k.replace("_", ".")).write_bytes(v)
            return exe, d, exe.parent / "options.ini", exe.parent / "saves"

        exe, d, ini, saves = fresh("a", language_txt=b"pt-BR\n", save_sav=save)
        r = run(exe, ["quit"], tmp=tmp)
        if r.returncode:
            return f"start: exit {r.returncode}: {r.stderr.strip()[-200:]}"
        if (exe.parent / "game.bin").exists():
            return "the image was imported again"
        if not ini.exists() or "language = pt-BR" not in ini.read_text(encoding="utf-8"):
            return "options.ini: no language = pt-BR"
        if not (saves / "slot01.sav").exists() or (saves / "slot01.sav").read_bytes() != save:
            return "slot01.sav missing or not the save"
        if sorted(p.name for p in d.iterdir()) != ["game.bin", "language.done", "save.done"]:
            return f"setup/ after the start: {sorted(p.name for p in d.iterdir())}"

        ini.write_text(ini.read_text(encoding="utf-8").replace("pt-BR", "es"), encoding="utf-8")
        r = run(exe, ["quit"], tmp=tmp)
        if r.returncode or "language = es" not in ini.read_text(encoding="utf-8"):
            return f"second start: exit {r.returncode}, the player's language did not stay"
        if (saves / "slot02.sav").exists():
            return "second start: the save came in twice"

        exe, d, ini, saves = fresh("b", save_sav=save)
        saves.mkdir()
        (saves / "slot01.sav").write_bytes(b"mine")
        run(exe, ["quit"], tmp=tmp)
        if (saves / "slot01.sav").read_bytes() != b"mine" or (saves / "slot02.sav").read_bytes() != save:
            return "a taken slot was not respected"

        exe, d, ini, saves = fresh("c", save_sav=save)
        saves.mkdir()
        for k in range(SLOTS):
            (saves / f"slot{k + 1:02d}.sav").write_bytes(b"mine")
        r = run(exe, ["quit"], tmp=tmp)
        if r.returncode or not (d / "save.sav").exists() or len(list(saves.glob("*.sav"))) != SLOTS:
            return "every slot taken: the save did not wait in setup/"

        exe, d, ini, saves = fresh("d", save_sav=b"no save" * 2000)
        r = run(exe, ["quit"], tmp=tmp)
        if r.returncode or list(saves.glob("slot*.sav") if saves.exists() else []):
            return f"a file that is no save: exit {r.returncode}"

        exe, d, ini, saves = fresh("e")
        (d / "game.bin").write_bytes(image[:-1] + bytes([image[-1] ^ 1]))
        r = run(exe, ["quit"], tmp=tmp)
        if r.returncode != 1:
            return f"a damaged image: exit {r.returncode}, not the first-run screen"
        print("ok: setup/ (image, language, save), second start, taken slots, bad files")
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
