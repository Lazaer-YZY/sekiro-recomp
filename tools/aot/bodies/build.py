#!/usr/bin/env python3
"""Compiles tools/aot/bodies/fx_curves.c to x64 and writes the recompiler's list of short bodies (tool patch 0025, BBR_BODIES).
  python -I tools/aot/bodies/build.py <unwrapped exe> <out list>
A line: <function rva> <bytes of the function> <its hash, bbrh1> <replacement bytes, hex>   # name        ("jmp" = a jump to another function of the list, for the wrappers)
The functions are found by their code, not by address: each wrapper calls one function; the two tables of the effects library name the wrappers only while the game runs, so the inner functions
are searched by a masked pattern of their first bytes and by what they call; the count found must be right. The replacement must fit into the original function. No game bytes go into the list."""
import os, re, struct, subprocess, sys, tempfile
HERE = os.path.dirname(os.path.abspath(__file__)); CC, OD = "C:/dev/llvm/bin/clang.exe", "C:/dev/llvm/bin/llvm-objcopy.exe"
FLAGS = "--target=x86_64-pc-windows-msvc -O2 -ffreestanding -fno-asynchronous-unwind-tables -fno-stack-protector -mno-red-zone -ffunction-sections -fno-vectorize -fno-slp-vectorize -fno-unroll-loops".split()
M = 0xFFFFFFFFFFFFFFFF
def mix(h, w): h ^= w * 0x87c37b91114253d5 & M; h = (h << 31 | h >> 33) & M; return (h * 0x9e3779b97f4a7c15 + 0x52dce729) & M
def bbrh1(b):   # sek_hash.h
    h = 0x53454b49524f4831; n = len(b) // 8 * 8
    for i in range(0, n, 8): h = mix(h, struct.unpack_from("<Q", b, i)[0])
    if b[n:]: h = mix(h, int.from_bytes(b[n:], "little") | len(b[n:]) << 56)
    h ^= len(b); h ^= h >> 33; h = h * 0xff51afd7ed558ccd & M; h ^= h >> 33; h = h * 0xc4ceb9fe1a85ec53 & M; return h ^ h >> 33
