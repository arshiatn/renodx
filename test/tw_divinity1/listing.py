# A small numpy interpreter of fxc's listings (ps_4 / ps_5): a shader's own instructions for N pixels at once, in float32.
# No drawing, no rasteriser, no driver. The listings are written with /Lx: without it fxc rounds each literal to six decimals.
import re
import numpy as np
C = 'xyzw'
np.seterr(all='ignore')
F = np.float32


def bits(a): return a.view(np.uint32)


def flt(a): return a.astype(np.uint32).view(np.float32)


def split_ops(s):
    out, d, c = [], 0, ''
    for ch in s:
        if ch in '([': d += 1
        if ch in ')]': d -= 1
        if ch == ',' and d == 0:
            out.append(c.strip()); c = ''
        else: c += ch
    if c.strip(): out.append(c.strip())
    return out


def load(path):
    L = open(path, encoding='utf8', errors='replace').read().splitlines()
    i = next(k for k, l in enumerate(L) if re.match(r'^\s*[pvc]s_\d', l))
    ins, temps, icb, xt = [], 0, None, {}
    k = i + 1
    while k < len(L):
        l = L[k].split('//')[0].strip(); ln = k + 1; k += 1
        if not l: continue
        if l.startswith('dcl_immediateConstantBuffer'):
            while l.count('{') > l.count('}'):
                l += ' ' + L[k].strip(); k += 1
            v = [parse_num(x) for x in re.findall(r'[-+\w.#]+', l[l.index('{'):])]
            icb = np.array(v, np.uint32).reshape(-1, 4).view(np.float32); continue
        m = re.match(r'dcl_temps (\d+)', l)
        if m: temps = int(m.group(1)); continue
        m = re.match(r'dcl_indexableTemp x(\d+)\[(\d+)\]', l)
        if m: xt[int(m.group(1))] = int(m.group(2)); continue
        if l.startswith('dcl_'): continue
        op, _, rest = l.partition(' ')
        if op.startswith(('sample', 'ld', 'gather', 'resinfo')) and '(' in op: op = op.split('(')[0]
        ins.append((ln, op, split_ops(rest)))
    return dict(ins=ins, temps=temps, icb=icb, x=xt)


def parse_num(t):
    t = t.strip()
    if t.startswith('0x'): return int(t, 16)
    if re.match(r'^-?\d+$', t): return int(t) & 0xffffffff
    if '#' in t or 'nan' in t.lower(): return 0x7fc00000
    if 'inf' in t.lower(): return 0xff800000 if t[0] == '-' else 0x7f800000
    return int(np.array([float(t)], np.float32).view(np.uint32)[0])


INT = {'iadd', 'ishl', 'ushr', 'ishr', 'imul', 'imax', 'imin', 'ieq', 'ine', 'ilt', 'ige', 'and', 'or', 'xor', 'not', 'itof', 'utof',
       'ineg', 'umax', 'umin', 'ult', 'uge', 'umul', 'imad', 'udiv', 'bfi', 'ubfe', 'ibfe'}


