"""Corrections to a file's LLVM IR, for the PC build (tools/native/build.py).

before(), before the optimiser:
  - the game counts on 32-bit addresses that wrap. `list[i - 1]` with an unsigned i of 0 is the element before the
    list; in 64 bits it would be 4 GB after it. Every 32-bit index is taken as signed: the same element, as no real
    index is over 2 GB;
  - x86-64 counts on an array of 16 bytes or more being at a multiple of 16 (instructions that fault when it is not).
    The GBA's are at its own addresses, at a multiple of 4 or less: no access may count on more than its own bytes;
  - a table declared const never changes, for Clang, and it drops what is written there. The image's tables do: the
    mods' values go over them. A const variable of another file is taken as a plain one.

fix(), between the optimiser and the code: what Clang (seen in 23.1) gets wrong with __ptr32.

The PC build is a 64-bit program whose game data keeps the GBA's 4-byte pointers (include/ptr32.h). For Clang those are
pointers of address spaces 270 / 271, and on x86-64:
  - a constant table that holds one is refused ("unsupported expression in static initializer: addrspacecast"):
    written as the address cut to 32 bits, which the linker fills in (the program is linked below 2 GB);
  - a call through one reads 8 bytes from the field, not 4 (or stops the compiler): the pointer is widened first.
"""
import re

INDEX = re.compile(r"^(\s*%(?:idxprom|idx\.ext)\d* = )zext( i32 )", re.M)   # Clang's names for an index
ALIGN = re.compile(r"\balign \d+")
ACCESS = re.compile(r"^\s*(?:%[\w.$-]+ = load |store |call void @llvm\.mem)(?!atomic).*$", re.M)
OUTSIDE = re.compile(r"^(@.* = external )(.*, align )(\d+)", re.M)   # a variable of another file (the GBA's are such)
CAST = "addrspacecast ("
CALL = re.compile(r"^(\s*(?:%[\w.$-]+ = )?(?:(?:tail|musttail|notail) )?call .*?)addrspace\((27[01])\) (.*)$")
CALLEE = re.compile(r"(?<![\w.])(%[\w.$-]+)\(")


def before(text):
    text = INDEX.sub(r"\1sext\2", text)
    text = ACCESS.sub(lambda m: ALIGN.sub("align 1", m[0]), text)
    return OUTSIDE.sub(lambda m: m[1] + m[2].replace("constant ", "global ", 1) + str(min(4, int(m[3]))), text)


def constants(text):
    out, i = [], 0
    while True:
        j = text.find(CAST, i)
        if j < 0:
            return "".join(out) + text[i:]
        k = e = j + len(CAST)
        depth = 1
        while depth:
            depth += {"(": 1, ")": -1}.get(text[e], 0)
            e += 1
        m = re.fullmatch(r"(ptr .*) to ptr addrspace\((27[01])\)", text[k:e - 1], re.S)
        if m:
            out.append(text[i:j] + f"inttoptr (i32 ptrtoint ({constants(m[1])} to i32) to ptr addrspace({m[2]}))")
        else:
            out.append(text[i:k] + constants(text[k:e - 1]) + ")")
        i = e


def calls(text):
    out, n = [], 0
    for line in text.split("\n"):
        m = CALL.match(line) if " call " in line and "addrspace(27" in line else None
        c = CALLEE.search(m[3]) if m else None
        if c:
            n += 1
            out.append(f"  %ptr32.call.{n} = addrspacecast ptr addrspace({m[2]}) {c[1]} to ptr")
            line = m[1] + m[3][:c.start(1)] + f"%ptr32.call.{n}" + m[3][c.end(1):]
        out.append(line)
    return "\n".join(out)


def fix(text):
    return calls(constants(text)) if "addrspace(27" in text else text
