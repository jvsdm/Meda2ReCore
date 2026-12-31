"""Builds the PC version (build_native/medabots.exe) from this tree.

Steps:
  1. the GBA ROM of this tree (tools/native/build_rom.py), unless --no-rom;
  2. src/**/*.c, platform/pc/*.c and the embedded Lua 5.4 (platform/pc/third_party/lua) with Clang, as a 64-bit
     program whose stored pointers are the GBA's 4 bytes (include/ptr32.h, tools/native/ptr32_ir.py);
  3. every symbol the C uses but does not define (data still in the ROM's .s files, RAM variables of
     symbols.ld) is set to its address in the GBA ELF (build_native/defsyms.s);
  4. link against SDL2 at a fixed image base (no relocation, so those absolute addresses stay valid);
  5. funcs.txt: GBA address -> native address of every function, for calls through pointers in the ROM data;
  6. patches/: the game image is never shipped. medabots.bps turns Medabots - Rokusho (USA) into this build's
     image; the other patches turn the other releases (Rokusho EU, Metabee USA/EU) into Rokusho (USA). The exe
     imports the player's ROM with them on first boot (platform/pc/port_import.c).

Toolchain: D:/build-tools/llvm-mingw-x86_64 and D:/build-tools/SDL2-2.32.10 (env MEDABOTS_NATIVE_CC, MEDABOTS_SDL2).

On Linux (x86-64) it makes build_native/medabots with the system's clang and lld, with --kit: the GBA side and the
translations are built on Windows and come in the kit. There MEDABOTS_NATIVE_CC is the folder of another clang,
MEDABOTS_SDL2 an SDL2 prefix (include/, lib/), default the system's, and MEDABOTS_SYSROOT an older system's root to
build for (tools/native/linux/).
"""
import argparse, hashlib, json, os, re, shutil, subprocess, sys
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import ptr32_ir

ROOT = Path(__file__).resolve().parents[2]
# the ../Medabots project (toolchain, ROM finder, data); env MEDABOTS_DIR when this tree is elsewhere (an Expanded
# tree generated under ../Medabots/build/scratch)
MEDABOTS = Path(os.environ.get("MEDABOTS_DIR", ROOT.parent / "Medabots"))
OUT = ROOT / "build_native"
OBJ = OUT / "obj"
WIN = sys.platform == "win32"
CCDIR = Path(os.environ.get("MEDABOTS_NATIVE_CC", "D:/build-tools/llvm-mingw-x86_64/bin" if WIN else "/usr/bin"))
SDL = Path(os.environ.get("MEDABOTS_SDL2", "D:/build-tools/SDL2-2.32.10/x86_64-w64-mingw32" if WIN else "/usr"))
ARM_NM = MEDABOTS / "tools/arm-gcc/bin/arm-none-eabi-nm.exe"
CC, NM = (str(CCDIR / "clang.exe"), str(CCDIR / "llvm-nm.exe")) if WIN else (str(CCDIR / "clang"), "nm")
EXE_NAME = "medabots.exe" if WIN else "medabots"
CFLAGS = ["-O2", "-g", "-std=gnu89", "-DPORTABLE", "-DPORT_PTR32", "-fms-extensions", "-funsigned-char",
          "-fno-strict-aliasing", "-fwrapv", "-fno-omit-frame-pointer", "-I", "include", "-w",
          # a wrong pointer width between two declarations is only a warning for C: here it stops the build
          "-Werror=incompatible-pointer-types", "-Werror=int-conversion", "-Werror=incompatible-function-pointer-types"]
# The program sits at a fixed address above the GBA areas (0x02000000-0x0A000000; it may grow past 28 MB) and is never
# relocated: the GBA addresses linked into it stay valid. Its memory is below 2 GB, so an address fits the 4 bytes of a
# stored pointer: Windows gives a program without high-entropy ASLR its stack and heap from the bottom up,
# port_os_linux.c arranges it on Linux. (Not /LARGEADDRESSAWARE:NO: that moves the system's DLLs too, and a thread
# another program starts in this one, an overlay's or Ctrl+C's, would jump to where they are not.)
if WIN:
    ARCH = ["-fno-auto-import"]
    CFLAGS += ["-mno-ms-bitfields", "-I", str(SDL / "include")]
    LDFLAGS = ["-L", str(SDL / "lib"), "-lSDL2", "-lm", "-lcomdlg32", "-Wl,--disable-dynamicbase", "-Wl,--nxcompat",
               "-Wl,--disable-high-entropy-va", "-Wl,--image-base,0x10000000", "-mconsole"]
