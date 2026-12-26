"""Builds the 3D battle preview of a Medabot model (OBJ + MTL + textures, or FBX + its images).

    py -3.12 tools/native/model_preview.py preview/out/<name> <model.obj|.fbx> [options json] [<model> [json]]...

Options per model: {"rotate": [x, y, z] degrees so it stands up and faces +z, "hip": 0.42 (torso/legs split
height for a one-piece body), "slots": {mesh or material name: head|left|right|arm|legs|body|drop}}.
The page puts every model on one skeleton of four parts (head = head and torso, as in Medarot; both arms; legs)
and lets each bot take every part from any model. OBJ groups are tagged by name (head, left, right; the rest is
body), FBX triangles by their texture's name (HEAD, ARM, LEG; KAGE/shadow is dropped).
The page holds the model's art: keep it local (preview/out is git-ignored).
"""
import base64, io, json, re, sys
from pathlib import Path
from PIL import Image

ROOT = Path(__file__).resolve().parents[2]


def slot_of(name):
    n = name.lower()
    if "head" in n:
        return "head"
    if "left" in n:
        return "left"
    if "right" in n:
        return "right"
    return "body"


def load_mtl(path):
    mats, cur = {}, None
    for line in path.read_text(errors="replace").splitlines():
        p = line.split(maxsplit=1)
        if not p:
            continue
        if p[0] == "newmtl":
            cur = p[1].strip()
            mats[cur] = None
        elif p[0] == "map_Kd" and cur:
            mats[cur] = p[1].strip().replace("\\", "/")
    return mats


def data_uri(path):
    img = Image.open(path).convert("RGBA")
    buf = io.BytesIO()
    img.save(buf, "PNG", optimize=True)
    return "data:image/png;base64," + base64.b64encode(buf.getvalue()).decode()


def write_page(out, models):
    out.mkdir(parents=True, exist_ok=True)
    html = (ROOT / "preview/battle_template.html").read_text(encoding="utf-8").replace("__MODELS__", json.dumps(models))
    (out / "index.html").write_text(html, encoding="utf-8")
    print(out / "index.html")


def main_fbx(fbx, _out, extra):
    """FBX: the page parses it (FBXLoader); its folder's images go along, keyed by file name."""
    files = {}
    for f in fbx.parent.iterdir():
        if f.suffix.lower() in (".tga", ".png", ".jpg", ".jpeg", ".bmp"):
            mime = {"tga": "application/octet-stream", "jpg": "image/jpeg"}.get(f.suffix[1:].lower(), "image/" + f.suffix[1:].lower())
            files[f.name] = f"data:{mime};base64," + base64.b64encode(f.read_bytes()).decode()
    model = {"name": fbx.stem, "fbx": base64.b64encode(fbx.read_bytes()).decode(), "files": files}
    model.update(extra)
    return model


def load_model(obj, extra):
    if obj.suffix.lower() == ".fbx":
        return main_fbx(obj, None, extra)
    v, vt, vn = [], [], []
    mats, mtl, obj_name = {}, None, ""
    groups = {}  # (slot, material) -> {pos, uv, nrm}
    for line in obj.read_text(errors="replace").splitlines():
        p = line.split()
        if not p:
            continue
        if p[0] == "v":
            v.append([float(x) for x in p[1:4]])
        elif p[0] == "vt":
            vt.append([float(x) for x in p[1:3]])
        elif p[0] == "vn":
            vn.append([float(x) for x in p[1:4]])
        elif p[0] == "mtllib":
            mats = load_mtl(obj.parent / line.split(maxsplit=1)[1].strip())
        elif p[0] == "o" or p[0] == "g":
            obj_name = line.split(maxsplit=1)[1] if len(p) > 1 else ""
        elif p[0] == "usemtl":
            mtl = p[1]
        elif p[0] == "f":
            key = (slot_of(mtl + " " + obj_name if slot_of(mtl) == "body" else mtl), mtl)
            g = groups.setdefault(key, {"pos": [], "uv": [], "nrm": []})
            idx = [re.split("/", c) for c in p[1:]]
            for i in range(1, len(idx) - 1):
                for c in (idx[0], idx[i], idx[i + 1]):
                    g["pos"] += v[int(c[0]) - 1]
                    g["uv"] += vt[int(c[1]) - 1] if len(c) > 1 and c[1] else [0, 0]
                    g["nrm"] += vn[int(c[2]) - 1] if len(c) > 2 and c[2] else [0, 0, 0]
    textures, parts = {}, []
    for (slot, mtl), g in groups.items():
        tex = mats.get(mtl)
        if tex and tex not in textures:
            textures[tex] = data_uri(obj.parent / tex)
        parts.append({"slot": slot, "material": mtl, "texture": tex,
                      "pos": [round(x, 5) for x in g["pos"]], "uv": [round(x, 5) for x in g["uv"]],
                      "nrm": [round(x, 4) for x in g["nrm"]]})
    model = {"name": obj.stem, "parts": parts, "textures": textures}
    model.update(extra)
    return model


def main():
    out, models, args = Path(sys.argv[1]), [], sys.argv[2:]
    while args:
        path = Path(args.pop(0))
        extra = json.loads(args.pop(0)) if args and args[0].lstrip().startswith("{") else {}
        models.append(load_model(path, extra))
        print(f"{models[-1]['name']}: {'fbx' if 'fbx' in models[-1] else 'obj'}")
    write_page(out, models)


if __name__ == "__main__":
    main()
