"""Every struct of include/ has its members at the GBA's offsets on the PC.

Usage: py -3.12 tools/native/tests/test_struct_layout.py <tree>   (its Makefile's -D options are used).
The port reads GBA memory and data through these structs, and some overlay each other (scene_3d.c's SeqState on
gFieldEffect): a member at another offset on the PC reads another word. FieldEffectState's double was aligned to 8 by
32-bit MinGW (4 on the GBA), so every field effect played effect 1.
A probe declares one variable of each struct; arm-none-eabi-gcc with the old APCS ABI (-mabi=apcs-gnu
-mstructure-size-boundary=32) gives the GBA layout, checked against agbcc's sizes (the game's compiler), and the
port's gcc (tools/native/build.py's flags) the PC's; the member offsets (and bit offsets) come from their DWARF.
Sizes may differ at the end (agbcc rounds every struct up to 4 bytes): the GBA variables keep the GBA's addresses on
the PC (build_native/defsyms.ld), so only the members' offsets are compared."""
import os
import re
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

NATIVE = Path(__file__).resolve().parents[3]
ARM = Path(os.environ.get("MEDABOTS_DIR", NATIVE.parent / "Medabots")) / "tools/arm-gcc/bin"
CCDIR = Path(os.environ.get("MEDABOTS_NATIVE_CC", "D:/build-tools/w64devkit-x86/bin"))
AGBCC = NATIVE / "tools/agbcc"
PC_FLAGS = ["-std=gnu89", "-DPORTABLE", "-funsigned-char", "-fno-strict-aliasing", "-fwrapv", "-mno-ms-bitfields"]
NAME = r"DW_AT_name\s*:\s*(?:\(indirect string, offset: 0x[0-9a-f]+\):\s*)?(\w+)"


def run(cmd, cwd, env=None):
    r = subprocess.run([str(c) for c in cmd], cwd=cwd, capture_output=True, text=True, env=env)
    if r.returncode:
        raise RuntimeError(f"{Path(str(cmd[0])).name}: {r.stderr[-800:]}")
    return r.stdout


def layout(dump):
    """struct name -> (size, [(offset, bit offset)]) from objdump --dwarf=info."""
    out, cur, depth_of = {}, None, 0
    for depth, tag, body in re.findall(r"<(\d+)><[0-9a-f]+>: Abbrev Number: \d+ \((DW_TAG_\w+)\)(.*?)(?=\n\s*<\d+><|\Z)",
                                       dump, re.S):
        depth = int(depth)
        if tag == "DW_TAG_structure_type":
            m, s = re.search(NAME, body), re.search(r"DW_AT_byte_size\s*:\s*(\d+)", body)
            cur = None
            if m and s and m.group(1) not in out:
                cur, depth_of = m.group(1), depth
                out[cur] = (int(s.group(1)), [])
        elif tag == "DW_TAG_member" and cur and depth == depth_of + 1:
            loc = re.search(r"DW_AT_data_member_location\s*:\s*(?:\d+ byte block: 23 )?(\d+)", body)
            bit = re.search(r"DW_AT_(?:data_)?bit_offset\s*:\s*(\d+)", body)
            out[cur][1].append((int(loc.group(1)) if loc else -1, int(bit.group(1)) if bit else 0))
        elif depth <= depth_of:
            cur = None
    return out


def main(tree):
    tree = Path(tree).resolve()
    defs = []
    for line in (tree / "Makefile").read_text(errors="ignore").splitlines():
        if line.startswith("CPPFLAGS") and ":=" in line:
            defs = [t for t in line.split(":=", 1)[1].split() if t.startswith("-D")]
    names = set()
    for h in (tree / "include").rglob("*.h"):
        names.update(re.findall(r"^\s*(?:typedef\s+)?struct\s+(\w+)\s*\{", h.read_text(errors="replace"), re.M))
    names = sorted(names)
    tmp = Path(tempfile.mkdtemp(prefix="mb_layout_"))
    env = dict(os.environ, PATH=str(CCDIR) + os.pathsep + os.environ["PATH"])
    try:
        (tmp / "sz.c").write_text('#include "global.h"\n' + "".join(f"char sz_{n}[sizeof(struct {n})];\n" for n in names))
        (tmp / "v.c").write_text('#include "global.h"\n' + "".join(f"struct {n} v_{n};\n" for n in names))
        inc = ["-I", "include", "-I", AGBCC / "include"]
        run([ARM / "arm-none-eabi-cpp.exe", "-nostdinc", *inc, "-undef", *defs, tmp / "sz.c", "-o", tmp / "sz.i"], tree)
        run([AGBCC / "bin/agbcc", "-mthumb-interwork", "-O2", "-fhex-asm", tmp / "sz.i", "-o", tmp / "sz.s"], tree)
        agb = {m.group(1): int(m.group(2)) for m in re.finditer(r"\.comm\s+sz_(\w+)\s*,\s*(\d+)", (tmp / "sz.s").read_text())}
        run([ARM / "arm-none-eabi-gcc.exe", "-c", "-g", "-O0", "-mthumb", "-mabi=apcs-gnu", "-mstructure-size-boundary=32",
             "-std=gnu89", "-fcommon", "-nostdinc", *inc, "-w", *defs, tmp / "v.c", "-o", tmp / "gba.o"], tree)
        run([CCDIR / "gcc.exe", "-c", "-g", "-O0", *PC_FLAGS, "-fcommon", "-I", "include", "-I", "platform/pc", "-w",
             *defs, tmp / "v.c", "-o", tmp / "pc.o"], tree, env)
        gba = layout(run([ARM / "arm-none-eabi-objdump.exe", "--dwarf=info", tmp / "gba.o"], tree))
        pc = layout(run([CCDIR / "objdump.exe", "--dwarf=info", tmp / "pc.o"], tree, env))
        for n in names:
            if n not in agb or n not in gba or n not in pc:
                return f"struct {n} was not measured (agbcc {n in agb}, GBA DWARF {n in gba}, PC DWARF {n in pc})"
            if agb[n] != gba[n][0]:
                return f"struct {n}: the reference GBA layout ({gba[n][0]:#x} bytes) is not agbcc's ({agb[n]:#x})"
            if gba[n][1] != pc[n][1]:
                d = next((i, a, b) for i, (a, b) in enumerate(zip(gba[n][1], pc[n][1])) if a != b) \
                    if len(gba[n][1]) == len(pc[n][1]) else ("count", len(gba[n][1]), len(pc[n][1]))
                return f"struct {n}: member {d[0]} is at {d[1]} on the GBA and {d[2]} on the PC (offset, bit)"
        print(f"{len(names)} structs: every member at the GBA's offset on the PC")
        return None
    except RuntimeError as e:
        return str(e)
    finally:
        shutil.rmtree(tmp, ignore_errors=True)


if __name__ == "__main__":
    err = main(sys.argv[1])
    print("FAIL: " + err if err else "PASS")
    sys.exit(1 if err else 0)
