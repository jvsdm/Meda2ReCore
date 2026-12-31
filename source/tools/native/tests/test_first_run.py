"""The first-run screen (platform/pc/port_first_run.c) in a folder laid out as the release: the exe, SDL2.dll,
funcs.txt, native.txt, patches/ and portable.txt, no game image and no cache.

  1. "quit" at once: exit 1, nothing imported.
  2. pt-BR chosen, a file that is not a ROM dropped (the error shows: its shot differs from the first), the
     original Rokusho (USA) dropped (this repo's baserom.gba), an 8 KB save brought in, "play": game.bin made, saves/slot01.sav = the save,
     options.ini says pt-BR, and the game then runs its frames.
  3. The same folder again with no script: no screen, straight into the game (the cache is there).
  4. With "Medabots - Metabee (USA).gba" next to ../Medabots (if there): taken by patches/metabee_us.bps.

Usage: py -3.12 tools/native/tests/test_first_run.py <tree> [shots_dir]"""
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

from PIL import Image

METABEE_US = Path(__file__).resolve().parents[4] / "Medabots" / "Medabots - Metabee (USA).gba"
ROKUSHO_US = Path(__file__).resolve().parents[3] / "baserom.gba"   # the original cartridge (the repo's build input)


def package(tree, dst):
    bn = tree / "build_native"
    dst.mkdir(parents=True)
    for f in ("medabots.exe", "SDL2.dll", "funcs.txt", "native.txt"):
        if f != "SDL2.dll" or sys.platform == "win32":   # on Linux the exe finds the system's SDL2
            shutil.copy(bn / f, dst / f)
    shutil.copytree(bn / "patches", dst / "patches")
    (dst / "portable.txt").write_text("")
    return dst / "medabots.exe"


def run(exe, script_lines, frames=60, tmp=None):
    # --options: a hidden run reads and writes options.ini only when given (port_options.c)
    args = [str(exe), "--hidden", "--mute", "--frames", str(frames), "--options", str(exe.parent / "options.ini")]
    if script_lines is not None:
        sf = tmp / "fr.txt"
        sf.write_text("".join(l + "\n" for l in script_lines), encoding="utf-8")
        args += ["--first-run-script", str(sf)]
    return subprocess.run(args, cwd=exe.parent, capture_output=True, text=True, timeout=300)


def pixels(p):
    im = Image.open(p).convert("RGB")
    return list(getattr(im, "get_flattened_data", im.getdata)())   # getdata: Pillow before 12


def main(tree, shots=None):
    tree = Path(tree).resolve()
    rom = ROKUSHO_US
    save = tree.parent / "wide_test" / "t.sav"
    tmp = Path(tempfile.mkdtemp(prefix="mb_firstrun_"))
    try:
        exe = package(tree, tmp / "a")
        r = run(exe, ["quit"], tmp=tmp)
        if r.returncode != 1 or (exe.parent / "game.bin").exists():
            return f"quit: exit {r.returncode}, game.bin {(exe.parent / 'game.bin').exists()}"

        s = {k: tmp / f"{k}.bmp" for k in ("ask", "err", "done", "saved")}
        r = run(exe, ["lang pt-BR", f"shot {s['ask']}", f"drop {exe.parent / 'funcs.txt'}", f"shot {s['err']}",
                      f"drop {rom}", f"shot {s['done']}", f"save {save}", f"shot {s['saved']}", "play"], tmp=tmp)
        if r.returncode:
            return f"import: exit {r.returncode}: {r.stderr.strip()[-200:]}"
        if not (exe.parent / "game.bin").exists():
            return "import: no game.bin"
        if "(medabots)" not in r.stderr:
            return f"import: the patch that took it is not reported: {r.stderr.strip()[-200:]}"
        slot = exe.parent / "saves" / "slot01.sav"
        if not slot.exists() or slot.read_bytes() != save.read_bytes():
            return "save: slot01.sav missing or not the save"
        if "language = pt-BR" not in (exe.parent / "options.ini").read_text(encoding="utf-8"):
            return "options.ini: no language = pt-BR"
        shots_px = {k: pixels(p) for k, p in s.items()}
        if len(set(shots_px["ask"])) < 4:
            return "the screen's shot is blank"
        if shots_px["err"] == shots_px["ask"]:
            return "the error does not show"
        if shots_px["saved"] == shots_px["done"]:
            return "the save's note does not show"
        if shots:
            Path(shots).mkdir(parents=True, exist_ok=True)
            for k, p in s.items():
                Image.open(p).save(Path(shots) / f"first_run_{k}.png")

        r = run(exe, None, frames=120, tmp=tmp)
        if r.returncode:
            return f"second start: exit {r.returncode}"

        if METABEE_US.exists():
            exe = package(tree, tmp / "b")
            r = run(exe, [f"drop {METABEE_US}", "play"], tmp=tmp)
            if r.returncode or "(metabee_us)" not in r.stderr:
                return f"Metabee (USA): exit {r.returncode}: {r.stderr.strip()[-200:]}"
        print("ok: first run (quit, error, import, save, language), second start" +
              (", Metabee (USA)" if METABEE_US.exists() else ""))
        return None
    finally:
        shutil.rmtree(tmp, ignore_errors=True)


if __name__ == "__main__":
    if len(sys.argv) < 2:
        print(__doc__)
        sys.exit(2)
    err = main(sys.argv[1], sys.argv[2] if len(sys.argv) > 2 else None)
    if err:
        print("FAIL: " + err)
        sys.exit(1)
