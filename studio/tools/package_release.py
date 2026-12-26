"""The Meda2Studio release file: meda2studio-<version>-win-x64.zip, unzipping to meda2recore-<version>/studio next to
the game of the same release (the two always go together: NativeBuild refuses Play when the versions differ).

    py -3.12 tools/package_release.py --out DIR [--version 1.0]

  1. dotnet publish (self-contained, one compressed exe, no pdb);
  2. glossary/: the Glossary's tables from Medabots-Translation (es, pt-BR, ja names taken from the games' own ROMs
     and public sources; StudioSettings uses it when there is no translation project);
  3. README.txt, LEIAME.txt, THIRD_PARTY.txt from tools/release/;
  4. Medabots-Native/tools/native/release_audit.py against every ROM (no game bytes in it), then the zip.
The version is the csproj's <Version>; Medabots-Native's PORT_VERSION must be the same.
"""
import argparse
import os
import re
import shutil
import subprocess
import sys
import zipfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
BRAIN = ROOT.parent
TRANSLATION = BRAIN / "Medabots-Translation" / "translation"
AUDIT = BRAIN / "Medabots-Native" / "tools" / "native" / "release_audit.py"
ROMS = BRAIN / "Medabots"
DOTNET = Path(os.environ.get("LOCALAPPDATA", "")) / "dotnet10" / "dotnet.exe"
# Glossary.Tables, and the Japanese bot and part names (Glossary.JapaneseNames)
TABLES = ("gMedalNames", "gSkillNames", "gLegTypeNames", "gSkillTypeNames", "gAttributeNames", "gMedaforceNames",
          "gItemNames", "gTownMapPlaceNames", "gPartKindNames", "gBattlefieldNames", "gOpponentNames")
NAMES = ("gMedabotNames", "gMedapartNames")


def version():
    s = (ROOT / "src/Medabots.Studio/Medabots.Studio.csproj").read_text(encoding="utf-8")
    return re.search(r"<Version>([^<]+)</Version>", s).group(1)


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--out", required=True)
    a = ap.parse_args()
    v = version()
    out = Path(a.out).resolve()
    stage = out / "studio_stage"
    studio = stage / f"meda2recore-{v}" / "studio"
    if stage.exists():
        shutil.rmtree(stage)
    env = dict(os.environ, DOTNET_ROOT=str(DOTNET.parent))
    subprocess.run([str(DOTNET), "publish", "src/Medabots.Studio", "-c", "Release", "-r", "win-x64", "--self-contained", "true",
                    "-p:PublishSingleFile=true", "-p:IncludeNativeLibrariesForSelfExtract=true",
                    "-p:EnableCompressionInSingleFile=true", "-p:DebugType=none", "-o", str(studio)],
                   cwd=ROOT, env=env, check=True)
    for p in studio.glob("*.pdb"):
        p.unlink()
    for lang in ("es", "pt-BR", "ja"):
        for folder, tables in (("tables", TABLES), ("names", NAMES if lang == "ja" else ())):
            for t in tables:
                src = TRANSLATION / lang / "text" / folder / f"{t}.json"
                dst = studio / "glossary" / "translation" / lang / "text" / folder / src.name
                dst.parent.mkdir(parents=True, exist_ok=True)
                shutil.copy(src, dst)
    for f in ("README.txt", "LEIAME.txt", "THIRD_PARTY.txt"):
        s = (ROOT / "tools/release" / f).read_text(encoding="utf-8").replace("\r\n", "\n").replace("{VERSION}", v)
        (studio / f).write_text(s.replace("\n", "\r\n"), encoding="utf-8", newline="")
    roms = [r for r in sorted(ROMS.glob("*.gba")) if "editada" not in r.name]
    r = subprocess.run([sys.executable, str(AUDIT), str(stage), *sum((["--rom", str(x)] for x in roms), [])])
    if r.returncode:
        raise SystemExit("the audit found game data: no package")
    z = out / f"meda2studio-{v}-win-x64.zip"
    with zipfile.ZipFile(z, "w", zipfile.ZIP_DEFLATED, compresslevel=9) as zf:
        for p in sorted(stage.rglob("*")):
            if p.is_file():
                zf.write(p, p.relative_to(stage))
    print(f"{z} ({z.stat().st_size // 1024} KB)")
    return 0


if __name__ == "__main__":
    sys.exit(main())