class Run:
    def __init__(s, sh, n, cb, inp, sample, nosat=(), log=None):
        s.sh, s.n, s.cb, s.inp, s.sample = sh, n, cb, inp, sample
        s.r = np.zeros((max(sh['temps'], 1), n, 4), F); s.o = np.zeros((8, n, 4), F); s.odepth = None
        s.x = {k: np.zeros((v, n, 4), F) for k, v in sh['x'].items()}
        s.nosat = set(nosat); s.log = log; s.dead = np.zeros(n, bool)

    def idx(s, t):
        t = t.strip()
        if re.match(r'^\d+$', t): return int(t)
        v = 0
        for p in t.split('+'):
            p = p.strip()
            if re.match(r'^\d+$', p): v = v + int(p)
            else: v = v + bits(s.src(p + '')[:, 0].copy()).astype(np.int64)
        return v

    def raw(s, t):
        if t.startswith('l('):
            v = [parse_num(x) for x in t[2:-1].split(',')]
            if len(v) == 1: v = v * 4
            return np.broadcast_to(np.array(v, np.uint32).view(F), (s.n, 4))
        m = re.match(r'^(r|v|o|cb|icb|x)(\d*)((?:\[.*\])?)$', t)
        k, num, ix = m.groups()
        if k == 'r': return s.r[int(num)]
        if k == 'o': return s.o[int(num)]
        if k == 'v':
            return s.inp[int(num)]
        i = s.idx(ix[1:-1])
        a = s.sh['icb'] if k == 'icb' else s.x[int(num)] if k == 'x' else s.cb[int(num)]
        if k == 'x':
            return a[i] if np.isscalar(i) else a[np.clip(i, 0, len(a) - 1), np.arange(s.n)]
        if np.isscalar(i): return np.broadcast_to(a[i], (s.n, 4)) if a.ndim == 2 else a[i]
        return a[np.clip(i, 0, len(a) - 1)]

    def src(s, t, isint=False):
        neg = ab = False
        if t.startswith('-'): neg = True; t = t[1:]
        if t.startswith('|'): ab = True; t = t.strip('|')
        m = re.match(r'^(.*\]|[a-z]+\d*)\.([xyzw]+)$', t) if not t.startswith('l(') else None
        sw = 'xyzw'
        if m: t, sw = m.groups()
        a = s.raw(t)
        if sw != 'xyzw':
            sw = sw + sw[-1] * (4 - len(sw)); a = a[:, [C.index(c) for c in sw]]
        if ab: a = np.abs(a)
        if neg: a = flt((-(bits(np.ascontiguousarray(a)).astype(np.int64))) & 0xffffffff) if isint else -a
        return np.ascontiguousarray(a)

    def dst(s, t, val, mask, isflt=True, sat=False, ln=0):
        if t == 'null': return
        m = re.match(r'^(.*\]|[a-zA-Z]+\d*)(?:\.([xyzw]+))?$', t); t, w = m.groups(); w = w or 'xyzw'
        val = np.ascontiguousarray(np.broadcast_to(val, (s.n, 4)))
        if sat:
            if s.log is not None:
                q = val[:, [C.index(c) for c in w]][mask]
                e = s.log.setdefault(ln, [0, 0, 0., w]); e[0] += len(q); e[1] += int((q > 1.0001).any(1).sum()); e[2] = max(e[2], float(np.nanmax(q)) if q.size else 0)
            if ln in s.nosat: val = np.maximum(val, 0)
            else: val = np.where(val > 0, np.minimum(val, 1), 0).astype(F)
        if t.startswith('x'):
            mm = re.match(r'x(\d+)\[(.*)\]', t); i = s.idx(mm.group(2)); a = s.x[int(mm.group(1))]
            for c in w:
                j = C.index(c)
                if np.isscalar(i): a[i][mask, j] = val[mask, j]
                else: a[i[mask], np.nonzero(mask)[0], j] = val[mask, j]
            return
        a = s.o[int(t[1:])] if t[0] == 'o' and t[1:].isdigit() else s.r[int(t[1:])] if t[0] == 'r' else None
        if a is None: return
        for c in w:
            j = C.index(c); a[mask, j] = val[mask, j]

    def test(s, op, t):
        v = bits(s.src(t)[:, 0].copy()) != 0
        return v if op.endswith('nz') else ~v

    def go(s):
        ins = s.sh['ins']; n = s.n
        s.live = np.ones(n, bool)
        s.block(0, len(ins), np.ones(n, bool), None)
        return s.o

    def match(s, i):
        d = 0
        e = None
        for k in range(i + 1, len(s.sh['ins'])):
            op = s.sh['ins'][k][1]
            if op.startswith(('if', 'loop', 'switch')): d += 1
            elif op in ('endif', 'endloop', 'endswitch'):
                if d == 0: return e, k
                d -= 1
            elif op == 'else' and d == 0: e = k

    def block(s, a, b, mask, lp):
        ins = s.sh['ins']; i = a
        if not (mask & s.live).any(): return
        while i < b:
            ln, op, ops = ins[i]
            act = mask & s.live
            if lp is not None: act = act & lp['on']
            if op.startswith('if_'):
                e, end = s.match(i); t = s.test(op, ops[0])
                s.block(i + 1, e if e else end, act & t, lp)
                if e: s.block(e + 1, end, act & ~t, lp)
                i = end + 1; continue
            if op == 'loop':
                _, end = s.match(i); l2 = dict(on=act.copy(), brk=np.zeros(s.n, bool)); it = 0
                alive = act.copy()
                while alive.any() and it < 300:
                    l2['on'] = alive.copy(); s.block(i + 1, end, alive, l2); alive &= ~l2['brk'] & s.live; it += 1
                i = end + 1; continue
            if op.startswith('break'):
                t = act if op == 'break' else act & s.test(op, ops[0]); lp['brk'] |= t; lp['on'] = lp['on'] & ~t
            elif op.startswith('continue'):
                t = act if op == 'continue' else act & s.test(op, ops[0]); lp['on'] = lp['on'] & ~t
            elif op == 'ret': s.live &= ~act
            elif op.startswith('retc'): s.live &= ~(act & s.test(op, ops[0]))
            elif op.startswith('discard'): s.dead |= act & s.test(op, ops[0])
            else: s.one(ln, op, ops, act)
            i += 1

    def one(s, ln, op, ops, act):
        sat = op.endswith('_sat'); b = op[:-4] if sat else op
        S = lambda k, i=False: s.src(ops[k], i)
        W = lambda v, st=False: s.dst(ops[0], v, act, sat=sat, ln=ln)
        B = lambda c: W(flt(np.where(c, 0xffffffff, 0)))
        I = lambda k: bits(S(k, True).copy()).view(np.int32)
        if b == 'mov': W(S(1))
        elif b == 'mul': W(S(1) * S(2))
        elif b == 'mad': W(S(1) * S(2) + S(3))
        elif b == 'add': W(S(1) + S(2))
        elif b == 'div': W(S(1) / S(2))
        elif b in ('max', 'min'):
            v = (np.fmax if b == 'max' else np.fmin)(S(1), S(2))
            if b == 'min' and s.log is not None and any(o.startswith('l(1.0') for o in ops[1:]):
                x = S(1) if ops[2].startswith('l(') else S(2); w = ops[0].split('.')[-1]
                q = x[:, [C.index(c) for c in w]][act]; e = s.log.setdefault(ln, [0, 0, 0., w]); e[0] += len(q); e[1] += int((q > 1.0001).any(1).sum()); e[2] = max(e[2], float(np.nanmax(q)))
            if b == 'min' and ln in s.nosat: v = S(1) if ops[2].startswith('l(') else S(2)
            W(v)
        elif b in ('dp2', 'dp3', 'dp4'):
            k = int(b[2]); v = (S(1)[:, :k] * S(2)[:, :k]).sum(1, dtype=F); W(np.repeat(v[:, None], 4, 1))
        elif b == 'rsq': W(1 / np.sqrt(S(1)))
        elif b == 'rcp': W(1 / S(1))
        elif b == 'sqrt': W(np.sqrt(S(1)))
        elif b == 'exp': W(np.exp2(S(1)))
        elif b == 'log': W(np.log2(S(1)))
        elif b == 'frc': v = S(1); W(v - np.floor(v))
        elif b == 'round_ni': W(np.floor(S(1)))
        elif b == 'round_pi': W(np.ceil(S(1)))
        elif b == 'round_z': W(np.trunc(S(1)))
        elif b == 'round_ne': W(np.rint(S(1)))
        elif b == 'sincos':
            v = s.src(ops[2])
            a, c = np.sin(v), np.cos(v)
            if ops[0] != 'null': s.dst(ops[0], a, act)
            if ops[1] != 'null': s.dst(ops[1], c, act)
        elif b in ('lt', 'ge', 'eq', 'ne'):
            x, y = S(1), S(2); B({'lt': x < y, 'ge': x >= y, 'eq': x == y, 'ne': x != y}[b])
        elif b == 'movc': c = bits(S(1).copy()) != 0; W(np.where(c, S(2), S(3)))
        elif b in ('and', 'or', 'xor'):
            x, y = bits(S(1).copy()), bits(S(2).copy()); W(flt(x & y if b == 'and' else x | y if b == 'or' else x ^ y))
        elif b == 'not': W(flt(~bits(S(1).copy())))
        elif b in ('itof', 'utof'): W((I(1) if b == 'itof' else I(1).view(np.uint32)).astype(F))
        elif b in ('ftoi', 'ftou'): W(np.nan_to_num(S(1)).astype(np.int64).astype(np.int32).view(F))
        elif b in ('iadd', 'imax', 'imin', 'ishl', 'ushr', 'ishr'):
            x, y = I(1), I(2)
            v = {'iadd': lambda: x + y, 'imax': lambda: np.maximum(x, y), 'imin': lambda: np.minimum(x, y), 'ishl': lambda: x << (y & 31), 'ishr': lambda: x >> (y & 31), 'ushr': lambda: (x.view(np.uint32) >> (y & 31).view(np.uint32)).view(np.int32)}[b]()
            W(v.astype(np.int32).view(F))
        elif b == 'ineg': W((-I(1)).view(F))
        elif b in ('ieq', 'ine', 'ilt', 'ige', 'ult', 'uge'):
            x, y = I(1), I(2)
            if b[0] == 'u': x, y = x.view(np.uint32), y.view(np.uint32)
            B({'ieq': lambda: x == y, 'ine': lambda: x != y, 'ilt': lambda: x < y, 'ige': lambda: x >= y, 'ult': lambda: x < y, 'uge': lambda: x >= y}[b]())
        elif b in ('imul', 'umul'): s.dst(ops[1], (I(2) * I(3)).view(F), act)
        elif b == 'bfi':
            width, offset, insert, base = (I(k).view(np.uint32) for k in (1, 2, 3, 4))
            m = (((np.uint64(1) << (width & 31).astype(np.uint64)) - np.uint64(1)) << (offset & 31).astype(np.uint64)).astype(np.uint32)
            W(flt(((insert << (offset & 31)) & m) | (base & ~m)))
        elif b == 'imad': W((I(1) * I(2) + I(3)).view(F))
        elif b.startswith('deriv'): W(np.zeros((s.n, 4), F))
        elif b.startswith(('sample', 'ld', 'gather')):
            t = ops[2]; reg = t.split('.')[0]; sw = t.split('.')[1] if '.' in t else 'xyzw'
            v = s.sample(int(reg[1:]), S(1), b); v = v[:, [C.index(c) for c in sw]]; W(v)
        elif b.startswith('resinfo'): W(np.array([64, 64, 0, 1], np.uint32 if 'uint' in b else F).view(F))
        elif b in ('nop',): pass
        else: raise NotImplementedError(op)


def run(sh, n, cb, inp, sample=None, **k):
    r = Run(sh, n, cb, inp, sample, **k); r.go(); return r
