"""Scenes in Lua, Task 1: medabots.exe --lua-eval <file> runs a Lua file in a mod's sandbox and prints what it returns.

The sandbox has base, string, table, math, coroutine and utf8; no io, os, package, debug, require, load or
string.dump; an endless loop is stopped by the instruction limit.

Usage: py -3.12 tools/native/tests/test_lua_sandbox.py <tree>"""
import subprocess
import sys
from pathlib import Path

FIXTURES = Path(__file__).resolve().parent / "lua"
EXPECT = {
    "ok_add.lua": (0, "2"),
    "ok_libs.lua": (0, "2,10,7,ab"),
    "bad_io.lua": (1, "global 'io'"),
    "bad_os.lua": (1, "global 'os'"),
    "bad_require.lua": (1, "global 'require'"),
    "bad_bytecode.lua": (1, "dump"),
    "bad_loop.lua": (1, "instruction limit"),
    "bad_pcall_loop.lua": (1, "instruction limit"),
    "bad_syntax.lua": (1, "bad_syntax.lua:"),
}


def main(tree):
    exe = Path(tree).resolve() / "build_native/medabots.exe"
    for name, (code, text) in EXPECT.items():
        r = subprocess.run([str(exe), "--hidden", "--mute", "--frames", "1", "--lua-eval", str(FIXTURES / name)],
                           cwd=exe.parent, capture_output=True, text=True, encoding="utf-8", timeout=60)
        out = (r.stdout + r.stderr).strip()
        if r.returncode != code or text not in out:
            return f"{name}: exit {r.returncode}, output {out[-200:]!r}; expected exit {code} and {text!r}"
    print(f"ok: {len(EXPECT)} files")
    return None


if __name__ == "__main__":
    err = main(sys.argv[1])
    if err:
        print("FAIL:", err)
        sys.exit(1)
