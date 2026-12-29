"""Traduz os microprogramas da VU1 (recomp/microvu, capturados com PS2_VUCAP) para C. Uso: vu.py pasta-saida
Cada (endereco, estado da linha de montagem) vira um trecho: esperas, Q/P e flags atrasados sao resolvidos aqui, nao na execucao."""
import sys, struct, glob, os, hashlib, collections
LAT, LIMIT = 4, 60000
PREGUICA = int(os.environ.get('PREGUICA', '14'))   # quantas instrucoes um inteiro vindo de vetor (MTIR) pode ficar na memoria antes de ser lido
def s11(x): return ((x & 0x7ff) ^ 0x400) - 0x400
COND = {0x28: '==', 0x29: '!=', 0x2c: '<', 0x2d: '>', 0x2e: '<=', 0x2f: '>='}
EFU = {0x70: 11, 0x71: 18, 0x72: 18, 0x73: 24, 0x74: 54, 0x75: 54, 0x76: 12, 0x78: 12, 0x79: 18, 0x7a: 12, 0x7c: 29, 0x7d: 54, 0x7e: 44}
EXPR = {0x70: 'sum3(S)', 0x71: 'ps_div(1, sum3(S))', 0x72: 'sqrtf(sum3(S))', 0x73: 'ps_div(1, sqrtf(sum3(S)))', 0x74: 'atan2f(S[1], S[0])', 0x75: 'atan2f(S[2], S[0])', 0x76: 'S[0] + S[1] + S[2] + S[3]',
        0x78: 'sqrtf(fabsf(x))', 0x79: 'ps_div(1, sqrtf(fabsf(x)))', 0x7a: 'ps_div(1, x)', 0x7c: 'sinf(x)', 0x7d: 'atanf(x)', 0x7e: 'expf(-x)'}
ACC_FIM = 0
SUBS = os.environ.get('SUBS', '1') == '1'
class Bad(Exception): pass
class Ins:
    def __init__(s, pc, lo, up):
        s.pc, s.raw = pc, lo; s.e = up >> 30 & 1; s.ibit = up >> 31
        s.ut, s.us, s.ud = up >> 16 & 31, up >> 11 & 31, up >> 6 & 31; mk = lambda x: (x >> 24 & 1) | (x >> 23 & 1) << 1 | (x >> 22 & 1) << 2 | (x >> 21 & 1) << 3
        s.um = mk(up); fn = up & 63; acc = 0; s.u = None; s.src = 'full'; s.bc = 0;
        if fn >= 60: fn = (up & 3) | (up >> 6 & 31) << 2; acc = 1
        if acc and fn == 47: pass
        elif acc and 16 <= fn < 24: s.u = 'itof' if fn < 20 else 'ftoi'; s.bc = fn & 3; s.ud = s.ut
        elif acc and fn == 29: s.u = 'abs'; s.ud = s.ut
        elif acc and fn == 31: s.u = 'clip'; s.ud = 0
        elif fn == 46: s.u = 'opmula' if acc else 'opmsub'; s.um = 7; s.ud = 32 if acc else s.ud
        else:
            N = ['add', 'sub', 'madd', 'msub', 'max', 'mini', 'mul']; op = 9
            if fn < 28: op = fn >> 2; s.src = 'bc'; s.bc = fn & 3
            elif fn < 40: op = [6, 4, 6, 5, 0, 2, 0, 2, 1, 3, 1, 3][fn - 28]; s.src = 'q' if [1, 0, 0, 0, 1, 1, 0, 0, 1, 1, 0, 0][fn - 28] else 'i'
            elif fn < 48: op = [0, 2, 6, 4, 1, 3, 9, 5][fn - 40]
            if op == 9 or acc and op in (4, 5): raise Bad('superior %08x' % up)
            s.u = N[op]
            if acc: s.ud = 32
        s.fmac = s.u in ('add', 'sub', 'madd', 'msub', 'mul', 'opmula', 'opmsub')
        s.op = s.k = None; s.wa = s.wb = 0; s.wq = False; s.lt, s.ls, s.ld, s.lm = lo >> 16 & 31, lo >> 11 & 31, lo >> 6 & 31, mk(lo); s.fsf, s.ftf = lo >> 21 & 3, lo >> 23 & 3
        if s.ibit or lo == 0x8000033c: return
        s.op = lo >> 25; s.i11 = s11(lo); s.i15 = (lo & 0x7ff) | (lo >> 10 & 0x7800); s.i12 = (lo & 0x7ff) | (lo >> 10 & 0x800); s.i24 = lo & 0xffffff
        if s.op == 1: s.wa = s.ls
        if s.op == 0x40:
            k = lo & 63
            if k < 0x3c:
                if k not in (0x30, 0x31, 0x32, 0x34, 0x35): raise Bad('inferior %08x' % lo)
                s.k = k; s.i5 = ((lo >> 6 & 31) ^ 16) - 16
            else:
                k = (lo & 3) | (lo >> 6 & 31) << 2; s.k = k + 0x100
                if k in (0x30, 0x31, 0x35, 0x37, 0x38, 0x3a, 0x3c, 0x42, 0x43) or k in EFU: s.wa = s.ls
                if k in (0x38, 0x39, 0x3a): s.wb = s.lt
                s.wq = 0x38 <= k <= 0x3b
        elif s.op not in (0, 1, 4, 5, 8, 9, 0x10, 0x11, 0x12, 0x13, 0x14, 0x15, 0x16, 0x17, 0x18, 0x1a, 0x1b, 0x1c, 0x20, 0x21, 0x24, 0x25) and s.op not in COND: raise Bad('inferior %08x' % lo)
    def branch(s): return s.op is not None and 0x20 <= s.op < 0x30
    def reads(s): return {r for r in ((s.us, s.ut) if s.u else ()) + (s.wa, s.wb) if r}
    def reads_mac(s): return s.op in (0x14, 0x16, 0x17, 0x18, 0x1a, 0x1b)
    def reads_clip(s): return s.op in (0x10, 0x12, 0x13, 0x1c)
    def reads_q(s): return s.u and s.src == 'q' or s.wq
    def ints(s):
        """Registradores inteiros que a metade inferior le ou escreve."""
        o, k = s.op, s.k; S, T, D = s.ls & 15, s.lt & 15, s.ld & 15
        if o is None: return ()
        if o == 0: return (S,)
        if o == 1: return (T,)
        if o in (4, 5, 8, 9, 0x18, 0x1a, 0x1b, 0x25) or o in COND: return (S, T)
        if o in (0x10, 0x12, 0x13): return (1,)
        if o in (0x14, 0x16, 0x17, 0x1c, 0x21): return (T,)
        if o == 0x24: return (S,)
        if o != 0x40: return ()
        if k < 0x100: return (S, T, D)
        return {0x134: (S,), 0x136: (S,), 0x135: (T,), 0x137: (T,), 0x13c: (T,), 0x13d: (S,), 0x13e: (S, T), 0x13f: (S, T), 0x168: (T,), 0x169: (T,), 0x16c: (S,)}.get(k, ())
    def reads_p(s): return s.op == 0x40 and (s.k == 0x164 or s.k == 0x17b or s.k - 0x100 in EFU)