else:
    root = os.environ.get("MEDABOTS_SYSROOT")
    ARCH = ["--target=x86_64-linux-gnu", "-fno-pie", *([f"--sysroot={root}"] if root else [])]
    CFLAGS += ["-I", str(SDL / "include")] if "MEDABOTS_SDL2" in os.environ else []
    LDFLAGS = [*ARCH, "-no-pie", "-fuse-ld=lld", *(["-L", str(SDL / "lib")] if "MEDABOTS_SDL2" in os.environ else []),
               "-lSDL2", "-lm", "-lpthread", "-Wl,--image-base=0x10000000", "-Wl,-z,noexecstack", "-Wl,-rpath,$ORIGIN/lib"]




def make_defines():
    """The -D flags of the Makefile's CPPFLAGS (an Expanded tree sets NUM_MEDABOTS and the EXP_* options there)."""
    for line in (ROOT / "Makefile").read_text(errors="ignore").splitlines():
        if line.startswith("CPPFLAGS") and ":=" in line:
            return [t for t in line.split(":=", 1)[1].split() if t.startswith("-D")]
    return []


CFLAGS += make_defines()


def env():
    e = dict(os.environ)
    e["PATH"] = str(CCDIR) + os.pathsep + e.get("PATH", "")
    return e


def run(cmd, **kw):
    r = subprocess.run(cmd, cwd=ROOT, env=env(), capture_output=True, text=True, **kw)
    return r


def compile_all(force):
    OBJ.mkdir(parents=True, exist_ok=True)
    srcs = sorted(ROOT.glob("src/**/*.c")) + sorted(ROOT.glob("platform/pc/*.c")) + sorted(ROOT.glob("platform/pc/third_party/*.c")) + sorted(ROOT.glob("platform/pc/third_party/lua/*.c")) + sorted(OUT.glob("ui_text*.c")) + sorted(OUT.glob("game_text*.c")) + [OUT / "name_grid.c", OUT / "rulesets.c", OUT / "form_panel.c", OUT / "wide_scenes.c", OUT / "mod_tables.c", OUT / "pack_ids.c", OUT / "kana_font.c"]
    newest_h = max(p.stat().st_mtime for p in list(ROOT.glob("include/**/*.h")) + list(ROOT.glob("platform/pc/*.h")))
    # another compiler, other flags or other corrections: every object is old, whatever its date
    how = hashlib.sha1("\n".join([run([CC, "--version"]).stdout, *ARCH, *CFLAGS,
                                  Path(ptr32_ir.__file__).read_text(encoding="utf-8")]).encode()).hexdigest()
    made = OBJ / "made_with.txt"
    if not made.exists() or made.read_text() != how:
        force = True
        made.unlink(missing_ok=True)
    jobs = []
    for s in srcs:
        rel = s.relative_to(ROOT).as_posix()
        o = OBJ / (rel.replace("/", "_")[:-2] + ".o")
        if force or not o.exists() or o.stat().st_mtime < max(s.stat().st_mtime, newest_h):
            jobs.append((rel, o))
    failed = []

    def one(job):
        rel, o = job
        extra = ["-I", "platform/pc"] if rel.startswith(("platform/", "build_native/")) else []
        if rel.startswith("platform/pc/third_party/lua/") or rel.endswith("stb_vorbis.c"):   # Lua 5.4 (MIT): its own flags, none of the game's
            r = run([CC, "-c", *ARCH, "-O2", "-g", "-std=gnu99", "-w", rel, "-o", str(o)])
        else:
            # three steps, with ptr32_ir.py's corrections between them: read the C, optimise, make the code
            ir, raw = o.with_suffix(".ll"), ["-Xclang", "-disable-llvm-passes"]
            ll = ["-S", "-emit-llvm", "-o", str(ir)]
            for args, then in (([*raw, "-fno-discard-value-names", *CFLAGS, *extra, *ll, rel], ptr32_ir.before),
                               (["-O2", "-w", *ll, "-x", "ir", str(ir)], ptr32_ir.fix),
                               (["-O2", "-w", *raw, "-c", "-o", str(o), "-x", "ir", str(ir)], None)):
                r = run([CC, *ARCH, *args])
                if r.returncode:
                    break
                if then:
                    ir.write_text(then(ir.read_text(encoding="utf-8")), encoding="utf-8", newline="\n")
                else:
                    ir.unlink()
        if r.returncode:
            failed.append((rel, r.stderr))

    with ThreadPoolExecutor(os.cpu_count() or 4) as ex:
        list(ex.map(one, jobs))
    for rel, err in failed:
        print(err)
    print(f"compiled {len(jobs)} of {len(srcs)} files, {len(failed)} failed")
    if not failed:
        made.write_text(how)
    return not failed, [OBJ / (s.relative_to(ROOT).as_posix().replace("/", "_")[:-2] + ".o") for s in srcs]


