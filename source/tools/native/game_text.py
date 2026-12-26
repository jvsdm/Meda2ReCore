"""The game's own text in every language of the build (dialogue banks and the text tables: menus, battle, items...).

The game image holds one language (the build's text). A translation's text/ folder (Medabots-Translation/translation/
<lang>/text: bank_NN.json, tables/<label>.json, project/bank_NN.json; tools/text_port_toolkit.py) becomes
build_native/game_text_<tag>.c: one blob of strings and bank pointer arrays, laid out for GBA address BASE, and the
pointer slots of the image to set (gTextBankTables' banks, each table entry that differs from the image). At run time
port_game_text.c copies the language's blob to BASE and writes those slots (the image's values back for a language
without text/), so the dialogue and every table follow the Language option at once.

Uses ../Medabots/tools/text_build.py (TABLES, encode, raw_entry, portraits) so the encoding is the GBA build's.
"""
import json
import struct
import sys
from pathlib import Path

BASE = 0x09C00000          # above any image (the ROM region is 32 MB: port_mem.c); 4 MB for a language
LIMIT = 0x400000


def c_bytes(name, data):
    rows = [", ".join(str(v) for v in data[i:i + 32]) for i in range(0, len(data), 32)]
    return f"const uint8_t {name}[{max(len(data), 1)}] = {{\n" + ",\n".join(rows or ["0"]) + "\n};\n"