class Prog:
    def __init__(s, data, entries, jumps):
        s.w = struct.unpack('<4096I', data); s.ent = sorted(entries); s.j = jumps; s.cache = {}; s.rets = {}; s.succ = {}
        s.discover()
    def at(s, pc):
        if pc not in s.cache: s.cache[pc] = Ins(pc, s.w[pc // 4], s.w[pc // 4 + 1])
        return s.cache[pc]
    def targets(s, i):
        if i.op in (0x20, 0x21) or i.op in COND: return [(i.pc + 8 + i.i11 * 8) & 0x3fff]
        return sorted(set(s.j.get(i.pc, ())) | (s.rets.get(i.ls & 15, set()) if i.op == 0x24 else set()))
    def walk(s, starts):
        """Instrucoes alcancaveis; segue o fluxo com o desvio pendente e o fim pendente."""
        seen = set(); st = [(p, None, 0) for p in starts]; pcs = set()
        while st:
            k = st.pop()
            if k in seen: continue
            seen.add(k); pc, jump, end = k; i = s.at(pc); pcs.add(pc); nx = [(pc + 8) & 0x3fff] if jump is None else [jump]
            if end: continue
            if i.branch():
                if jump is not None: raise Bad('desvio em espera de desvio %x' % pc)
                if i.op in (0x21, 0x25) and i.lt & 15: s.rets.setdefault(i.lt & 15, set()).add((pc + 16) & 0x3fff)
                tg = s.targets(i); d = (pc + 8) & 0x3fff
                for t in tg: st.append((d, t, i.e))
                if i.op in COND: st.append((d, None, i.e))
                elif not tg: st.append((d, None, 1))             # destino desconhecido: o interpretador assume
                s.succ.setdefault(pc, set()).add(d); s.succ.setdefault(d, set()).update(tg)
                continue
            for n in nx: st.append((n, None, i.e)); s.succ.setdefault(pc, set()).add(n)
        return pcs
    def discover(s):
        while True:
            n = sum(len(x) for x in s.rets.values()); s.succ = {}; s.pcs = s.walk(s.ent)
            if n == sum(len(x) for x in s.rets.values()): break
        s.pred = {}
        for a, b in s.succ.items():
            for t in b: s.pred.setdefault(t, set()).add(a)
        s.vai = {}; s.vem = {}                               # leitura -> faixas que tambem viram inteiro; MTIR -> usa esse inteiro
        for p in s.pcs:
            i = s.at(p)
            if i.op == 0x40 and i.k == 0x13c and i.lt & 15 and i.ls:
                d = s.origem(p, i.ls, i.fsf)
                if d:
                    s.vem[p] = 1
                    for q in d: s.vai.setdefault(q, set()).add((i.ls, i.fsf))
        # CLIPs que um FCGET (codigo inteiro) ainda pode ver: esses tambem viram numero (pk)
        s.pack = set(); ja = {}; st = [(p, 0) for p in s.pcs if s.at(p).op == 0x1c]
        while st:
            p, n = st.pop()
            if ja.get(p, 9) <= n: continue
            ja[p] = n
            if s.at(p).u == 'clip': s.pack.add(p); n += 1
            if n < 5: st += [(q, n) for q in s.pred.get(p, ())]
        # algum teste de recorte (FCAND ou FCOR) pode ver um CLIP feito antes deste programa?
        s.herda = False; ja = {}; st = [(e, 0) for e in s.ent]
        while st:
            p, n = st.pop()
            if ja.get(p, 9) <= n: continue
            ja[p] = n; i = s.at(p)
            if i.op in (0x12, 0x13): s.herda = True; break
            if i.op == 0x11: continue
            if i.u == 'clip': n += 1
            if n < 4 + 3: st += [(q, n) for q in s.succ.get(p, ())]
        # onde um recorte que fica visivel ainda pode ser visto por um teste de plano (FCOR)
        s.plano = set(); ja = {}; st = [(p, 0) for p in s.pcs if s.at(p).op == 0x13 and s.fcor(s.at(p)) is not None]
        while st:
            p, n = st.pop()
            if ja.get(p, 9) <= n: continue
            ja[p] = n; s.plano.add(p)
            if s.at(p).u == 'clip': n += 1
            if n < 6: st += [(q, n) for q in s.pred.get(p, ())]
        # quem precisa guardar o resultado para os flags MAC, e onde ele continua vivo
        s.need = set(); s.live = set(); s.fios(0); s.acc_de_fora = any(s.entra[e][32] for e in s.ent); s.fios()
        for r in [p for p in s.pcs if s.at(p).reads_mac()]:
            i = s.at(r)
            if i.op in (0x14, 0x17) or i.op == 0x16 and i.i12 & 0xfc0: raise Bad('flag acumulado em %x' % r)
            best = {}; st = [(r, 0)]
            while st:
                p, d = st.pop()
                if best.get(p, -1) >= min(d, 4): continue
                best[p] = min(d, 4); s.live.add(p)
                if d and s.at(p).fmac:
                    s.need.add(p)
                    if d >= 4: continue
                for q in s.pred.get(p, ()): st.append((q, d + 1))
        # faixas (x y z w = bits 1 2 4 8) que com certeza nao tem infinito/NaN, por registrador
        z = (15,) + (0,) * 31; s.clean = {p: None for p in s.pcs}; st = []
        for e in s.ent: s.clean[e] = z; st.append(e)
        while st:
            p = st.pop(); o = list(s.clean[p]); i = s.at(p); ld = s.ldest(i)
            if ld:
                src = o[i.ls] if i.k == 0x130 else (o[i.ls] >> 1 | (o[i.ls] & 1) << 3) if i.k == 0x131 else 0; o[ld] = o[ld] & ~i.lm | src & i.lm
            if i.u and i.ud and i.ud < 32: o[i.ud] = o[i.ud] & ~i.um if i.u == 'ftoi' else o[i.ud] | i.um
            for t in s.succ.get(p, ()):
                if t not in s.clean: continue
                n = tuple(o) if s.clean[t] is None else tuple(x & y for x, y in zip(s.clean[t], o))
                if n != s.clean[t]: s.clean[t] = n; st.append(t)
        # inteiros de valor conhecido
        s.const = {p: None for p in s.pcs}; st = []
        for e in s.ent: s.const[e] = (0,) + (None,) * 15; st.append(e)
        while st:
            p = st.pop(); o = list(s.const[p]); i = s.at(p); v = None; d = None
            if i.op in (8, 9): d = i.lt & 15; v = o[i.ls & 15]; v = None if v is None else (v + (i.i15 if i.op == 8 else -i.i15)) & 0xffff
            elif i.op == 0x40 and i.k == 0x32: d = i.lt & 15; v = o[i.ls & 15]; v = None if v is None else (v + i.i5) & 0xffff
            elif i.op == 0x40 and i.k < 0x100: d = i.ld & 15
            elif i.op in (0x10, 0x12, 0x13): d = 1
            elif i.op in (4, 0x14, 0x16, 0x17, 0x18, 0x1a, 0x1b, 0x1c, 0x21, 0x25): d = i.lt & 15
            elif i.op == 0x40 and i.k in (0x134, 0x136): d = i.ls & 15
            elif i.op == 0x40 and i.k in (0x135, 0x137, 0x13c, 0x13e, 0x168, 0x169): d = i.lt & 15
            if d: o[d] = v
            for t in s.succ.get(p, ()):
                if t not in s.const: continue
                n = tuple(o) if s.const[t] is None else tuple(x if x == y else None for x, y in zip(s.const[t], o))
                if n != s.const[t]: s.const[t] = n; st.append(t)
    def usos(s, i):
        """{registrador: faixas lidas} (32 = ACC); sem as que so passam adiante por escrita parcial."""
        u = {}
        def le(r, m): u[r] = u.get(r, 0) | m
        if i.u:
            le(i.us, 7 if i.u in ('clip', 'opmula', 'opmsub') else i.um)
            if i.u == 'clip': le(i.ut, 8)
            elif i.u in ('opmula', 'opmsub'): le(i.ut, 7)
            elif i.u not in ('itof', 'ftoi', 'abs'):
                if i.src == 'full': le(i.ut, i.um)
                elif i.src == 'bc': le(i.ut, 1 << i.bc)
            if i.u in ('madd', 'msub', 'opmsub'): le(32, i.um)
        if i.op == 1: le(i.ls, i.lm)
        elif i.op == 0x40 and i.k >= 0x100:
            k = i.k - 0x100
            if k in (0x30, 0x35, 0x37): le(i.ls, i.lm)
            elif k == 0x31: le(i.ls, (i.lm << 1 | i.lm >> 3) & 15)
            elif k in (0x38, 0x3a): le(i.ls, 1 << i.fsf); le(i.lt, 1 << i.ftf)
            elif k == 0x39: le(i.lt, 1 << i.ftf)
            elif k in (0x3c, 0x42, 0x43): le(i.ls, 1 << i.fsf)
            elif k in EFU: le(i.ls, 15)
        return u
    def fios(s, volta=15):
        """Faixas ainda vivas depois de cada instrucao. No fim do programa: todos os VF (o proximo programa pode ler) e nada do ACC, que todo programa escreve antes de ler
        (conferido em main); num desvio que pode voltar ao interpretador, tudo."""
        s.vivo = {p: [0] * 33 for p in s.pcs}; antes = {}; st = list(s.pcs); bail = {t for p in s.pcs if s.at(p).op in (0x24, 0x25) for t in s.succ.get(p, ())} | {p for p in s.pcs if s.at(p).op in (0x24, 0x25)}
        fim = {(p + 8) & 0x3fff for p in s.pcs if s.at(p).e}
        for p in s.pcs:
            if p in bail: s.vivo[p] = [15] * 32 + [volta]
            elif p in fim or not s.succ.get(p): s.vivo[p] = [15] * 32 + [ACC_FIM]
        while st:
            p = st.pop(); o = list(s.vivo[p]); i = s.at(p); ld = s.ldest(i)
            if i.u and i.ud: o[i.ud] &= ~i.um
            if ld: o[ld] &= ~i.lm
            for r, m in s.usos(i).items(): o[r] |= m
            if antes.get(p) == o: continue
            antes[p] = o
            for q in s.pred.get(p, ()):
                v = s.vivo.get(q)
                if v is None: continue
                n = [a | b for a, b in zip(v, o)]
                if n != v: s.vivo[q] = n; st.append(q)
        s.entra = antes
    def fcor(s, i):
        """FCOR que pergunta se os tres ultimos pontos estao fora do mesmo plano: a meia palavra correspondente de pl."""
        n = ~i.i24 & 0xffffff; b = n & 63
        if n != b * 0x1041 or not b or b & b - 1: return None
        b = b.bit_length() - 1; return (b >> 1) + 4 * (b & 1)
    def origem(s, pc, reg, faixa):
        """Se todo valor desta faixa que chega em pc veio de uma leitura da memoria deste programa, os enderecos dessas leituras."""
        out = set(); ja = set(); st = [pc]
        while st:
            p = st.pop()
            if p in s.ent: return None
            for q in s.pred.get(p, ()):
                if q in ja: continue
                ja.add(q); i = s.at(q)
                if i.u and i.ud == reg and i.um >> faixa & 1: return None
                if s.ldest(i) == reg and i.lm >> faixa & 1:
                    if i.op == 0 or i.k in (0x134, 0x136): out.add(q); continue
                    return None
                st.append(q)
        return out
    def ldest(s, i): return i.lt if i.op == 0 or i.op == 0x40 and i.k in (0x130, 0x131, 0x134, 0x136, 0x13d, 0x140, 0x141, 0x164) else 0
    def near(s, pc, test, depth):
        """Menor distancia (em instrucoes) ate alguma que satisfaca test, dentro de depth."""
        lv = {pc}
        for d in range(depth):
            if any(test(s.at(p)) for p in lv if p in s.pcs): return d
            lv = {t for p in lv for t in s.succ.get(p, ())}
        return 99

class Gen:
    def __init__(s, prog, name):
        s.p, s.name, s.ids, s.refs, s.out, s.todo, s.used, s.wr, s.vi = prog, name, {}, set(), [], [], set(), set(), set(); s.n = 0; s.ints_vet = set()
    def f(s, r, w=False): s.used.add(r); w and s.wr.add(r); return 'f%d' % r if r else 'vf0'
    def i(s, r): r &= 15; r and s.vi.add(r); return 'i%d' % r if r else '0u'
    def norm(s, pc, st, o):
        """Tira do estado o que nao muda mais nada a partir de pc (junta caminhos equivalentes)."""
        rd, q, p, cl, mv, mp, old, lz = st; P = s.p; keep = []
        for r, n in rd:
            if P.near(pc, lambda i: r in i.reads(), n) < n: keep.append((r, n))
        if q is not None and P.near(pc, Ins.reads_q, q) == 99: o.append('QNOW();'); q = None
        if p is not None and P.near(pc, Ins.reads_p, p) == 99: o.append('PNOW();'); p = None
        if cl and P.near(pc, Ins.reads_clip, cl[-1][0]) == 99: s.confirma(cl, o, pc); cl = ()
        if pc not in P.live: mv, mp = None, ()
        i = P.at(pc)
        if not (old and i.op in COND and old in (i.ls & 15, i.lt & 15 if i.op < 0x2a else 0)): old = 0
        return (tuple(keep), q, p, cl, mv, mp, old, lz)
    def confirma(s, cl, o, pc):
        """Recortes que ficam visiveis: tipo < 0 e uma constante (FCSET); >= 0 e o vetor p%d. Os tres ultimos ficam em vetores (h0 h1 h2, ver vu_priv.h)."""
        for _, x in cl: o.append('CCTE(0x%xu);' % (-1 - x) if x < 0 else 'CPOE(p%d);' % x if x < 8 else 'CPOE(p%d); pk = (pk << 6 | CLE(%d)) & 0xfff;' % (x - 8, x - 8))
        if pc in s.p.plano: o.append('CPL();')
    def lugar(s, cl): return next(x for x in range(8) if x not in {y & 7 for _, y in cl if y >= 0})
    def adv(s, st, n, o, pc):
        rd, q, p, cl, mv, mp, old, lz = st
        if not n: return st
        rd = tuple((r, k - n) for r, k in rd if k > n)
        if q is not None: q -= n
        if q is not None and q <= 0: o.append('QNOW();'); q = None
        if p is not None: p -= n
        if p is not None and p <= 0: o.append('PNOW();'); p = None
        cl = [(k - n, x) for k, x in cl]; v = sum(k <= 0 for k, x in cl)
        if v: s.confirma(cl[:v], o, pc); cl = cl[v:]
        mp = [(k - n, m) for k, m in mp]; v = sum(k <= 0 for k, m in mp)
        if v: mv = mp[v - 1][1]; o.append('mv = m%d;' % (v - 1) + ''.join(' m%d = m%d;' % (j - v, j) for j in range(v, len(mp)))); mp = mp[v:]
        return (rd, q, p, tuple(cl), mv, tuple(mp), old, lz)
    def go(s, key):
        if key not in s.ids: s.todo.append(key)
        s.refs.add(key); return key
    def emit_from(s, key):
        while True:
            if key in s.ids: s.refs.add(key); s.out.append(('goto', key)); return
            s.ids[key] = len(s.ids); s.n += 1
            if s.n > LIMIT: raise Bad('programa grande demais')
            s.out.append(('label', key)); key = s.step(key)
            if key is None: return
    def step(s, key):
        pc, jump, end, st = key; P = s.p; i = P.at(pc); o = []; cl_in = P.clean.get(pc) or (15,) + (0,) * 31; vivo = P.vivo[pc]; vu1 = not s.name.startswith('vu0_'); rd = dict(st[0]); f = s.f
        L = lambda t: s.out.append(('c', t))
        poe = (lambda a, b, m, r: b if m == 15 or not vivo[r] & ~m & 15 else 'v_poe(%s, %s, %d)' % (a, b, m)) if vu1 else (lambda a, b, m, r: b if m == 15 else 'v_sel(%s, %s, M(%d))' % (a, b, m))
        lz = st[7]
        if lz:                                               # inteiros pendentes que esta instrucao usa, ou que ja esperaram bastante
            tq = i.ints(); fica = []
            for g, x, l, n in lz:
                if g in tq or n <= 0: o.append('i%d = LEI(%d, %d);' % (g, x, l))
                else: fica.append((g, x, l, n - 1))
            st = st[:7] + (tuple(fica),)
        w = max(rd.get(i.wa, 0), rd.get(i.wb, 0), (st[1] or 0) if i.wq else 0); st = s.adv(st, w, o, pc); rd = dict(st[0]); held = w
        if i.u: w = max(rd.get(i.us, 0), rd.get(i.ut, 0)); st = s.adv(st, w, o, pc); held += w
        rdt, q, p, cl, mv, mp, old, lz = st; ur = None; body = []
        if held: old = 0                                     # com espera no meio, o desvio ja ve o valor novo
        if i.u:
            # VU1 (so desenho), conta que nenhum teste de sinal le: V1_* deixa o console usar a instrucao direta (vu_priv.h)
            free = not s.name.startswith('vu0_') and not (i.fmac and pc in P.need) and i.u in ('add', 'sub', 'mul', 'madd', 'msub', 'ftoi', 'opmula', 'opmsub'); CI, CO = ('V1_IN', 'V1_OUT') if free else ('v_cl', 'V1_OUTX') if vu1 else ('v_cl', 'CL')
            c = lambda r, m=i.um: f(r) if not m & ~cl_in[r] else (CI + ('(%s)' if free else '(%s, big)')) % f(r); a = c(i.us, 7 if i.u in ('clip', 'opmula', 'opmsub') else i.um); one = i.src == 'bc' and i.ut == 0 and i.bc == 3
            b = {'full': lambda: c(i.ut), 'bc': lambda: ('one' if i.bc == 3 else 'zero') if i.ut == 0 else 'v_bc(%s, %d)' % (c(i.ut, 1 << i.bc), i.bc), 'q': lambda: 'qv', 'i': lambda: 'iv'}[i.src]() if i.u not in ('itof', 'ftoi', 'abs', 'clip') else ''
            mul = CO + '(%s)' % a if one and i.um & ~cl_in[i.us] else a if one else CO + '(v_mul(%s, %s))' % (a, b)
            if i.u == 'add': ur = CO + '(v_add(%s, %s))' % (a, b)
            elif i.u == 'sub': ur = CO + '(v_sub(%s, %s))' % (a, b)
            elif i.u == 'mul': ur = mul
            elif i.u in ('madd', 'msub') and free and not one: ur = 'V1_%s(acc, %s, %s)' % (i.u.upper(), a, b)
            elif i.u in ('madd', 'msub') and not s.name.startswith('vu0_') and not one: ur = 'V1_%sX(acc, %s, %s)' % (i.u.upper(), a, b)   # resultado com teste de sinal
            elif i.u == 'madd': ur = CO + '(v_add(acc, %s))' % mul
            elif i.u == 'msub': ur = CO + '(v_sub(acc, %s))' % mul
            elif i.u in ('max', 'mini') and i.src == 'full' and i.us == i.ut: ur = a   # copia: os bits passam como estao
            elif i.u == 'max': ur = 'v_bmax(%s, %s)' % (a, b)
            elif i.u == 'mini': ur = 'v_bmin(%s, %s)' % (a, b)
            elif i.u == 'itof': ur = 'v_itof(%s)' % f(i.us); ur = 'v_mul(%s, v_set1(%s))' % (ur, ['1', '1.0f / 16', '1.0f / 4096', '1.0f / 32768'][i.bc]) if i.bc and not vu1 else 'V1_ITOF(%s, %d)' % (f(i.us), [0, 4, 12, 15][i.bc]) if i.bc else ur
            elif i.u == 'ftoi' and i.bc and vu1: ur = 'V1_FTOI(%s, %d)' % (a, [0, 4, 12, 15][i.bc])
            elif i.u == 'ftoi': ur = 'v_ftoi(%s)' % (CO + '(v_mul(%s, v_set1(%s)))' % (a, ['1', '16', '4096', '32768'][i.bc]) if i.bc else a)
            elif i.u == 'abs': ur = 'v_abs(%s)' % a
            elif i.u == 'clip':
                x = s.lugar(cl); body.append('p%d = %s;' % (x, 'v_corte1(%s)' % a if not i.ut else 'v_corte(%s, %s)' % (a, f(i.ut))))
                if pc in P.pack: body.append('CGR(%d, v_pacote(p%d));' % (x, x)); x += 8
                cl += ((4, x),)
            else:
                ur = CO + '(v_mul(v_yzx(%s), v_zxy(%s)))' % (a, c(i.ut, 7)); ur = ur if i.u == 'opmula' else CO + '(v_sub(acc, %s))' % ur
            if ur: body.insert(0, 'ur = %s;' % ur)
            if i.fmac and pc in P.need: body.append('m%d = ur;' % len(mp)); mp += ((4, i.um),)
        st = (rdt, q, p, cl, mv, mp, 0, lz)
        # inferior
        lr = None; ld = P.ldest(i); old_n = 0; t = s.i; vs, vt = t(i.ls), t(i.lt); nxt = P.succ.get(pc, ())
        def svi(n, e, delay=True):
            nonlocal old_n
            n &= 15
            if not n: return
            if delay and any(P.at(x).op in COND and n in (P.at(x).ls & 15, P.at(x).lt & 15) for x in nxt): body.append('ov = %s;' % t(n)); old_n = n
            body.append(('%s = %s;' if vu1 else '%s = (%s) & 0xffff;') % (t(n), e))   # VU1: a metade de cima fica suja; quem precisa dos 16 bits exatos corta na hora (corta)
        mem = lambda e: 'VMEM(%s)' % e; lane = next((k for k in range(3) if i.lm >> k & 1), 3); new_jump = None
        off = lambda base, k: '%du' % (k & 0x3ff) if base == '0u' else '%s + %du' % (base, k & 0xffff) if not vu1 else '%s %s %du' % (base, '+' if k >= 0 else '-', abs(k)) if k else base
        corta = lambda x: x if not vu1 or x == '0u' else '(%s & 0xffff)' % x
        def store(addr, r):
            v = f(r)
            if i.lm == 15: body.append('v_storele(%s, %s);' % (mem(addr), v))
            elif i.lm and vu1: body.append('v_parte(%s, %s, %d);' % (mem(addr), v, i.lm))
            elif i.lm: body.append('{ u8 *q_ = %s; v_storele(q_, v_sel(v_loadle(q_), %s, M(%d))); }' % (mem(addr), v, i.lm))
        if i.ibit: body.append('ivr = 0x%08xu; iv = v_set1(cl(u2f(ivr)));' % i.raw)
        elif i.op is not None:
            op, k = i.op, i.k
            def tambem(addr):
                if vu1:
                    for x, l in sorted(P.vai.get(pc, ())): s.ints_vet.add((x, l)); body.append('x%d_%d = rd32(%s + %d);' % (x, l, mem(addr), l * 4))
            if op == 0: lr = 'v_loadle(%s)' % mem(off(vs, i.i11)); tambem(off(vs, i.i11))
            elif op == 1: store(off(vt, i.i11), i.ls)
            elif op == 4: svi(i.lt, 'rd32(%s + %d)' % (mem(off(vs, i.i11)), lane * 4), False)
            elif op == 5: body += ['wr32(%s + %d, %s);' % (mem(off(vs, i.i11)), j * 4, corta(vt)) for j in range(4) if i.lm >> j & 1]
            elif op in (8, 9): svi(i.lt, '%s %s %du' % (vs, '+' if op == 8 else '-', i.i15))
            elif op == 0x10: svi(1, 'CVI() == 0x%xu' % i.i24, False)
            elif op == 0x11: st = st[:3] + (cl + ((4, -1 - i.i24),),) + st[4:]
            elif op == 0x12: svi(1, {0x3ffff: 'cr_algum(v_ou(h0, v_ou(h1, h2)))', 0x3f: 'cr_algum(h0)'}.get(i.i24, '(CVI() & 0x%xu) != 0' % i.i24), False)
            elif op == 0x13:
                k_ = P.fcor(i)
                if k_ is not None: svi(1, 'FORA(%d)' % k_, False)
                else: svi(1, '((CVI() | 0x%xu) & 0xffffff) == 0xffffff' % i.i24, False)
            elif op == 0x15: body.append('v->status = (v->status & 0x3f) | %du;' % (i.i12 & 0xfc0))
            elif op == 0x1c: svi(i.lt, 'pk', False)
            elif op in (0x16, 0x18, 0x1a, 0x1b):
                mac = 'v->mac' if mv is None else 'vu_mac(mv, %d)' % mv
                kw = P.const[pc][i.ls & 15] if P.const.get(pc) else None; bits = [b for b in range(16) if mv is not None and kw is not None and kw >> b & 1 and mv >> (3 - b % 4) & 1 and b < 8 or mv is not None and kw is not None and kw >> b & 1 and b >= 12 and mv >> (3 - b % 4) & 1]
                if op == 0x16 and mv is not None and i.i12 in (1, 2): svi(i.lt, '%s(mv, %d) ? %du : 0u' % ('vu_zero' if i.i12 == 1 else 'vu_neg', mv, i.i12), False)
                elif op == 0x1a and mv is not None and kw is not None and (not bits or len(bits) == 1 and bits[0] < 8): svi(i.lt, '%s(mv, %d) ? %du : 0u' % ('vu_zero' if bits[0] < 4 else 'vu_neg', 1 << (3 - bits[0] % 4), 1 << bits[0]) if bits else '0u', False)
                elif op == 0x16: svi(i.lt, 'vu_status(%s) & %du' % (mac, i.i12), False)
                elif op == 0x1a: svi(i.lt, ('vu_macbits(mv, %d, %s)' % (mv, vs)) if mv is not None else 'v->mac & %s' % vs, False)
                else: svi(i.lt, '%s %s %s' % (mac, '==' if op == 0x18 else '|', corta(vs)), False)
            elif op in (0x20, 0x21):
                if op == 0x21: svi(i.lt, '%du' % ((pc + 16) >> 3))
                new_jump = ('B', P.targets(i)[0])
            elif op in (0x24, 0x25):
                body.append('jt = %s * 8 & 0x3fff;' % vs); new_jump = ('I', pc)
                if op == 0x25: svi(i.lt, '%du' % ((pc + 16) >> 3))
            elif op in COND:
                a = 'ov' if old and old == (i.ls & 15) else vs; b = '0' if op >= 0x2c else '(s16)' + ('ov' if old and old == (i.lt & 15) else vt)
                body.append('t = (s16)%s %s %s;' % (a, COND[op], b)); new_jump = ('C', P.targets(i)[0])
            elif k < 0x100:
                if k == 0x32: svi(i.lt, '%s + %du' % (vs, i.i5 & 0xffff) if not vu1 else '%s %s %du' % (vs, '+' if i.i5 >= 0 else '-', abs(i.i5)))
                else: svi(i.ld, '%s %s %s' % (vs, {0x30: '+', 0x31: '-', 0x34: '&', 0x35: '|'}[k], vt))
            else:
                k -= 0x100; S, T = f(i.ls), f(i.lt) if k in (0x38, 0x39, 0x3a) else ''
                if k == 0x30: lr = S
                elif k == 0x31: lr = 'v_rot1(%s)' % S
                elif k == 0x34: tambem(vs); body.append('lr = v_loadle(%s);' % mem(vs)); lr = 'lr'; svi(i.ls, vs + ' + 1')
                elif k == 0x35: store(vt, i.ls); svi(i.lt, vt + ' + 1')
                elif k == 0x36: svi(i.ls, vs + ' - 1'); lr = 'v_loadle(%s)' % mem(vs if i.ls & 15 else '0xffffu'); tambem(vs if i.ls & 15 else '0xffffu')
                elif k == 0x37: svi(i.lt, vt + ' - 1'); store(vt if i.lt & 15 else '0xffffu', i.ls)
                elif k in (0x38, 0x39, 0x3a):
                    c = lambda r, l: ('one' if l == 3 else 'zero') if not r else 'v_bc(%s, %d)' % (f(r) if cl_in[r] >> l & 1 else 'v_cl(%s, big)' % f(r), l)
                    x, y = c(i.ls, i.fsf), c(i.lt, i.ftf)
                    if st[1] is not None: body.append('QNOW();')
                    body.append('nq = %s;' % {0x38: 'vu_inv(%s)' % y if vu1 and x == 'one' else 'vu_div(%s, %s)' % (x, y), 0x39: 'vu_sqrt(%s)' % y, 0x3a: 'vu_div(%s, vu_sqrt(%s))' % (x, y)}[k]); st = (st[0], 13 if k == 0x3a else 7) + st[2:]
                elif k == 0x3b: pass
                elif k == 0x3c:
                    n = i.lt & 15
                    if vu1 and pc in P.vem: s.ints_vet.add((i.ls, i.fsf)); svi(i.lt, 'x%d_%d' % (i.ls, i.fsf))
                    elif vu1 and PREGUICA and n and len(lz) < 4 and not any(P.at(x).op in COND and n in (P.at(x).ls & 15, P.at(x).lt & 15) for x in nxt):
                        x = next(x for x in range(4) if x not in {y[1] for y in st[7]}); t(n); body.append('GEI(%d, %s);' % (x, S)); st = st[:7] + (tuple(sorted(st[7] + ((n, x, i.fsf, PREGUICA),))),)
                    else: svi(i.lt, 'v_lanei(%s, %d)' % (S, i.fsf))
                elif k == 0x3d: lr = 'v_seti((u32)(s32)(s16)%s)' % vs
                elif k == 0x3e: svi(i.lt, 'rd32(%s + %d)' % (mem(vs), lane * 4), False)
                elif k == 0x3f: body += ['wr32(%s + %d, %s);' % (mem(vs), j * 4, corta(vt)) for j in range(4) if i.lm >> j & 1]
                elif k in (0x40, 0x41):
                    if k == 0x40: body.append('v->r = ((v->r << 1) ^ (v->r >> 4 & 1) ^ (v->r >> 22 & 1)) & 0x7fffff;')
                    lr = 'v_seti(v->r | 0x3f800000)'
                elif k == 0x42: body.append('v->r = v_lanei(%s, %d) & 0x7fffff;' % (S, i.fsf))
                elif k == 0x43: body.append('v->r = (v->r ^ v_lanei(%s, %d)) & 0x7fffff;' % (S, i.fsf))
                elif k == 0x64: lr = 'v_seti(pr)'
                elif k == 0x68: svi(i.lt, 'v->top')
                elif k == 0x69: svi(i.lt, 'v->itop')
                elif k == 0x6c: body.append('vu_kick(v, %s);' % vs)
                elif k == 0x7b or k in EFU:
                    if st[2] is not None: st = s.adv(st, st[2], body, pc)
                    if k in EFU: body.append('{ float S[4], x; v_get(S, %s); x = cl(S[%d]); (void)x; np = f2u(cl(%s)); }' % (S, i.fsf, EXPR[k])); st = (st[0], st[1], EFU[k]) + st[3:]
                else: raise Bad('inferior k=%x' % k)
        rd = dict(st[0])
        if lr and ld:
            body.append('%s = %s;' % (f(ld, True), poe(f(ld), lr, i.lm, ld))); rd[ld] = LAT
            # a superior leu os valores antigos: ja estao em ur
        if ur and i.ud:
            d = 'acc' if i.ud == 32 else f(i.ud, True); body.append('%s = %s;' % (d, poe(d, 'ur', i.um, i.ud)))
            if i.ud != 32: rd[i.ud] = LAT
        if (ld or any(x.startswith('lr =') for x in body)) and ur is None: pass
        st = (tuple(sorted(rd.items())),) + st[1:6] + (old_n, st[7]); st = s.adv(st, 1, body, pc)
        L(' '.join(o + body)); at = lambda n, j, e, a=None: s.key(n, j, e, st, a)
        after = (pc + 8) & 0x3fff
        if end or jump and jump[0] == 'I':
            x = []; s.confirma(st[3], x, pc)
            for g, y, l, n in st[7]: x.append('i%d = LEI(%d, %d);' % (g, y, l))
            if x: L(' '.join(x))
            st = st[:3] + ((),) + st[4:7] + ((),)
        if end:
            if jump is None: L('v->end_pc = 0x%x; goto fim;' % after)
            elif jump[0] == 'B': L('v->end_pc = 0x%x; goto fim;' % jump[1])
            elif jump[0] == 'C': L('v->end_pc = t ? 0x%x : 0x%x; goto fim;' % (jump[1], after))
            else: L('v->end_pc = jt; goto fim;')
            return None
        if jump is None: return at(after, new_jump, i.e)
        if jump[0] == 'B': return at(jump[1], None, i.e)
        if jump[0] == 'C':
            a = []; k = s.go(at(jump[1], None, i.e, a)); s.out.append(('if', 't', k, ' '.join(a))); return at(after, None, i.e)
        tg = P.targets(P.at(jump[1])) if not i.e else []
        if i.e: raise Bad('fim em espera de desvio indireto')
        A = {x: [] for x in tg}; s.out.append(('switch', [(x, s.go(at(x, None, 0, A[x])), ' '.join(A[x])) for x in tg], jump[1])); return None
    def key(s, pc, jump, end, st, aresta=None):
        o = []; st = s.norm(pc, st, o)
        if aresta is not None: aresta += o                   # so para quem desvia: o outro caminho nao pode ver
        elif o: s.out.append(('c', ' '.join(o)))
        return (pc, jump, end, st)
    def run(s, entries):
        z = ((), None, None, (), None, (), 0, ()); head = []
        for e in entries: head.append((e, s.go((e, None, 0, z))))
        while s.todo: 
            k = s.todo.pop()
            if k not in s.ids: s.emit_from(k)
        lab = lambda k: 'L%d' % s.ids[k]; r = []
        regs = sorted(x for x in s.used if x); w = sorted(s.wr); vi = sorted(s.vi)
        r.append('static u32 %s(Vu *v, u32 pc)\n{\n    VU_LOCALS;' % s.name)
        for x in regs: r.append('    V4 f%d = v_load(v->vf[%d]);' % (x, x))
        for x in vi: r.append('    u32 i%d = v->vi[%d] & 0xffff;' % (x, x))
        if s.ints_vet: r.append('    u32 ' + ', '.join('x%d_%d = 0' % x for x in sorted(s.ints_vet)) + ';')
        r.append('    switch (pc) { %s default: return pc; }' % ' '.join('case 0x%x: goto %s;' % (e, lab(k)) for e, k in head))
        if s.p.herda: r.insert(len(r) - 1, '    CENTRA(); CPL();')
        for x in s.out:
            if x[0] == 'label':
                if x[1] in s.refs: r.append('%s: ;' % lab(x[1]))
            elif x[0] == 'c':
                if x[1]: r.append('    ' + x[1])
            elif x[0] == 'goto': r.append('    goto %s;' % lab(x[1]))
            elif x[0] == 'if': r.append('    if (%s) goto %s;' % (x[1], lab(x[2])) if not x[3] else '    if (%s) { %s goto %s; }' % (x[1], x[3], lab(x[2])))
            else: r.append('    switch (jt) { %s default: res = jt; v->end_pc = 0x%x; goto fim; }' % (' '.join('case 0x%x: %sgoto %s;' % (a, c and c + ' ', lab(k)) for a, k, c in x[1]), x[2]))
        r.append('fim:'); 
        for x in w: r.append('    v_store(v->vf[%d], f%d);' % (x, x))
        for x in vi: r.append('    v->vi[%d] = i%d%s;' % (x, x, '' if s.name.startswith('vu0_') else ' & 0xffff'))
        r.append('    VU_SAVE; return res;\n}'); return '\n'.join(r)

def main():
    out = sys.argv[1]; code = ['/* Gerado por recomp/vu.py. */', '#include "vu_priv.h"']; n = one(code, 'microvu', 'vu_') + one(code, 'microvu0', 'vu0_')
    open(os.path.join(out, 'vu_gerado.c'), 'w', newline='').write('\n'.join(code) + '\n'); print(n, 'entradas traduzidas')
def one(code, pasta, pre):
    own = {}; units = []; fails = []; f0 = pre == 'vu0_'
    caps = []; J0 = {}
    for b in sorted(glob.glob(os.path.join(os.path.dirname(os.path.abspath(__file__)), pasta, '*.bin'))):
        data = open(b, 'rb').read().ljust(0x4000, b'\0'); E = set()
        for l in open(b[:-4] + '.txt'):
            k, a, t = l.split(); a, t = int(a, 16), int(t, 16)
            if k == 'E': E.add(a)
            else: J0.setdefault(a, set()).add((t, data[a:a + 8], data[t:t + 64]))
        caps.append((b, data, E))
    for b, data, E in caps:
        # destino visto em outra captura vale aqui se o desvio e o codigo do destino forem os mesmos
        J = {a: {t for t, x, y in L if data[a:a + 8] == x and data[t:t + 64] == y} for a, L in J0.items()}
        # Chamadas (JALR) a sub-rotinas de luz: o jogo escolhe a rotina por objeto, e cada combinacao nova caia no interpretador (CRYSTAL2: 5b0 -> 3780 e outra -> 3108).
        # Toda chamada pelo mesmo registrador pode ir a qualquer rotina ja vista numa chamada dessas, se o codigo dela aqui for o mesmo. As voltas saem de rets.
        if SUBS and not f0:
            op = lambda a: struct.unpack_from('<I', data, a)[0]
            subs = collections.defaultdict(set)
            for a, L in J0.items():
                for t, x, y in L:
                    w = struct.unpack('<I', x[:4])[0]
                    if w >> 25 == 0x25 and data[t:t + 64] == y and any(y): subs[w >> 11 & 31].add(t)
            for a in range(0, 0x4000, 8):
                if op(a) >> 25 == 0x25 and not struct.unpack_from('<I', data, a + 4)[0] >> 31: J.setdefault(a, set()).update(subs[op(a) >> 11 & 31])
        global ACC_FIM; ACC_FIM = 15 if f0 else 0          # o ACC da VU0 volta para o jogo (c->vacc)
        mine = []; name = pre + os.path.basename(b)[:-4]
        for e in sorted(E):
            try:
                q = Prog(data, [e], J); pcs = sorted(q.pcs); R = []
                if not f0 and q.acc_de_fora: raise SystemExit('%s: %x le o ACC de outro programa: por ACC_FIM = 15' % (name, e))
                for p in pcs:
                    if R and R[-1][1] == p: R[-1][1] = p + 8
                    else: R.append([p, p + 8])
                h = hashlib.md5(b''.join(data[a:z] for a, z in R) + repr((e, R)).encode()).digest()
                if h in own: continue
                own[h] = 1; mine.append((e, R))
            except Bad as x: fails.append((name, hex(e), str(x)))
        if not mine: continue
        if f0:                                         # cada rotina da VU0 usa uns poucos registradores; juntas, cada chamada lia 26 e gravava 24
            for e, R in mine:
                u = '%s_%x' % (name, e)
                try: txt = Gen(Prog(data, [e], J), u).run([e])
                except Bad as x: fails.append((u, str(x))); continue
                code.append(txt.replace('VMEM(', 'VMEM0(').replace('vu_div(', 'vu0_div(')); by = b''.join(data[a:z] for a, z in R)
                code.append('static const u8 %s_c[] = { %s };' % (u, ','.join(map(str, by)))); code.append('static const u16 %s_r[] = { %s, 0, 0 };' % (u, ', '.join('%d, %d' % (a, z) for a, z in R))); units.append((-len(by), '{ 0x%x, %s, %s_r, %s_c }' % (e, u, u, u)))
            continue
        try: g = Gen(Prog(data, [e for e, _ in mine], J), name); txt = g.run([e for e, _ in mine])
        except Bad as x: fails.append((name, [hex(e) for e, _ in mine], str(x))); continue
        if f0: txt = txt.replace('VMEM(', 'VMEM0(').replace('vu_div(', 'vu0_div(')
        code.append(txt); print('%s: %d entradas, %d instrucoes -> %d (com variantes de estado)' % (name, len(mine), len(g.p.pcs), g.n))
        for e, R in mine:
            u = '%s_%x' % (name, e); by = b''.join(data[a:z] for a, z in R)
            code.append('static const u8 %s_c[] = { %s };' % (u, ','.join(map(str, by)))); code.append('static const u16 %s_r[] = { %s, 0, 0 };' % (u, ', '.join('%d, %d' % (a, z) for a, z in R))); units.append((-len(by), '{ 0x%x, %s, %s_r, %s_c }' % (e, name, u, u)))
    code.append('const VuUnit %sunits[] = { %s };\nconst u32 %sunit_count = %d;' % (pre, ',\n    '.join(x for _, x in sorted(units)) or '{ 0 }', pre, len(units)))
    print(pasta, len(units), 'traduzidas;', len(fails), 'recusadas'); [print('  recusada:', *x) for x in fails]; return len(units)
if __name__ == '__main__': main()