KIT = None   # --kit: the source build kit's folder (tools/native/build_kit.py): the GBA build's symbols come from it


def kit_symbols():
    """arm_syms.tsv of the kit: name -> (address, type, is data)."""
    rows = {}
    for line in (KIT / "arm_syms.tsv").read_text(encoding="utf-8").splitlines():
        name, addr, t, data = line.split("\t")
        rows[name] = (int(addr, 16), t, data == "1")
    return rows


def arm_symbols():
    """name -> (address, type) from the GBA ELF."""
    if KIT:
        return {n: (a, t) for n, (a, t, _) in kit_symbols().items()}
    r = subprocess.run([str(ARM_NM), str(ROOT / "medabots_rokusho.elf")], capture_output=True, text=True)
    syms = {}
    for line in r.stdout.splitlines():
        p = line.split()
        if len(p) == 3:
            syms.setdefault(p[2], (int(p[0], 16), p[1]))
    return syms


def mod_tables(src, out):
    """build_native/mod_tables.json (../Medabots/tools/decomp_expand.py --mod-slots: the per-bot and per-part tables)
    -> mod_tables.c with each table's address, for port_mods.c to copy rows into the mods' slots. No json: no table."""
    rows = json.loads(src.read_text(encoding="utf-8")) if src.exists() else []
    arm = arm_symbols() if rows else {}
    lines = ["// Generated by tools/native/build.py from mod_tables.json: the tables a mod's bot gets a row in.",
             '#include "port_mods.h"', "const struct PortModTable gPortModTables[] = {"]
    for r in rows:
        lines.append(f'    {{"{r["symbol"]}", 0x{arm[r["symbol"]][0]:08X}u, {r["row_bytes"]}, {r["rows"]}}},')
    lines += ['    {0, 0, 0, 0}', "};", f"const int gPortModTableCount = {len(rows)};", ""]
    out.write_text("\n".join(lines), encoding="utf-8")
    return f"{len(rows)} tables" if rows else "no mod slots in this image"


def data_symbols():
    """name -> True if the GBA map puts it in a data object (or assigns it an address), False for code objects."""
    if KIT:
        return {n: d for n, (_, _, d) in kit_symbols().items()}
    owner, cur = {}, None
    sec = re.compile(r"\s*\.\S*\s+0x[0-9a-f]+\s+0x[0-9a-f]+\s+(\S+)$")
    sym = re.compile(r"\s+0x([0-9a-f]{8})\s+([A-Za-z_]\w*)\s*$")
    for line in open(ROOT / "medabots_rokusho.map", errors="ignore"):
        m = sec.match(line)
        if m:
            cur = m.group(1)
            continue
        m = sym.match(line)
        if m and cur:
            owner[m.group(2)] = bool(re.match(r"build/(data|graphics|sound|asm/maps_|asm/expansion\.o|asm/\w+_project\.o)", cur))
    return owner


