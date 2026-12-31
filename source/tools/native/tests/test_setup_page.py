"""The setup page's own code (web/setup: archive.js, save.js, bps.js), run by Node: files added to a .zip and to a
.tar.gz made here open with Python's readers, old entries (bytes, the right to run) and new ones alike; the save inside
an emulator's file; the image out of a ROM by the page's BPS code (if the tree and the ROM are there).

Usage: py -3.12 tools/native/tests/test_setup_page.py [tree]"""
import io
import json
import os
import random
import subprocess
import sys
import tarfile
import tempfile
import zipfile
import zlib
from pathlib import Path

ROOT = Path(__file__).resolve().parents[3]
JS = """
import fs from "fs";
const web = process.argv[2], dir = process.argv[3], bps = process.argv[4], rom = process.argv[5];
const { addToZip, addToTarGz } = await import(web + "archive.js"), { findSave } = await import(web + "save.js");
const read = (n) => new Uint8Array(fs.readFileSync(dir + "/" + n)), write = (n, b) => fs.writeFileSync(dir + "/" + n, b);
const files = ["game.bin", "language.txt", "empty"].map((n) => ({ name: "setup/" + n, data: read("in_" + n) }));
write("out.zip", await addToZip(read("a.zip"), files));
write("out.tar.gz", await addToTarGz(read("a.tar.gz"), files));
const saves = JSON.parse(fs.readFileSync(dir + "/saves.json"));
write("saves_out.json", JSON.stringify(saves.map((s) => { const r = findSave(new Uint8Array(Buffer.from(s, "base64"))); return r && Buffer.from(r).toString("base64"); })));
if (rom) { const { applyBps } = await import(web + "bps.js"); write("image", applyBps(new Uint8Array(fs.readFileSync(rom)), new Uint8Array(fs.readFileSync(bps)))); }
"""


def main(tree=None):
    import base64
    rnd = random.Random(1)
    old = {"top-1/game": rnd.randbytes(70001), "top-1/docs/a.md": b"text\n" * 999, "top-1/zero": b""}
    new = {"game.bin": rnd.randbytes(100) * 5000, "language.txt": b"pt-BR\n", "empty": b""}
    with tempfile.TemporaryDirectory(prefix="mb_page_") as d:
        d = Path(d)
        with zipfile.ZipFile(d / "a.zip", "w", zipfile.ZIP_DEFLATED) as z:
            for n, b in old.items():
                z.writestr(n, b)
        with tarfile.open(d / "a.tar.gz", "w:gz") as t:
            for n, b in old.items():
                i = tarfile.TarInfo(n)
                i.size, i.mode = len(b), 0o755 if n.endswith("game") else 0o644
                i.mtime = 1790000000.25   # as package.py's: a fraction puts an extended header before each entry
                t.addfile(i, io.BytesIO(b))
        for n, b in new.items():
            (d / f"in_{n}").write_bytes(b)
        eep, big = b"2TORADEM" + rnd.randbytes(0x1FF8), b"MEDAROT2" + rnd.randbytes(0xFFF8)
        saves = [(eep, eep), (eep + b"\xFF" * 0x1E000, eep), (b"\0" * 0x20000 + eep, eep), (big, big), (big[:-1], None),
                 (eep[:-1], None), (b"", None), (b"PK" * 0x9000, None)]
        (d / "saves.json").write_text(json.dumps([base64.b64encode(a).decode() for a, _ in saves]))
        (d / "t.mjs").write_text(JS, encoding="utf-8")
        args = ["node", str(d / "t.mjs"), (ROOT / "web/setup").as_uri() + "/", str(d)]
        bps, rom = Path(tree or ".") / "build_native/patches/medabots.bps", ROOT / "baserom.gba"
        image = tree and bps.exists() and rom.exists()
        if image:
            args += [str(bps), str(rom)]
        r = subprocess.run(args, capture_output=True, text=True, timeout=120, env=dict(os.environ, NODE_NO_WARNINGS="1"))
        if r.returncode:
            return r.stderr[-600:]
        want = {**old, **{f"top-1/setup/{n}": b for n, b in new.items()}}
        with zipfile.ZipFile(d / "out.zip") as z:
            if z.testzip() or {n: z.read(n) for n in z.namelist()} != want:
                return "the zip does not hold the old and the new files"
        with tarfile.open(d / "out.tar.gz") as t:
            m = t.getmembers()
            if {i.name: t.extractfile(i).read() for i in m} != want:
                return "the tar does not hold the old and the new files"
            if [i.name for i in m if i.mode & 0o100] != ["top-1/game"]:
                return "the tar lost the program's right to run"
        got = [s and base64.b64decode(s) for s in json.loads((d / "saves_out.json").read_text())]
        for k, ((_, w), g) in enumerate(zip(saves, got)):
            if g != w:
                return f"save {k}: not what the game finds"
        if image and zlib.crc32((d / "image").read_bytes()) != int.from_bytes(bps.read_bytes()[-8:-4], "little"):
            return "the image is not the patch's"
    print("ok: zip, tar.gz, saves" + (", image" if image else ""))
    return None


if __name__ == "__main__":
    err = main(sys.argv[1] if len(sys.argv) > 1 else None)
    if err:
        print("FAIL: " + err)
        sys.exit(1)
