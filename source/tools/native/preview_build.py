"""Builds the HD-2D preview page of a scene exported by scene_export.py.

    py -3.12 tools/native/preview_build.py preview/out/lab [screenshot.bmp]

Writes <scene>/index.html: preview/hd2d_template.html with the scene inlined (the images are data URIs, so the page
opens straight from disk). The page holds the game's graphics: keep it local (preview/out is git-ignored).
"""
import base64, io, json, sys
from pathlib import Path
from PIL import Image

ROOT = Path(__file__).resolve().parents[2]


def main():
    out = Path(sys.argv[1])
    scene = json.loads((out / "scene.json").read_text())
    if len(sys.argv) > 2:
        buf = io.BytesIO()
        Image.open(sys.argv[2]).convert("RGB").save(buf, "PNG")
        scene["screen"] = "data:image/png;base64," + base64.b64encode(buf.getvalue()).decode()
    else:
        scene["screen"] = scene["composite"]
    html = (ROOT / "preview/hd2d_template.html").read_text(encoding="utf-8").replace("__SCENE__", json.dumps(scene))
    (out / "index.html").write_text(html, encoding="utf-8")
    print(out / "index.html")


if __name__ == "__main__":
    main()
