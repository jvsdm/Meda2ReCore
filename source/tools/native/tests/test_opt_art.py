"""The translation's edited title art reaches its screen (tools/native/ui_text.py opt_art): bg1_<lang>_mods.png the
options' MODS tab (gPortOptArt 5), bg1_<lang>_<continuar|novojogo|zerado|regras>.png the save screens' titles (the finished
save's also <new game word>+, as novojogo+ / partidanueva+ / newgame+)
(gPortOptArt 6-9: CONTINUE, NEW GAME, the finished save, RULES; src/menu/save_slots.c), in pt-BR, es and en-US words;
a file of none of them reaches no screen, and the field menu's / team pick's labels stay after them.

Usage: py -3.12 tools/native/tests/test_opt_art.py <tree>   (the tree's medabots_rokusho.gba: the palette; the
pt-BR translation's bg1_ptbr_jogo.png as a picture)."""
import shutil
import sys
import tempfile
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import ui_text as U  # noqa: E402

SRC = Path(__file__).resolve().parents[4] / "Medabots-Translation/translation/pt-BR/ui_referencia/telas/OptionsScreen"
CASES = {  # lang folder, its file tag -> {file word: gPortOptArt index}
    ("pt-BR", "ptbr"): {"mods": 5, "continuar": 6, "novojogo": 7, "zerado": 8, "novojogo+": 8, "regras": 9},
    ("pt-BR", "pt-BR"): {"regras": 9},
    ("es", "es"): {"mods": 5, "continuar": 6, "nuevapartida": 7, "partidanueva": 7, "terminado": 8,
                   "partidanueva+": 8, "reglas": 9},
    ("en-US", "en-US"): {"mods": 5, "continue": 6, "newgame": 7, "finished": 8, "newgame+": 8, "rules": 9},
}


def main(tree):
    rom = (Path(tree) / "medabots_rokusho.gba").read_bytes()
    pic = SRC / "bg1_ptbr_jogo.png"
    if not pic.exists():
        return f"no {pic}"
    tmp = Path(tempfile.mkdtemp(prefix="mb_optart_"))
    try:
        for (lang, tag), words in CASES.items():
            for only in list(words) + ["nada"]:
                root = tmp / f"{tag}_{only}" / lang
                d = root / "ui_referencia/telas/OptionsScreen"
                d.mkdir(parents=True)
                shutil.copy(pic, d / f"bg1_{tag}_{only}.png")
                out = U.opt_art(rom, root / "ui_referencia/telas", [])
                if len(out) != U.OPT_ART_COUNT + 2:
                    return f"{lang} {only}: {len(out)} layers, not {U.OPT_ART_COUNT} + the two labels' lists"
                got = [k for k in range(1, U.OPT_ART_COUNT) if out[k]]
                want = [words[only]] if only in words else []
                if got != want:
                    return f"{lang} bg1_{tag}_{only}.png reaches gPortOptArt {got}, not {want}"
        if len(U.opt_art(rom, None, [])) != U.OPT_ART_COUNT + 2:
            return "no art: not the same number of layers"
        print(f"ok: MODS tab and the four save-screen titles from their files in pt-BR, es and en-US words")
        return None
    finally:
        shutil.rmtree(tmp, ignore_errors=True)


if __name__ == "__main__":
    err = main(sys.argv[1])
    print("FAIL: " + err if err else "PASS")
    sys.exit(1 if err else 0)