def write_defsyms(objs, arm):
    data_owner = data_symbols()
    defined, undefined = set(), set()
    for line in run([NM, *map(str, objs)]).stdout.splitlines():
        p = line.split()
        if len(p) == 2 and p[0] == "U":
            undefined.add(p[1])
        elif len(p) == 3 and p[1] in "TDBRC":
            defined.add(p[2])
    lines, missing = [], []
    for u in sorted(undefined - defined):
        name = u
        # gPortRom_<name>: the GBA ELF's <name> when the port's C defines <name> itself (a bigger table filled from
        # the game's at boot, e.g. the Medals' in platform/pc/port_medals_wide.c)
        if name.startswith("gPortRom_") and name[9:] in arm:
            lines.append(f".globl {u}\n.set {u}, 0x{arm[name[9:]][0]:08X}")
            continue
        # Only data (the data / graphics / sound / map .s files and the addresses of symbols.ld): code the C does not
        # define (memset, the BIOS calls, ...) comes from the PC libraries or platform/pc.
        if name in arm and data_owner.get(name, True):
            lines.append(f".globl {u}\n.set {u}, 0x{arm[name][0]:08X}")
        else:
            missing.append(u)
    (OUT / "defsyms.s").write_text("\n".join(lines) + "\n")
    print(f"{len(lines)} symbols taken from the GBA build")
    return missing