def sheet_tiles(png, n):
    """A graficos/ sheet (16 tiles a row) -> its first n tiles as [[64 RGB pixels]]."""
    from PIL import Image
    im = Image.open(png).convert("RGB")
    px = im.load()
    out = []
    for t in range(n):
        tx, ty = (t % 16) * 8, (t // 16) * 8
        if ty + 8 > im.height:
            return None
        out.append([px[tx + x, ty + y] for y in range(8) for x in range(8)])
    return out


def shifted(mine, ref):
    """The sheet has the game's size but its tiles are some places on (the J's CommonObjTilesLz: a shorter GAME OVER,
    all after it 4 tiles later): the game's frames and maps would show the wrong ones."""
    n = len(ref)
    drawn = [i for i in range(n) if len(set(ref[i])) > 1]
    same = lambda k: sum(1 for i in drawn if 0 <= i + k < n and list(mine[i + k]) == list(ref[i]))
    return max(same(k) for k in range(-16, 17) if k) > max(same(0), len(drawn) // 4)


def art(medabots, image, syms, lang_dir, gba_whole, report, tag):
    """The language's graphics sheets (ui_referencia/graficos/<gName>.png: all of them with gba_whole, the
    translation's GBA art being the Spain ROM's; else only <gName>_gba.png) -> [(source address, decompressed bytes)]:
    each pixel back to the index the game's own sheet (pt-BR's graficos, the USA's) has for that colour, the same
    size as the game's graphic. The decompressors hand these out instead (port_art_override)."""
    sys.path.insert(0, str(Path(medabots) / "tools"))
    from codecs_gba import malias_decompress, lz77_decompress
    if not lang_dir:
        return []
    graf = Path(lang_dir) / "ui_referencia" / "graficos"
    usa_dir = Path(lang_dir).parent / "pt-BR" / "ui_referencia" / "graficos"
    out, skipped, moved = [], [], []
    for name in sorted({f.stem[:-4] if f.stem.endswith("_gba") else f.stem for f in graf.glob("*.png")}):
        png = graf / f"{name}_gba.png"
        if not png.exists():
            if not gba_whole:
                continue
            png = graf / f"{name}.png"
        usa = usa_dir / f"{name}.png"
        sym = "g" + name
        if sym not in syms or not usa.exists():
            continue
        at = syms[sym][0] - 0x08000000
        if image[at:at + 2] == b"Le":
            data = bytes(malias_decompress(image, at)[0])
        elif image[at] == 0x10:
            data = bytes(lz77_decompress(image, at)[0])
        else:
            continue
        n = len(data) // 32
        mine, ref = sheet_tiles(png, n), sheet_tiles(usa, n)
        from PIL import Image
        if mine is None or ref is None or Image.open(png).size != Image.open(usa).size:
            skipped.append(name)
            continue
        if shifted(mine, ref):
            moved.append(name)
            continue
        votes = {}
        for t in range(n):
            for k in range(64):
                v = data[t * 32 + k // 2] >> 4 * (k & 1) & 15
                votes.setdefault(ref[t][k], {}).setdefault(v, 0)
                votes[ref[t][k]][v] += 1
        key = {c: max(vs, key=vs.get) for c, vs in votes.items()}
        new = bytearray(len(data))
        for t in range(n):
            for k in range(64):
                c = mine[t][k]
                if c not in key:
                    c = min(key, key=lambda q: sum((a - b) ** 2 for a, b in zip(q, c)))
                new[t * 32 + k // 2] |= key[c] << 4 * (k & 1)
        new[n * 32:] = data[n * 32:]
        if bytes(new) != data:
            out.append((syms[sym][0], bytes(new)))
    if gba_whole:   # graficos/<gName>.bin: the language's own data as it is (a tilemap laid out for its own tiles:
        # the J's ChoiceMenuLabelTilemap, いいえ from い twice), the same size as the game's once decompressed
        for f in sorted(graf.glob("*.bin")):
            sym = "g" + f.stem
            if sym not in syms:
                continue
            at = syms[sym][0] - 0x08000000
            if image[at:at + 2] == b"Le":
                data = bytes(malias_decompress(image, at)[0])
            elif image[at] == 0x10:
                data = bytes(lz77_decompress(image, at)[0])
            else:
                continue
            new = f.read_bytes()
            if len(new) != len(data):
                skipped.append(f.name)
            elif new != data:
                out.append((syms[sym][0], new))
    if skipped:
        report.append(f"graphics {tag}: another size than the game's, kept: {', '.join(skipped)}")
    if moved:
        report.append(f"graphics {tag}: laid out for other frames / maps than the game's, kept: {', '.join(moved)}")
    return out


NAME_TABLES = {"gMedabotNames": 120, "gMedapartNames": 480}   # 120 bots; 120 x head, right arm, left arm, legs
NAME_MAX = 13           # copy_bytes_short(gMedabotNames[...], medal.name, 0xE) (battle_bots.c): 13 bytes and FE

def build(medabots, image, syms, text_dir, tag, out, report, lang_dir=None, gba_whole=False):
    """Writes out (game_text_<tag>.c); text_dir None or missing = the image's own text (no slots)."""
    sys.path.insert(0, str(Path(medabots) / "tools"))
    import text_build as tb
    blob, fix = bytearray(), []

    def put(data, align=1):
        while len(blob) % align:
            blob.append(0)
        at = BASE + len(blob)
        blob.extend(data)
        return at

    def u32(addr):
        return struct.unpack_from("<I", image, addr - 0x08000000)[0]

    nb = nt = 0
    if text_dir and Path(text_dir).is_dir():
        text_dir = Path(text_dir)
        bank_tab = syms["gTextBankTables"][0]
        banks = tb.load_game_banks(text_dir)
        tb.portraits(banks, Path(medabots) / "data/story/text_portraits.json")
        proj = []
        for f in sorted((text_dir / "project").glob("bank_*.json")):
            d = json.loads(f.read_text(encoding="utf-8"))
            if f"sProjectTextBank{d['bank']}" in syms:   # the image has that project bank
                proj.append((d["bank"], [tb.encode(m, f"{f.name}[{i}]") for i, m in enumerate(d["messages"])]))
        for b, msgs in banks + proj:
            ptrs = [put(m) for m in msgs]
            arr = put(b"".join(struct.pack("<I", p) for p in ptrs + [0]), 4)
            fix.append((bank_tab + 4 * b, arr))
            nb += 1
        tables = tb.load_game_tables(text_dir / "tables") if (text_dir / "tables").is_dir() else {}
        skipped = []
        for label, _usa, count, end in tb.TABLES:
            if label not in tables or label not in syms:
                continue
            at = syms[label][0]
            for i, new in enumerate(tables[label][:count]):
                p = u32(at + 4 * i)
                if not 0x08000000 <= p < 0x0A000000:
                    continue
                if tb.raw_entry(image, p - 0x08000000, end) == new:
                    continue
                if label in tb.NAME_LIMIT and len(new) - 1 > tb.NAME_LIMIT[label]:
                    skipped.append(f"{label}[{i}]")
                    continue
                fix.append((at + 4 * i, put(new)))
                nt += 1
        # the Medabots' and Medaparts' names (not in text_build's TABLES: the same in English and Spanish; ja has its
        # own): text/names/<label>.json, by the image's ids up to the game's 120 bots
        for f in sorted((text_dir / "names").glob("*.json")) if (text_dir / "names").is_dir() else []:
            d = json.loads(f.read_text(encoding="utf-8"))
            label = d["table"]
            if label not in NAME_TABLES or label not in syms:
                raise SystemExit(f"{f.name}: no name table {label} (game_text.py NAME_TABLES)")
            if len(d["messages"]) != NAME_TABLES[label]:
                raise SystemExit(f"{f.name}: {label} has {NAME_TABLES[label]} names, came {len(d['messages'])}")
            at = syms[label][0]
            for i, m in enumerate(d["messages"]):
                new = tb.encode_entry(m, "FE", f"{f.name}[{i}]")
                if len(new) - 1 > NAME_MAX:
                    skipped.append(f"{label}[{i}]")
                    continue
                fix.append((at + 4 * i, put(new)))
                nt += 1
        if skipped:
            report.append(f"game text {tag}: too long for the game's buffer, kept: {', '.join(skipped)}")
    arts = art(medabots, image, syms, lang_dir, gba_whole, report, tag)
    ablob, alist = bytearray(), []
    for src, data in arts:
        alist.append((src, len(ablob), len(data)))
        ablob += data
    if len(blob) > LIMIT:
        raise SystemExit(f"game_text {tag}: {len(blob)} bytes, {LIMIT} fit")
    src = ["// generated by tools/native/game_text.py from the translation's text/ (do not edit)", "#include <stdint.h>", "",
           c_bytes(f"gPortGameTextBlob_{tag}", blob),
           f"const uint32_t gPortGameTextFix_{tag}[{max(len(fix), 1)}][2] = {{"
           + ", ".join(f"{{0x{a:08X}, 0x{v:08X}}}" for a, v in fix or [(0, 0)]) + "};",
           f"const int gPortGameTextLen_{tag} = {len(blob)}, gPortGameTextFixCount_{tag} = {len(fix)};",
           c_bytes(f"gPortGameArt_{tag}", ablob),
           f"const uint32_t gPortGameArtList_{tag}[{max(len(alist), 1)}][3] = {{"
           + ", ".join(f"{{0x{a:08X}, {o}, {n}}}" for a, o, n in alist or [(0, 0, 0)]) + "};",
           f"const int gPortGameArtCount_{tag} = {len(alist)};", ""]
    Path(out).write_text("\n".join(src), encoding="utf-8")
    return nb, nt, len(blob), len(alist)


def write_index(out, langs):
    """build_native/game_text.c: [(code, tag)] in gPortUiLangs' order."""
    src = ["// generated by tools/native/game_text.py (do not edit)", "#include <stdint.h>", '#include "port_game_text.h"', ""]
    for _c, t in langs:
        src += [f"extern const uint8_t gPortGameTextBlob_{t}[];", f"extern const uint32_t gPortGameTextFix_{t}[][2];",
                f"extern const int gPortGameTextLen_{t}, gPortGameTextFixCount_{t};",
                f"extern const uint8_t gPortGameArt_{t}[];", f"extern const uint32_t gPortGameArtList_{t}[][3];",
                f"extern const int gPortGameArtCount_{t};"]
    src.append("const struct PortGameText gPortGameTexts[] = {")
    src += [f'    {{"{c}", gPortGameTextBlob_{t}, &gPortGameTextLen_{t}, gPortGameTextFix_{t}, &gPortGameTextFixCount_{t}, gPortGameArt_{t}, gPortGameArtList_{t}, &gPortGameArtCount_{t}}},'
            for c, t in langs]
    src += ["};", f"const int gPortGameTextCount = {len(langs)};", f"const uint32_t gPortGameTextBase = 0x{BASE:08X};", ""]
    Path(out).write_text("\n".join(src), encoding="utf-8")
