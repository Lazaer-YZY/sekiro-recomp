#!/usr/bin/env python3
"""The pipeline list of DXVK patch 0040 (SHA-1 of each shader + packed render state, 512 bytes a pipeline): check, show, merge.
  python -I tools/analysis/sek_pipe_list.py check <list...> [--dump DIR]   exit 1 unless every byte is accounted for
  python -I tools/analysis/sek_pipe_list.py show <list>
  python -I tools/analysis/sek_pipe_list.py merge <out> <list...>          union without DXVK's own shaders, sorted by content, header of the current version
`check` is what allows a list into the app (tools/release/check_personal.sh runs it on every tracked *.skp). It decodes each entry
field by field with the limits Vulkan sets and refuses anything else: a field out of range, a reserved bit or padding byte that is
not zero, specialization constants (they could hold any number), a stage without a hash, a hash without a stage, the same entry
twice, readable text of 12 characters or more, the marks of shader code. So there is no room for code, text, names or device data.
--dump: a folder of shaders dumped from our own game (VS_<sha1>.spv ...); every hash must be the name of one of them."""
import sys, os, re, struct, collections
NONE = bytes.fromhex('da39a3ee5e6b4b0d3255bfef95601890afd80709')   # the SHA-1 of nothing: DXVK's own shaders, not the game's
MAGIC, VERSION, STATE, ENTRY = b'SEKPIPE1', 2, 384, 512
VS, TCS, TES, GS, FS, CS = 1, 2, 4, 8, 16, 32
SLOTS = (VS | CS, TCS, TES, GS, FS)

def fnv(vals):
    h = 2166136261
    for v in vals: h = ((h ^ v) * 16777619) & 0xffffffff
    return h

# offsetof(state: ia il rs ms om rt sc omSwizzle omBlend ilAttributes ilBindings), offsetof(entry: stages state), sizes: DxvkSekPipeList::layout()
LAYOUT = fnv((0, 2, 4, 6, 10, 16, 24, 72, 80, 112, 240, 100, 128, STATE, ENTRY))
HEADER = struct.pack('<8s6I', MAGIC, VERSION, STATE, ENTRY, LAYOUT, 0, 0)

def checksum(e): return fnv(e[:104] + b'\0\0\0\0' + e[108:])

def bits(v, *widths):
    out = []
    for w in widths: out.append(v & ((1 << w) - 1)); v >>= w
    return out + [v]

def decode(e):
    """Entry -> dict; raises ValueError for anything that is not a plain pipeline description."""
    def need(ok, what):
        if not ok: raise ValueError(what)
    need(len(e) == ENTRY, 'short entry')
    stages, check = struct.unpack_from('<2I', e, 100)
    need(check == checksum(e), 'checksum')
    need(not any(e[108:128]), 'reserved bytes')
    need(stages == CS or (stages & VS and not stages & ~31), 'stages %x' % stages)
    need(bool(stages & TCS) == bool(stages & TES), 'tessellation stages')
    sha = {}
    for i, m in enumerate(SLOTS):
        h = e[20 * i:20 * i + 20]
        need(bool(any(h)) == bool(stages & m), 'hash and stage %d' % i)
        need(h != NONE, "a shader of DXVK's own")
        if any(h): sha[stages & m] = h
    s = e[128:]
    ia, nattr, nbind, rs, ms, mask, om = struct.unpack_from('<HBBHHHH', s, 0)
    rt, = struct.unpack_from('<Q', s, 16); sc = struct.unpack_from('<12I', s, 24)
    need(not any(s[12:16]) and not any(s[368:384]), 'padding')
    need(not any(sc), 'specialization constants')
    if stages == CS: need(not any(s), 'render state on a compute entry'); return dict(stages=stages, sha=sha)
    topo, restart, patch, r = bits(ia, 4, 1, 6); need(topo <= 10 and patch <= 32 and not r, 'input assembly')
    need((topo == 10) == bool(stages & TCS), 'patches')
    clip, poly, rss, cons, flat, line, r = bits(rs, 1, 2, 5, 2, 1, 2); need(poly <= 2 and rss <= 1 and cons <= 2 and not r, 'rasterizer')
    mss, a2c, r = bits(ms, 5, 1); need(mss <= 1 and not r, 'multisample')
    lop, lopc, fb, r = bits(om, 1, 4, 2); need(not r, 'output merger')
    col = [rt >> 7 * i & 127 for i in range(8)]; ds = rt >> 56 & 31
    need(ds == 0 or 1 <= ds <= 7, 'depth format')         # D16 .. D32S8
    blend = struct.unpack_from('<8I', s, 80)
    for i, b in enumerate(blend):
        en, sc_, dc, co, sa, da, ao, wm, r = bits(b, 1, 5, 5, 3, 5, 5, 3, 4)
        need(max(sc_, dc, sa, da) <= 18 and max(co, ao) <= 4 and not r, 'blend %d' % i)
    need(nattr <= 32 and nbind <= 32, 'vertex input counts')
    at = struct.unpack_from('<32I', s, 112); bi = struct.unpack_from('<32I', s, 240)
    need(not any(at[nattr:]) and not any(bi[nbind:]), 'unused vertex input not zero')
    binds = [b & 31 for b in bi[:nbind]]
    need(len(set(binds)) == nbind, 'binding twice')
    for a in at[:nattr]:
        loc, b, fmt, off, r = bits(a, 5, 5, 7, 11); need(b in binds and 1 <= fmt <= 123 and not r, 'vertex attribute')
    for b in bi[:nbind]:
        _, stride, rate, div, _ = bits(b, 5, 12, 1, 14); need(stride <= 2048 and div <= 1024 and (rate or div == 0), 'vertex binding')
    return dict(stages=stages, sha=sha, topo=topo, samples=max(rss, mss), color=[c for c in col if c], depth=ds, attrs=nattr, binds=nbind)