def write_funcs(exe, arm):
    native = {}
    dup = set()
    for line in run([NM, str(exe)]).stdout.splitlines():
        p = line.split()
        if len(p) == 3 and p[1] in "Tt":
            name = p[2]
            if name in native:
                dup.add(name)
            native[name] = int(p[0], 16)
    # Names for the watchdog's stack dumps.
    syms = sorted(native.items(), key=lambda kv: kv[1])
    (OUT / "native.txt").write_text("".join(f"{a:08X} {n}\n" for n, a in syms))
    rows = []
    for name, (addr, t) in arm.items():
        if t in "Tt" and name in native and name not in dup and 0x08000000 <= addr < 0x0A000000:
            rows.append(f"{addr:08X} {native[name]:08X} {name}")
    (OUT / "funcs.txt").write_text("\n".join(sorted(rows)) + "\n")
    print(f"funcs.txt: {len(rows)} functions ({len(dup)} names ambiguous on PC)")


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--no-rom", action="store_true", help="reuse the GBA ROM / ELF already built")
    ap.add_argument("--kit", type=Path, help="build from the public source with the source build kit "
                                            "(tools/native/build_kit.py; SOURCE.md): no GBA build, no translations")
    ap.add_argument("--force", action="store_true")
    ap.add_argument("--ui-font", default=os.environ.get("MEDABOTS_UI_FONT", "original"),
                    help="TTF[@weight[,width]] for the screens' tile-drawn hints (tools/native/ui_text.py; PC only, "
                         "the ROM does not change); default original, or env MEDABOTS_UI_FONT")
    ap.add_argument("--ui-text", help="the screens' strings ('name = text'); default the game's English text")
    ap.add_argument("--lang", help="translation: the screens' strings from Medabots-Translation/translation/<lang>/"
                                   "ui_text.txt (next to this tree or one of its parents, or env MEDABOTS_TRANSLATION), "
                                   "and the screens' art edited in ui_referencia/telas/<screen>/bg<n>.png")
    ap.add_argument("--langs", help="with --lang: only these translations (comma separated) besides --lang")
    ap.add_argument("--ui-style", default="hd", help="hd (text layer at the window's resolution), or tiles drawn at the GBA's: sharp, sharp-flat, smooth (tools/native/ui_text.py)")
    ap.add_argument("--ui-cap", type=float, default=4.0,
                    help="hd: capital height of the hints in GBA pixels (default 4: 5 looked too big at 4x, user 07/12)")
    ap.add_argument("--ui-msg-cap", type=float, default=5.4,
                    help="hd: capital height of the message text, the sprite font's text and the Yes / No in GBA pixels "
                         "(default 5.4; 0 = the game's fonts)")
    ap.add_argument("--ui-title-font", default=os.environ.get("MEDABOTS_UI_TITLE_FONT"),
                    help="hd: TTF[@weight[,width]] of the screens' titles (MEDALS, MEDABOTS...; default: --ui-font)")
    ap.add_argument("--ui-titles", choices=("hd", "art"), default=os.environ.get("MEDABOTS_UI_TITLES", "hd"),
                    help="hd: the titles drawn at the window's resolution from ui_text.txt; art: the game's title art "
                         "(or the translation's edited art in ui_referencia/telas)")
    ap.add_argument("--ui-label-font", default=os.environ.get("MEDABOTS_UI_LABEL_FONT"),
                    help="hd: TTF[@weight[,width]] of the coloured skill labels (default: --ui-font)")
    ap.add_argument("--ui-press-font", default=os.environ.get("MEDABOTS_UI_PRESS_FONT"),
                    help="hd: TTF[@weight[,width]] of the title screen's PRESS START (default: --ui-label-font)")
    ap.add_argument("--ui-msg-font", default=os.environ.get("MEDABOTS_UI_MSG_FONT"),
                    help="hd: TTF[@weight[,width]] of the message text (default: --ui-font)")
    ap.add_argument("--ui-msg-faces", default=os.environ.get("MEDABOTS_UI_MSG_FACES"),
                    help="hd: the dialogue's faces the options offer, NAME=TTF[@weight[,width]][!px=em,cap] separated "
                         "by ';' (the first is the default; !px: a pixel font, em and capital height in font units)")
    ap.add_argument("--ui-kana-font", default=os.environ.get("MEDABOTS_UI_KANA_FONT"),
                    help="hd: TTF[@weight] of the kana page's letters the lines', menus' and dialogue's fonts lack "
                         "(a Japanese font: Noto Sans JP)")
    ap.add_argument("--ui-kana-title-font", default=os.environ.get("MEDABOTS_UI_KANA_TITLE_FONT"),
                    help="hd: TTF[@weight] of the titles' kana (default --ui-kana-font)")
    ap.add_argument("--ui-kana-pixel-fonts", default=os.environ.get("MEDABOTS_UI_KANA_PIXEL_FONTS"),
                    help="hd: the pixel faces' kana, EM=TTF separated by ';' (Fusion Pixel ja: 8=...8px...;10=...10px...)")
    ap.add_argument("--ui-icons", default=os.environ.get("MEDABOTS_UI_ICONS"),
                    help="hd: folder of Switch Button Icons [Essential pack] (CC BY 4.0): the GBA button icons become Switch ones")
    ap.add_argument("--ui-icons-kenney", default=os.environ.get("MEDABOTS_UI_ICONS_KENNEY"),
                    help="hd: folder of Kenney's Input Prompts (CC0): adds the Xbox, PlayStation and keyboard sets "
                         "(chosen at run time: --buttons, Auto by the last device)")
    a = ap.parse_args()
    if not WIN and not a.kit:
        sys.exit("on Linux: --kit <folder> (tools/native/build_kit.py makes it on Windows)")
    if a.kit:
        return build_from_kit(a.kit.resolve(), a.force)
    # the languages: with --lang, every translation next to it (Medabots-Translation/translation/<lang>/ui_text.txt;
    # --lang is the one shown first, the options screen changes it); else one, --ui-text or the game's English
    langs = []   # [(code, ui_text.txt, art_dir)]
    if a.lang and not a.ui_text:
        roots = [Path(os.environ["MEDABOTS_TRANSLATION"])] if os.environ.get("MEDABOTS_TRANSLATION") else []
        roots += [d / "Medabots-Translation" for d in ROOT.parents]
        root = next((r for r in roots if (r / "translation" / a.lang / "ui_text.txt").exists()), None)
        if not root:
            sys.exit(f"--lang {a.lang}: no translation/{a.lang}/ui_text.txt in Medabots-Translation")
        for d in sorted((root / "translation").iterdir()):
            if (d / "ui_text.txt").exists() and (not a.langs or d.name in a.langs.split(",") or d.name == a.lang):
                langs.append((d.name, str(d / "ui_text.txt"), d / "ui_referencia" / "telas"))
        print("ui_text: " + ", ".join(c for c, _, _ in langs) + f" (shown first: {a.lang})")
    else:
        langs = [(a.lang or "en-US", a.ui_text, None)]
    if not a.no_rom:
        if subprocess.run([sys.executable, str(ROOT / "tools/native/build_rom.py")], cwd=ROOT).returncode:
            sys.exit("GBA build failed")
    OUT.mkdir(exist_ok=True)
    for old in OUT.glob("ui_text*.c"):
        old.unlink()
    sys.path.insert(0, str(ROOT / "tools/native"))
    import ui_text
    for code, text, art_dir in langs:
        out = OUT / f"ui_text_{ui_text.lang_tag(code)}.c"
        done = ui_text.generate(out, a.ui_font, text, a.ui_style, a.ui_cap, a.ui_msg_cap,
                                msg_font=a.ui_msg_font, icons_dir=a.ui_icons, icons_kenney=a.ui_icons_kenney,
                                art_dir=art_dir, label_font=a.ui_label_font, title_font=a.ui_title_font,
                                titles=a.ui_titles, press_font=a.ui_press_font,
                                msg_faces=a.ui_msg_faces,
                                kana_fonts={"smooth": a.ui_kana_font, "title": a.ui_kana_title_font,
                                            "pixel": {int(e): f for e, _, f in (x.partition("=") for x in
                                                      (a.ui_kana_pixel_fonts or "").split(";") if x)}})
        ui_text.as_language(out, code)
        print(f"{out.name}: {Path(a.ui_font.split('@')[0]).name} ({', '.join(done)})" if done else f"{out.name}: original")
    # the name entry's grid: the Spain ROM's (two pages, the abc / ABC box) in every language
    import name_grid
    import kana_font
    nt, nb, ne, np_ = name_grid.generate((ROOT / "baserom.gba").read_bytes(),
                                         name_grid.find_art([d for _, _, d in langs]), OUT / "name_grid.c",
                                         kana_font.find([d.parent.parent for _, _, d in langs if d]), MEDABOTS)
    print(f"name_grid.c: {np_} pages, {nt} tiles, {nb} box cells (worst colour error {ne})" if np_
          else "name_grid.c: the USA grid")
    # the Medachange form's armour panel: one bar (the translation's telas/BattleAttack/bg1_medachange.png)
    import form_panel
    ft, fc = form_panel.generate(form_panel.find_art([d for _, _, d in langs]), OUT / "form_panel.c")
    print(f"form_panel.c: {ft} tiles, {fc} cells" if ft else "form_panel.c: no art (the form keeps the four bars)")
    # the rulesets: which ones this image plays, their encounter lists (../Medabots/data)
    import rulesets
    for ln in rulesets.generate(MEDABOTS, ROOT / "include/constants/bots_generated.h", OUT / "rulesets.c"):
        print("rulesets.c: " + ln)
    # the widescreen's scenes: actors moved 4 tiles out where they appear / vanish on the wide sides
    import wide_scenes
    for ln in wide_scenes.generate(MEDABOTS, (ROOT / "medabots_rokusho.gba").read_bytes(), arm_symbols()["gMapScripts"][0],
                                   Path(__file__).with_name("wide_scenes.json"), OUT / "wide_scenes.c"):
        print("wide_scenes.c: " + ln)
    print("mod_tables.c: " + mod_tables(OUT / "mod_tables.json", OUT / "mod_tables.c"))
    write_pack_ids()
    ui_text.write_languages(OUT / "ui_text.c", [c for c, _, _ in langs], a.lang or langs[0][0])
    # the game's own text (dialogue, tables) in each language: translation/<lang>/text (tools/native/game_text.py)
    import game_text
    for old in OUT.glob("game_text*.c"):
        old.unlink()
    arm, img, notes = arm_symbols(), (ROOT / "medabots_rokusho.gba").read_bytes(), []
    for code, _text, art_dir in langs:
        tag = ui_text.lang_tag(code)
        tdir = art_dir.parent.parent / "text" if art_dir else None
        ldir = art_dir.parent.parent if art_dir else None
        whole = bool(ldir) and any(l.split("=", 1)[0].strip() == "gba_art" and l.split("=", 1)[1].strip() == "telas"
                                   for l in (ldir / "ui_text.txt").read_text(encoding="utf-8").splitlines() if "=" in l)
        nb, nt, n, na = game_text.build(MEDABOTS, img, arm, tdir, tag, OUT / f"game_text_{tag}.c", notes, ldir, whole)
        print(f"game_text_{tag}.c: " + (f"{nb} banks, {nt} table texts, {n} B" if nb or nt else "the image's text")
              + f", {na} graphics")
    for n in notes:
        print("warning: " + n)
    game_text.write_index(OUT / "game_text.c", [(c, ui_text.lang_tag(c)) for c, _, _ in langs])
    # the unified text's kana page: the Medarot 2 Core's fonts, from a translation's kana/ (tools/native/kana_font.py)
    import kana_font
    kdir, kt = kana_font.generate([d.parent.parent for _, _, d in langs if d], OUT / "kana_font.c", MEDABOTS)
    print(f"kana_font.c: {kt} sprite tiles ({kdir})" if kdir else "kana_font.c: no kana fonts (blank)")
    ok, objs = compile_all(a.force)
    if not ok:
        sys.exit(1)
    arm = arm_symbols()
    missing = write_defsyms(objs, arm)
    # The rest (C library, SDL, Windows) comes from the libraries at link time.
    exe = OUT / EXE_NAME
    r = run([CC, "-o", str(exe), *map(str, objs), str(OUT / "defsyms.s"), *LDFLAGS])
    if r.returncode:
        print(r.stdout, r.stderr)
        sys.exit("link failed")
    write_funcs(exe, arm)
    shutil.copy2(SDL / "bin/SDL2.dll", OUT)
    shutil.copy2(ROOT / "medabots_rokusho.gba", OUT)   # dev only: the release ships patches/, never this
    (OUT / "portable.txt").write_text("saves and cache next to the exe (dev build)" + chr(10))
    write_patches()
    if (ROOT / "mods_example").is_dir():   # the sample mod (docs/MODS.md): copied into mods/ to try it
        shutil.copytree(ROOT / "mods_example", OUT / "mods_example", dirs_exist_ok=True)
    print(f"ok: {exe}")