class Exe:
    def __init__(s, p):
        f = s.f = open(p, "rb").read(); pe, = struct.unpack_from("<I", f, 0x3c); n, = struct.unpack_from("<H", f, pe + 6); op, = struct.unpack_from("<H", f, pe + 20); s.S = [struct.unpack_from("<8sIIII", f, pe + 24 + op + 40 * i) for i in range(n)]
        rv, rs = struct.unpack_from("<II", f, pe + 24 + 112 + 24); o = s.off(rv); s.F = {a: b for a, b, _ in struct.iter_unpack("<III", f[o:o + rs // 12 * 12]) if a}
    def off(s, r): return next(r - v + o for _, vs, v, rz, o in s.S if v <= r < v + rz)
    def bytes(s, r): return s.f[s.off(r):s.off(r) + s.F[r] - r]
def compiled():
    out = {}; t = tempfile.mkdtemp(); o = t + "/b.obj"; subprocess.run([CC, *FLAGS, "-c", HERE + "/fx_curves.c", "-o", o], check=True); d = open(o, "rb").read()
    n, = struct.unpack_from("<H", d, 2); sp, ns = struct.unpack_from("<II", d, 8); st = sp + 18 * ns; name = lambda i: (d[i:i + 8].rstrip(b"\0") if d[i:i + 4] != b"\0\0\0\0" else d[st + struct.unpack_from("<I", d, i + 4)[0]:].split(b"\0", 1)[0]).decode()
    sec = [struct.unpack_from("<8sIIIIIIHHI", d, 20 + 40 * i) for i in range(n)]
    for i in range(ns):
        v, sc, ty, cl, aux = struct.unpack_from("<IhHBB", d, sp + 18 * i + 8)
        if ty == 0x20 and sc > 0 and name(sp + 18 * i).startswith(("fx_", "fxs_")):
            q = sec[sc - 1]; R = [struct.unpack_from("<IIH", d, q[5] + 10 * j) for j in range(q[7])]; assert v == 0 and all(t == 4 for _, _, t in R), name(sp + 18 * i) + ": a relocation that is not a call"
            out[name(sp + 18 * i)] = (d[q[4]:q[4] + q[3]], [(a, name(sp + 18 * j)) for a, j, _ in R])
    os.remove(o); os.rmdir(t); return out
def place(B, nm, rva, game):   # the code of nm for this address: its slow version (fxs_*) behind it, calls to the game's own functions (game_*) filled in
    code, at, todo = bytearray(), {}, [nm]
    while todo:
        n = todo.pop(0)
        if n in at: continue
        code += b"\xcc" * (-len(code) % 16); at[n] = len(code); code += B[n][0]; todo += [y for _, y in B[n][1] if y.startswith("fxs_")]
    for n, o in at.items():
        for a, y in B[n][1]: to = at[y] if y in at else game[y] - rva; struct.pack_into("<i", code, o + a, to - (o + a + 4))
    return bytes(code)
# each target: name -> pattern over the function's own bytes ('.' = any byte): what it does, not where it is
W = rb"\x4c\x89\x44\x24\x18\x48\x89\x54\x24\x10\x48\x89\x4c\x24\x08\x57\x48\x83\xec%s\x48\x8b\xfc\xb9%s\0\0\0\xb8\xcc\xcc\xcc\xcc\xf3\xab"
G = rb"\x4c\x89\x44\x24\x18\x48\x89\x54\x24\x10\x48\x89\x4c\x24\x08\x57\x48\x81\xec\x50\x02\0\0\x48\x8b\xfc\xb9\x94\0\0\0\xb8\xcc\xcc\xcc\xcc\xf3\xab\x48\x8b\x8c\x24\x60\x02\0\0.{18}\xb8\x04\0\0\0\x48\x6b\xc0\0\x48\x8b\x8c\x24\x68\x02\0\0\x48\x8b\x49\x10\x8b\x04\x01\x89\x44\x24\x20\x48\x8b\x84\x24\x68\x02\0\0\x48\x8b\x40\x10\x48\x83\xc0%s"
WRAPPED = ("fx_zero", "fx_one", "fx_const1", "fx_const4", "fx_linear1", "fx_linear4", "fx_tension1", "fx_loop1")   # named by the table through a function that only passes its arguments on
def second(X, T, find, one, some, call, head, l1, search):   # the second round's functions: list of (name, function), and the game's own functions they call
    P3 = rb"\x4c\x89\x44\x24\x18\x48\x89\x54\x24\x10\x48\x89\x4c\x24\x08\x57\x48"; P4 = rb"\x4c\x89\x4c\x24\x20" + P3[:-4]; F = lambda n: rb"\x48\x8b\xfc\xb9" + re.escape(struct.pack("<I", n)) + rb"\xb8\xcc\xcc\xcc\xcc\xf3\xab"
    jmp = lambda r: r + 5 + struct.unpack("<i", head(r, 5)[1:])[0]
    c4 = one("const4", find("const4", W % (b"\x30", b"\x0c"), 98, lambda a, b: b"\x48\x8b\x40\x10" in b and head(call(a, b, -1), 10) == b"\x0f\x10\x01\x48\x8b\xc2\x0f\x29\x02\xc3"))
    t = one("tension1", [x for x in find("tension1", P3 + rb"\x81\xec\xf0\0\0\0" + F(0x3c), 1996) if b"\x84\0\0\0\x01\x0f\x83" in x[1] and X.F.get(call(*x, 0), 0) - call(*x, 0) == 55]); root = [x for x in {call(*t, i) for i in range(1, 9)} if x in X.F and X.F[x] - x == 43]; assert len(root) == 1, "the tension curve's root"
    sq = call(root[0], X.bytes(root[0]), 0); assert re.search(rb"\xf3\x0f\x51\x4c\x24\x60", X.bytes(sq)), "sqrtf"
    def loops(a, b): f = call(a, b, 0); return f in X.F and X.F[f] - f == 78 and call(a, b, 1) == search[0]
    lp = one("loop1", find("loop1", G % b"\x0c", 733, loops)); th = call(call(*lp, 0), X.bytes(call(*lp, 0)), 0); assert head(th, 1) == b"\xe9"; fm = jmp(th)
    core = one("modifier", [x for x in find("modifier", P3 + rb"\x81\xec\x30\x02\0\0" + F(0x8c), 576) if b"\xba\xff\xff\x7f\0" in x[1] and head(call(*x, 1), 11) == b"\xf3\x0f\x10\x01\x48\x8b\xc2\x0f\x29\x02\xc3"])
    m = [x for x in find("modifiers", P4 + rb"\x48\x83\xec\x40" + F(0x10), 122) if call(*x, 0) == core[0]]; ad = one("modadd", [x for x in m if len(X.bytes(call(*x, 1))) == 86]); mu = one("modmul", [x for x in m if len(X.bytes(call(*x, 1))) == 150])
    st = one("step", find("step", P4 + rb"\x48\x81\xec\xf0\x03\0\0" + F(0xfc), 1398)); s2 = one("step2", find("step2", P4[:-4] + rb"\x56\x57\x48\x81\xec\x68\x04\0\0" + F(0x11a), 1551)); ev = call(*st, 1); assert ev == call(*s2, 1) and X.F[ev] - ev == 171, "the lookup"
    ow = one("owner", [x for x in T0(X) if len(x[1]) == 139 and re.match(rb"\x48\x89\x4c\x24\x08\x57\x48\x83\xec\x10" + F(4) + rb"\x48\x8b\x4c\x24\x20\x48\x8b\x44\x24\x20\x48\x83\x78\x30\0\x74", x[1], re.S)])
    return [("fx_const4", c4), ("fx_tension1", t), ("fx_loop1", lp), ("fx_modadd", ad), ("fx_modmul", mu), ("fx_step", st), ("fx_step2", s2), ("fx_owner", ow)], {"game_sqrtf": sq, "game_fmodf": fm, "game_eval": ev}
T0 = lambda X: [(a, X.bytes(a)) for a in X.F if X.f[X.off(a):X.off(a) + 10] == b"\x48\x89\x4c\x24\x08\x57\x48\x83\xec\x10"]
def main():
    X = Exe(sys.argv[1]); B = compiled(); T = [(a, X.bytes(a)) for a in X.F if X.f[X.off(a):X.off(a) + 1] in (b"\x4c", b"\x44")]; L = []
    def find(nm, pat, size, ok=lambda a, b: True):
        r = [(a, b) for a, b in T if len(b) == size and re.match(pat, b, re.S) and ok(a, b)]; return r
    def one(nm, r): assert len(r) == 1, "%s: found %d times" % (nm, len(r)); return r[0]
    def some(nm, r): assert 1 <= len(r) <= 4, "%s: found %d times" % (nm, len(r)); return r   # one for each count of numbers (1 to 4) the game may ask for, all with the same code
    def call(a, b, i):   # target of the i-th call: an E8 that leads to a function start (known, or behind padding)
        t = [a + m.start() + 5 + struct.unpack_from("<i", b, m.start() + 1)[0] for m in re.finditer(rb"\xe8", b) if m.start() + 5 <= len(b)]
        return [x for x in t if x in X.F or 0x1000 < x < X.S[0][2] + X.S[0][3] and X.f[X.off(x) - 1] in b"\xcc\xc3"][i]
    head = lambda r, n: X.f[X.off(r):X.off(r) + n]
    z = some("zero", find("zero", W % (b"\x30", b"\x0c"), 76, lambda a, b: head(call(a, b, 0), 4) == b"\x0f\x57\xc0\xc3" and head(call(a, b, 1), 10) == b"\x0f\x28\x02\x48\x8b\xc1\x0f\x29\x01\xc3"))
    def is_one(a, b):
        m = re.search(rb"\xf3\x0f\x10\x0d(.{4})", b, re.S); return bool(m) and head(a + m.end() + struct.unpack("<i", m[1])[0], 4) == b"\0\0\x80\x3f" and head(call(a, b, -1), 14) == b"\x0f\x28\xc1\x48\x8b\xc1\x0f\xc6\xc0\0\x0f\x29\x01\xc3"
    o = some("one", find("one", W % (b"\x20", b"\x08"), 69, is_one))
    c = some("const1", find("const1", W % (b"\x30", b"\x0c"), 98, lambda a, b: b"\x48\x8b\x40\x10" in b and head(call(a, b, -1), 11) == b"\xf3\x0f\x10\x01\x48\x8b\xc2\x0f\x29\x02\xc3"))
    if "-v" in sys.argv: print({n: ["%x" % a for a, b in find(n, G % re.escape(k), z_)] for n, k, z_ in (("linear1", b"\x0c", 733), ("linear4", b"\x24", 745))}, "zero", ["%x" % a for a, b in z], "one", ["%x" % a for a, b in o], "const1", ["%x" % a for a, b in c])
    plain = lambda a, b: call(a, b, 0) in X.F and X.F[call(a, b, 0)] - call(a, b, 0) == 55 and b"\xf3\x0f\x10\x40\x08" in X.bytes(call(a, b, 0))   # the time as it is; the looping kind takes a remainder first and stays
    l1 = one("linear1", find("linear1", G % b"\x0c", 733, plain)); l4 = one("linear4", find("linear4", G % re.escape(b"\x24"), 745, plain))
    s = one("search", [(a, b) for a, b in T if len(b) == 123 and a == call(*l1, 1) == call(*l4, 1) and re.match(rb"\x44\x89\x44\x24\x18\x48\x89\x54\x24\x10\xf3\x0f\x11\x44\x24\x08\x57\x48\x83\xec\x30", b, re.S)])
    N, game = second(X, T, find, one, some, call, head, l1, s)
    for nm, (a, b) in [("fx_zero", x) for x in z] + [("fx_one", x) for x in o] + [("fx_const1", x) for x in c] + [("fx_linear1", l1), ("fx_linear4", l4), ("fx_search", s)] + N:
        code = place(B, nm, a, game); assert len(code) <= len(b), "%s: %d bytes do not fit into %d" % (nm, len(code), len(b)); L.append((a, b, code, nm))
        if nm not in WRAPPED: continue
        w = one(nm + "'s wrapper", find(nm, W % (b"\x20", b"\x08"), 71, lambda x, y: call(x, y, 0) == a and x != a))   # the function the table names: it only passes its arguments on
        r = code if len(code) <= len(w[1]) and not B[nm][1] else b"\xe9" + struct.pack("<i", a - w[0] - 5); L.append((*w, r, nm + (" (table entry)" if r[0] != 0xe9 or len(r) > 5 else " (table entry: jumps on)")))
    with open(sys.argv[2], "w", newline="\n") as f:
        f.write("# short bodies for functions of the game's debug-built effects library (tools/aot/bodies/fx_curves.c, own code; made by build.py): rva size bbrh1 replacement  # name\n")
        for a, b, r, nm in sorted(L): f.write("%x %d %016x %s  # %s\n" % (a, len(b), bbrh1(b), r.hex(), nm))
    print("%d functions: %s" % (len(L), ", ".join("%x %s %d -> %d bytes" % (a, nm, len(b), len(r)) for a, b, r, nm in sorted(L))))
main()