def load(path):
    b = open(path, 'rb').read()
    if len(b) < 32 or b[:8] != MAGIC: raise ValueError('not a pipeline list')
    v, st, en = struct.unpack_from('<3I', b, 8)
    if (st, en) != (STATE, ENTRY) or (v != 1 and b[:32] != HEADER): raise ValueError('header of another build')
    if (len(b) - 32) % ENTRY: raise ValueError('torn last entry')
    return v, [b[i:i + ENTRY] for i in range(32, len(b), ENTRY)]

def check(path, dump=None):
    v, es = load(path); bad = []
    if v != VERSION: bad.append('version %d, not %d' % (v, VERSION))
    if len(set(es)) != len(es): bad.append('an entry twice')
    for n, e in enumerate(es):
        try: d = decode(e)
        except ValueError as x: bad.append('entry %d: %s' % (n, x)); continue
        if dump is not None:
            for h in d['sha'].values():
                if h.hex() not in dump: bad.append('entry %d: %s is no shader of the game' % (n, h.hex()))
    raw = b''.join(es)
    for m in re.finditer(rb'[\x20-\x7e]{12,}|(?:[\x20-\x7e]\0){8,}', raw): bad.append('text at entry %d: %r' % (m.start() // ENTRY, m.group()[:40]))
    for w in (b'DXBC', b'DXIL', b'SHEX', b'SHDR', b'\x03\x02\x23\x07', b'\x7fELF'):
        if w in raw: bad.append('mark of code or a container: %r' % w)
    return len(es), bad

if __name__ == '__main__':
    a = sys.argv[1:]
    if len(a) < 2 or a[0] not in ('check', 'show', 'merge'): sys.exit(__doc__)
    if a[0] == 'check':
        dump = None
        if '--dump' in a:
            i = a.index('--dump'); dump = {m.group(1) for f in os.listdir(a[i + 1]) for m in [re.search(r'([0-9a-f]{40})', f)] if m}; del a[i:i + 2]
        rc = 0
        for p in a[1:]:
            try: n, bad = check(p, dump)
            except ValueError as x: n, bad = 0, [str(x)]
            print('%s: %d pipelines, %s' % (p, n, 'only hashes and render states' if not bad else '%d faults' % len(bad)))
            for b in bad[:20]: print('  ' + b)
            rc |= bool(bad)
        sys.exit(rc)
    if a[0] == 'show':
        v, es = load(a[1]); ds = [decode(e) for e in es]
        print('version %d, %d pipelines, %d shaders' % (v, len(es), len({h for d in ds for h in d['sha'].values()})))
        for k in ('stages', 'samples', 'depth', 'topo'): print(' ', k, dict(collections.Counter(d.get(k) for d in ds)))
        sys.exit()
    seen = {}
    for p in a[2:]:
        try: v, es = load(p)
        except ValueError as x: print('%s: left out, %s' % (p, x)); continue
        new = [e for e in es if e not in seen and NONE not in [e[i:i + 20] for i in range(0, 100, 20)]]
        for e in new: decode(e); seen[e] = 1
        print('%s: version %d, %d pipelines, %d new' % (p, v, len(es), len(new)))
    tmp = a[1] + '.part'
    with open(tmp, 'wb') as f: f.write(HEADER + b''.join(sorted(seen)))
    os.replace(tmp, a[1]); print('%s: %d pipelines' % (a[1], len(seen)))