def build_from_kit(kit, force):
    """The exe from this source and the kit: its generated C, its symbols and -D options, its patches and packs.
    The player's ROM is read on first boot, as with the release."""
    global KIT
    KIT = kit
    if not (kit / "arm_syms.tsv").exists():
        sys.exit(f"--kit {kit}: no arm_syms.tsv (make it with tools/native/build_kit.py)")
    print((kit / "KIT.txt").read_text(encoding="utf-8").strip())
    own = make_defines()
    CFLAGS[:] = [c for c in CFLAGS if c not in own] + (kit / "cppflags.txt").read_text(encoding="utf-8").split()
    OUT.mkdir(exist_ok=True)
    for f in (kit / "generated").glob("*.c"):
        shutil.copy2(f, OUT / f.name)
    hdr = ROOT / "include/constants/bots_generated.h"
    if not hdr.exists() or hdr.read_bytes() != (kit / "include/constants/bots_generated.h").read_bytes():
        shutil.copy2(kit / "include/constants/bots_generated.h", hdr)
    ok, objs = compile_all(force)
    if not ok:
        sys.exit(1)
    arm = arm_symbols()
    missing = write_defsyms(objs, arm)
    exe = OUT / EXE_NAME
    r = run([CC, "-o", str(exe), *map(str, objs), str(OUT / "defsyms.s"), *LDFLAGS])
    if r.returncode:
        print(r.stdout, r.stderr)
        sys.exit("link failed")
    write_funcs(exe, arm)
    if WIN:
        shutil.copy2(SDL / "bin/SDL2.dll", OUT)
    for d in ("patches", "packs"):
        (OUT / d).mkdir(exist_ok=True)
        for f in (kit / d).iterdir():
            shutil.copy2(f, OUT / d / f.name)
    (OUT / "portable.txt").write_text("saves and cache next to the exe (source build)" + chr(10))
    if (ROOT / "mods_example").is_dir():
        shutil.copytree(ROOT / "mods_example", OUT / "mods_example", dirs_exist_ok=True)
    print(f"ok: {exe} (on first run it asks for your ROM)")


