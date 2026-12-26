"""A character the dialogue's font lacks (the game's heart, text code 0x4B: Roboto and Atkinson have none) is baked
from tools/native/ui_text.py FALLBACK_FONT, not as the font's missing-glyph box (shown in the name entry's grid, the
name typed and the dialogue).

Usage: py -3.12 tools/native/tests/test_font_fallback.py [tree]   (the tree is not used: the fonts are the user's)."""
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import ui_text as U  # noqa: E402

FONTS = Path("C:/Users/John/AppData/Local/Microsoft/Windows/Fonts")
SPEC = str(FONTS / "Roboto-VariableFont_wdth,wght.ttf") + "@300,75"
HEART = 0x4B


def baked(font, ch):
    atlas, glyphs = U.bake_atlas(font, [(HEART, ch)])[:2]
    _, x, y, w, h = glyphs[0][:5]
    return atlas.crop((x, y, x + w, y + h)).tobytes(), (w, h)


def main(tree=None):
    if not (FONTS / "Roboto-VariableFont_wdth,wght.ttf").exists():
        return None   # not this machine's fonts: nothing to check
    f = U.hd_font(SPEC, 5.4, U.MSG_BAKE)
    if U.MSG_CHARS[HEART] != "\u2665":
        return f"code 0x4B is {U.MSG_CHARS[HEART]!r}, not the heart"
    if not U.lacks(f, "\u2665"):
        return None   # the font has a heart of its own
    if baked(f, "\u2665") == baked(f, "\U000FFFFD"):
        return "the heart is baked as Roboto's missing-glyph box"
    # a release carries the heart's pixels: from an OFL font (OpenMono, credited), never Windows' own Segoe UI Symbol
    if (FONTS / "OpenMono-Regular.ttf").exists() and "seguisym" in str(U.FALLBACK_FONT).lower():
        return f"the fallback font is {U.FALLBACK_FONT}, not OpenMono"
    print("the heart (0x4B) comes from the fallback font")
    return None


if __name__ == "__main__":
    err = main()
    if err:
        print("FAIL:", err)
        sys.exit(1)
