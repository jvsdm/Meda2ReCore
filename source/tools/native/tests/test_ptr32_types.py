"""Every file of the PC build sees the same types: each global variable and each function's parameters have pointers of
the same width in all the files that declare them.

The PC build is a 64-bit program with the GBA's 4-byte pointers in its data (include/ptr32.h). C does not compare two
files' declarations: a table of plain pointers in platform/pc that the game's C declares with PTR32 (or the other way
round) compiles, and reads the wrong addresses. This reads what Clang made of each declaration, from its intermediate
code with debug data. Usage: py -3.12 tools/native/tests/test_ptr32_types.py <tree>   (built: build_native/*.c)"""
import collections
import importlib.util
import os
import re
import subprocess
import sys
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path


def types(ir):
    """({global: its type}, {function: [the pointers of each parameter]}) of one file; "*4" and "*8" are pointers."""
    meta = dict(re.findall(r"^!(\d+) = (?:distinct )?(.*)$", ir, re.M))

    def pointers(n, depth=0):
        if n is None or depth > 6:
            return ""
        m = meta[n]
        base = re.search(r"baseType: !(\d+)", m)
        rest = pointers(base[1], depth + 1) if base else ""
        if "DW_TAG_pointer_type" in m:
            return rest + ("*4" if "size: 32" in m else "*8")
        return rest + ("[]" if "DW_TAG_array_type" in m else "")

    variables, functions = {}, {}
    for name, rest in re.findall(r'^@"?([\w$]+)"? = (.*)$', ir, re.M):
        if not re.search(r"\b(internal|private)\b", rest.split("@")[0].split('"')[0]):
            m = re.search(r"(?:global|constant) ((?:\[\d+ x )*(?:ptr addrspace\(27[01]\)|ptr|[\w%.]+))", rest)
            variables[name] = re.sub(r"\[\d+ x ", "[", m[1]) if m else ""
    found = re.findall(r"^define\b[^\n]*?@([\w$]+)\([^\n]*?!dbg !(\d+)", ir, re.M)
    found += [(n, d) for d, n in re.findall(r"^declare !dbg !(\d+)[^\n]*?@([\w$]+)\(", ir, re.M)]
    for name, dbg in found:
        kind = re.search(r" type: !(\d+)", meta.get(dbg, ""))
        if kind and "DISPFlagLocalToUnit" not in meta[dbg]:
            members = re.search(r"types: !(\d+)", meta[kind[1]])
            row = re.findall(r"null|(?<=!)\d+", meta[members[1]]) if members else []
            functions[name] = tuple(pointers(None if x == "null" else x) for x in row)
    return variables, functions


def main(tree):
    tree = Path(tree).resolve()
    spec = importlib.util.spec_from_file_location("tree_build", tree / "tools/native/build.py")
    build = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(build)
    files = [*tree.glob("src/**/*.c"), *tree.glob("platform/pc/*.c"),
             *(f for f in tree.glob("build_native/*.c") if not re.match(r"(ui|game)_text_", f.name))]

    def one(f):
        r = subprocess.run([build.CC, *build.ARCH, *build.CFLAGS, "-I", "platform/pc", "-S", "-emit-llvm", "-Xclang",
                            "-disable-llvm-passes", "-o", "-", str(f)], cwd=tree, env=build.env(), capture_output=True,
                           text=True, errors="replace")
        return f.name, r.stdout and types(r.stdout), r.stderr

    seen = collections.defaultdict(lambda: collections.defaultdict(list))
    with ThreadPoolExecutor(os.cpu_count() or 4) as ex:
        for name, t, err in ex.map(one, files):
            if not t:
                return f"{name} does not compile: {err[:300]}"
            for k, v in t[0].items():
                seen[k][v].append(name)
            for k, v in t[1].items():
                seen[k + "()"][v].append(name)
    if len(seen) < 1000:
        return f"only {len(seen)} names read"
    bad = []
    for k, v in sorted(seen.items()):
        if k.endswith("()"):   # a parameter may be missing or void * in one of them: only the widths under it count
            n = max(map(len, v))
            rows = [[re.findall(r"\*[48]", p) for p in row] for row in v if len(row) == n]
            differ = any(len({tuple(r[i][:-1]) for r in rows if len(r[i]) > 1}) > 1 for i in range(n))
        else:
            differ = len({"addrspace" in t for t in v if "ptr" in t}) > 1
        if differ:
            bad.append(f"{k}: " + "; ".join(f"{', '.join(fs[:3])}: {t}" for t, fs in v.items()))
    if bad:
        return f"{len(bad)} names with pointers of two widths:\n  " + "\n  ".join(bad)
    print(f"{len(files)} files, {len(seen)} names: the same pointer widths everywhere")
    return None


if __name__ == "__main__":
    err = main(sys.argv[1])
    print("FAIL: " + err if err else "PASS")
    sys.exit(1 if err else 0)