def write_packs(img):
    """The packs (docs/superpowers/specs/2026-12-10-pacotes-rom-design.md): build_native/packs/<pack>.<version>.rcp
    and build_native/base.gba, the image without the Shingata / Navi pieces (tools/native/pack_recipe.py; slow, so
    only when the image changed: packs/image.crc). Returns the base image, or the image itself when the packs' ROMs
    are not here (that build is not for a release: package.py's audit refuses its patch)."""
    import zlib
    import pack_recipe
    pk = OUT / "packs"
    stamp, base = pk / "image.crc", OUT / "base.gba"
    crc = f"{zlib.crc32(img):08x}"
    if stamp.exists() and stamp.read_text().strip() == crc and base.exists():
        return base.read_bytes()
    missing = [f for spec in pack_recipe.PACKS.values() for f in spec["versions"].values()
               if not (MEDABOTS / f).exists()]
    if missing:
        print(f"packs: no {missing[0]} here: the patch keeps the packs' content (not for a release)")
        return img
    pk.mkdir(exist_ok=True)
    pack_recipe.build(ROOT, pk, base, log=lambda m: print("packs: " + m))
    stamp.write_text(crc + chr(10))
    return base.read_bytes()


def write_pack_ids():
    """build_native/pack_ids.c: each pack's bot ids (the tree's bot_ids.json: shingata/*, navi/*), for the exe."""
    ids = json.loads((ROOT / "bot_ids.json").read_text(encoding="utf-8")) if (ROOT / "bot_ids.json").exists() else {}
    rows = []
    for pack in ("shingata", "navi"):
        v = sorted(i for k, i in ids.items() if k.startswith(pack + "/"))
        if v:
            assert v == list(range(v[0], v[-1] + 1)), f"{pack}: ids not in one run"
            rows.append(f'    {{"{pack}", {v[0]}, {v[-1]}}},')
    (OUT / "pack_ids.c").write_text(
        "// generated by tools/native/build.py from bot_ids.json: each pack's bot ids (platform/pc/port_packs.c)\n"
        '#include "port_packs.h"\n'
        "const struct PortPackIds gPortPackIds[] = {\n" + "\n".join(rows) + "\n    {0, 0, 0}\n};\n",
        encoding="utf-8")


def write_patches():
    """patches/medabots.bps (Rokusho USA -> the base image: the game without the packs' pieces) and the release
    converters, rebuilt when the image changes."""
    sys.path.insert(0, str(MEDABOTS / "tools"))
    import zlib
    from make_bps import create, apply
    import roms
    pdir = OUT / "patches"
    pdir.mkdir(exist_ok=True)
    img = write_packs((ROOT / "medabots_rokusho.gba").read_bytes())
    main = pdir / "medabots.bps"
    if not main.exists() or int.from_bytes(main.read_bytes()[-8:-4], "little") != zlib.crc32(img):
        if not roms.has_rom("rokusho_us"):
            print("patches: no Medabots - Rokusho (USA) ROM to diff against; skipped")
            return
        src = roms.rom_bytes("rokusho_us")
        p = create(src, img)
        assert apply(src, p) == img
        main.write_bytes(p)
        print(f"patches/medabots.bps: {len(p):,} B")
    for alt_sha, (name, want, patch) in roms.ALTERNATIVES.items():
        if want == "rokusho_us":
            shutil.copy2(roms.CONVERT_DIR / patch, pdir / patch)


if __name__ == "__main__":
    main()
