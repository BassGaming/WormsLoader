"""Static lookups in WormsClanWars.exe (needs pefile + capstone).
  find.py str <text>...      strings containing text -> code/data references and their functions
  find.py dis <va> [bytes]   disassemble, with strings, floats and known names (README.md table) as comments
  find.py calls <va>...      direct callers of a function
  find.py refs <va>...       every place that holds this address (globals, vtables)
"""
import os, sys
HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, "..", "Trace", "re"))
from xref import *

def cstr(va):
    o = va2off(va)
    if o is None or not 0 < o < len(data): return None
    e = data.find(b"\0", o, o + 120)
    s = data[o:e] if e > 0 else b""
    return s.decode() if len(s) > 3 and all(32 <= c < 127 or c == 10 for c in s) else None

def names():
    out = {}
    p = os.path.join(HERE, "README.md")
    if os.path.exists(p):
        for m in re.finditer(r"^\| `(0x[0-9a-f]+)` \| ([^|]+)\|", open(p, encoding="utf8").read(), re.M):
            out[int(m[1], 16)] = m[2].strip()
    return out

def where(va):
    p, out, j = struct.pack("<I", va), [], -1
    while (j := data.find(p, j + 1)) >= 0:
        a = off2va(j)
        if a: out.append(a)
    return out

def in_text(a): return tva <= a < tva + len(tdata)
def label(a): return f"{a:x}(fn {func_start(a) or 0:x})" if in_text(a) else f"{a:x}(data)"

def dis_fn(va, size):
    known = names()
    for ins in md.disasm(data[va2off(va):va2off(va) + size], va):
        note = []
        for h in re.findall(r"0x[0-9a-f]{6,8}", ins.op_str):
            v = int(h, 16)
            if v in known: note.append(known[v])
            elif (s := cstr(v)) and not in_text(v): note.append(repr(s))
            elif "ptr [" in ins.op_str and ins.mnemonic.endswith("ss") and (o := va2off(v)) and o + 4 <= len(data):
                note.append("%g" % struct.unpack_from("<f", data, o))
        print(f"{ins.address:08x} {ins.mnemonic} {ins.op_str}" + ("   ; " + " ".join(note) if note else ""))

if __name__ == "__main__":
    cmd, args = sys.argv[1], sys.argv[2:]
    if cmd == "dis": dis_fn(int(args[0], 16), int(args[1], 0) if len(args) > 1 else 0x100)
    for a in args if cmd != "dis" else []:
        if cmd == "str":
            for m in re.finditer(re.escape(a.encode()), data):
                b = data.rfind(b"\0", 0, m.start()) + 1
                va = off2va(b)
                if va and (s := cstr(va)): print(repr(s[:90]), hex(va), [label(x) for x in where(va)[:8]])
        elif cmd == "refs": print(a, [label(x) for x in where(int(a, 16))])
        elif cmd == "calls":
            t = int(a, 16)
            print(a, [label(tva + m.start()) for m in re.finditer(rb"[\xe8\xe9]", tdata) if m.start() + 5 <= len(tdata)
                      and tva + m.start() + 5 + struct.unpack_from("<i", tdata, m.start() + 1)[0] == t])
