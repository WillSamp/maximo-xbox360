"""Registradores do PS2 como variaveis locais do C. O Xbox 360 para dezenas de ciclos ao ler o que acabou de gravar; guardar cada registrador em Ctx custava isso o tempo todo.
Entrada: funcoes como listas de nos (ver gen em converter.py). Analise do programa inteiro, ate estabilizar:
  MOD[f]   registradores que f pode alterar (os que ela salva e devolve nao contam);   USA[f]  os que ela le antes de escrever;   VOLTA[f]  os que quem chama ainda le depois.
Regra: antes de chamar, grava em Ctx so USA[chamada]; depois, rele so o que MOD muda e ainda interessa; ao voltar, grava so VOLTA."""
import re, os
RD = re.compile(r'\b([RW])\((\d+)\)'); FR = re.compile(r'c->f\[(\d+)\]'); QR = re.compile(r'c->r\[(\d+)\]')
SAVE = re.compile(r'^(?:st128\(c, W\(29\) \+ \(u32\)(-?\d+), c->r\[(\d+)\]\);|st64\(c, W\(29\) \+ \(u32\)(-?\d+), \(u64\)R\((\d+)\)\);|v_stw\(c, W\(29\) \+ \(u32\)(-?\d+), c->f\[(\d+)\]\);)$')
REST = re.compile(r'^(?:c->r\[(\d+)\] = ld128\(c, W\(29\) \+ \(u32\)(-?\d+)\);|R\((\d+)\) = ld64\(c, W\(29\) \+ \(u32\)(-?\d+)\);|c->f\[(\d+)\] = v_ldw\(c, W\(29\) \+ \(u32\)(-?\d+)\);)$')
SLOT = re.compile(r'W\(29\) \+ \(u32\)(-?\d+)')
WR = 0xc | 3 << 32                                   # r2, r3, f0 e f1 voltam sempre: nem toda chamada por ponteiro da para achar
HOT = {int(l, 16) for l in open(os.path.join(os.path.dirname(os.path.abspath(__file__)), 'quentes.txt'))}   # rodam durante as fases (TRACO_UNICO): ficam juntas na memoria
THROW = {'main_0011f418', 'main_0011fe48'}   # mecanismo de excecao do C++: grava e troca todos os registradores
ABIDE = {'main_00103170', 'main_00180010', 'main_00180410'}   # salvam e devolvem por outro registrador (quadro enorme): cumprem a convencao, conferido a mao
GP = 0x30fbf0; M29 = 1 << 29; M28 = 1 << 28; SYS = 0x0ffc | M28 | M29 | 1 << 31
# Convencao da Sony, para chamadas por ponteiro: r4 a r11 e f12 a f19 sao argumentos; r16 a r23, r30 e f20 a f31 sao preservados; o resto pode mudar.
CS = 0x40ff0000 | 0xfff << 52; UU = 0xff0 | 0xff << 44; U = (0x8300fffe | (1 << 52) - (1 << 32)) & ~CS
# Depois de uma chamada, argumentos e temporarios que ela muda valem lixo (menos r2, r3, f0, f1, que voltam). Sem este corte, um falso uso sustentava o outro em
# circulo e quase toda chamada gravava e relia uns 15 registradores. As poucas funcoes que leem mesmo assim (f.dep, escritas a mao) ficam de fora do corte.
LIXO = ((1 << 64) - 1) & ~(CS | WR | M28 | M29 | 1 << 31 | 1)
def own_reads(f):
    """Registradores que a propria funcao le depois de uma chamada sem ter escrito."""
    cs = {i for i, _ in f.calls}; N = len(f.n); lin = [0] * (N + 1); w = list(range(N)); inq = set(w)
    while w:
        i = w.pop(); inq.discard(i); v = 0
        if i not in cs or f.n[i][0] == 'B':
            for j in f.succ[i]: v |= lin[j]
            u, d, kk = f.ud[i]; v = v & ~kk | (u & ~(1 << f.sv[i][0]) if f.sv[i] else u)
        if v != lin[i]:
            lin[i] = v
            for q in f.pred[i]:
                if q not in inq: inq.add(q); w.append(q)
    r = 0
    for i in cs:
        if f.n[i][0] in 'CD': r |= lin[i + 1]
    return r & LIXO
def save_of(t):
    m = SAVE.match(t)
    if m: g = m.groups(); return (int(g[1]), int(g[0])) if g[0] else (int(g[3]), int(g[2])) if g[2] else (32 + int(g[5]), int(g[4]))
def rest_of(t):
    m = REST.match(t)
    if m: g = m.groups(); return (int(g[0]), int(g[1])) if g[0] else (int(g[2]), int(g[3])) if g[2] else (32 + int(g[4]), int(g[5]))
def usedef(t):
    """(le, escreve, escreve com certeza)"""
    d = 0; body = t; m = re.match(r'(?:R\((\d+)\)|c->r\[(\d+)\]|c->f\[(\d+)\]) = ', t)
    if m: d = 1 << (int(m[1] or m[2]) if not m[3] else 32 + int(m[3])); body = t[m.end():]; k = d
    else:
        k = 0; m = re.match(r'if \(.*?\) (R\((\d+)\) = )', t)
        if m: d = 1 << int(m[2]); body = t[:m.start(1)] + t[m.end(1):]
    u = 0
    for x in RD.finditer(body): u |= 1 << int(x[2])
    for x in QR.finditer(body): u |= 1 << int(x[1])
    for x in FR.finditer(body): u |= 1 << 32 + int(x[1])
    if 'ps2_syscall' in t: u |= SYS; d |= 0xc
    return u & ~1, d & ~1, k & ~1
class F:
    def __init__(s, key, name, nodes, skip=False):
        s.key, s.name, s.n = key, name, nodes; lab = {x[1]: i for i, x in enumerate(nodes) if x[0] == 'L'}; s.succ = []; s.ud = []; s.skip = skip or bool(os.environ.get('LEGADO')) or name in ABIDE or any(x[0] == 'S' and ('ps2_syscall' in x[1] or 'ps2_trap' in x[1]) for x in nodes)
        for i, x in enumerate(nodes):
            k = x[0]
            if k in ('R', 'T', 'X', 'Y'): su = []
            elif k == 'G': su = [lab[x[1]]]
            elif k == 'B': su = ([lab[x[1]]] if x[1] is not None else []) + ([] if x[2] else [i + 1])
            elif k == 'K': su = [lab[x[1]], i + 1]
            elif k == 'I': su = [i + 1, x[2]]
            else: su = [i + 1]
            s.succ.append(su); s.ud.append(usedef(x[1]) if k in ('S', 'Q', 'I') else (0, 0, 0))
        live = {0}; w = [0]                                # o que da para alcancar
        while w:
            for j in s.succ[w.pop()]:
                if j < len(nodes) and j not in live: live.add(j); w.append(j)
        for i, x in enumerate(nodes):
            if i not in live and x[0] not in ('Q', 'E', 'I', 'L', 'Y'): nodes[i] = ('S', '') if x[0] != 'X' or not x[3] else ('Y', '    default: return; } }'); s.succ[i] = []; s.ud[i] = (0, 0, 0)
            elif i not in live: s.ud[i] = (0, 0, 0)
        va = [(i, q[0]) for i, x in enumerate(nodes) if x[0] == 'S' for q in [save_of(x[1])] if q and (4 <= q[0] <= 11 or 44 <= q[0] <= 51)]; s.va = {i: 1 << r for i, r in va} if len({r for _, r in va if r < 32}) >= 5 else {}
        s.live = live; s.pred = [[] for _ in nodes]
        for i, su in enumerate(s.succ):
            for j in su:
                if j < len(nodes): s.pred[j].append(i)
        s.own = 0; s.men = 0
        for u, d, _ in s.ud: s.own |= d; s.men |= u | d
        s.sv = [save_of(x[1]) if x[0] == 'S' else None for x in nodes]; s.rs = [rest_of(x[1]) if x[0] == 'S' else None for x in nodes]
        s.proper = 0; s.why = {}; s.slot = {}
        # pilha: quanto r29 ja andou em cada no (None: nao da para saber)
        dl = [None] * len(nodes); dl[0] = 0; w = [0]; s.bad29 = False
        while w:
            i = w.pop(); v = dl[i]; x = nodes[i]
            if x[0] == 'S' and x[1].startswith('R(29) = '):
                m = re.match(r'R\(29\) = SX32\(W\(29\) \+ \(u32\)(-?\d+)\);$', x[1]); 
                if m: v += int(m[1])
                elif x[1] == 'R(29) = SX32(W(29) + W(1));' and s.const1(i) is not None: v += s.const1(i)     # quadro grande: o tamanho vem em r1
                elif x[1] in ('R(29) = SX32(W(30) + W(0));', 'R(29) = R(30) + R(0);') and any(y[0] == 'S' and y[1] in ('R(30) = SX32(W(29) + W(0));', 'R(30) = R(29) + R(0);') for y in nodes): pass   # quadro guardado em r30
                else: s.bad29 = True; break
            for j in s.succ[i]:
                if j < len(nodes):
                    if dl[j] is None: dl[j] = v; w.append(j)
                    elif dl[j] != v: s.bad29 = True
        s.dl = dl
        ab = lambda q, i: (q[0], q[1] + (dl[i] or 0)) if q else None
        s.sv = [ab(q, i) for i, q in enumerate(s.sv)]; s.rs = [ab(q, i) for i, q in enumerate(s.rs)]
    def const1(s, i):
        o = 0
        for x in reversed(s.n[max(0, i - 12):i]):
            if x[0] != 'S' or not x[1].startswith('R(1) = '): 
                if x[0] in ('L', 'C', 'D'): return None
                continue
            m = re.match(r'R\(1\) = R\(1\) \| 0x([0-9a-f]+)u;$', x[1])
            if m: o |= int(m[1], 16); continue
            m = re.match(r'R\(1\) = SX32\(W\(1\) \+ \(u32\)(-?\d+)\);$', x[1])
            if m: o += int(m[1]); continue
            m = re.match(r'R\(1\) = SX32\(0x([0-9a-f]+)u\);$', x[1]) or re.match(r'R\(1\) = R\(0\) \| 0x([0-9a-f]+)u;$', x[1])
            if m: v = int(m[1], 16) + o; return v - (1 << 32) if v >> 31 & 1 else v
            m = re.match(r'R\(1\) = SX32\(W\(0\) \+ \(u32\)(-?\d+)\);$', x[1])
            return int(m[1]) + o if m else None
        return None
    def check(s, r, MOD):
        z = 'pilha'
        if not s.bad29:
            for K in sorted({q[1] for q in s.sv if q and q[0] == r}):
                z = s.check_(r, MOD, K)
                if z is True: s.slot[r] = K; break
        s.why[r] = z; return z is True
    def check_(s, r, MOD, K):
        """r e salvo na entrada e devolvido em toda saida, sem uso do valor recebido?"""
        size = 8 if r < 32 else 4
        for i, x in enumerate(s.n):                       # ninguem mais mexe nesse lugar da pilha
            if x[0] in ('S', 'Q', 'I') and s.sv[i] != (r, K) and s.rs[i] != (r, K) and s.dl[i] is not None and 'W(29)' in x[1]:
                for m in SLOT.finditer(x[1]):
                    if x[1][max(0, m.start() - 5):m.start()] == 'SX32(': continue      # so o endereco: vetor local, noutro lugar
                    n = re.search(r'(?:ld|st)(\d+)\(c, $', x[1][:m.start()]); n = int(n[1]) // 8 if n else 16 if 'dq(c' in x[1][:m.start()] or 'stq(c' in x[1][:m.start()] else 8 if 'op_' in x[1] else 4
                    if s.sv[i] or s.rs[i]: n = min(n, 8)
                    q = int(m[1]) + s.dl[i]
                    if q < K + size and K < q + n: return 'pilha usada: ' + x[1]
        st = [None] * len(s.n); st[0] = (True, False); w = [0]; b = 1 << r
        while w:
            i = w.pop(); reg, slot = st[i]; k = s.n[i][0]; u, d, _ = s.ud[i]
            if s.sv[i] == (r, K): slot = reg
            elif s.rs[i] == (r, K): reg = slot
            else:
                # ler antes de escrever, num registrador que e salvo e devolvido: variavel sem valor inicial no original (caminho que nao acontece)
                if d & b: reg = False
            if k in ('C', 'D') and MOD(s.n[i]) & b: reg = False
            if (k in ('R', 'T', 'X') or k == 'B' and s.n[i][1] is None) and not reg: return 'sai sem devolver %d' % i
            for j in s.succ[i]:
                if j >= len(s.n): return 'fim'
                n = (reg, slot) if st[j] is None else (st[j][0] and reg, st[j][1] and slot)
                if n != st[j]: st[j] = n; w.append(j)
        return True
def analyse(FS, dyn):
    """FS: {chave: F}; dyn: chaves que podem ser chamadas por ponteiro."""
    ALL = (1 << 64) - 1; cal = {}
    def key(x): return x[1] if x[0] in ('C', 'T') else x[3] if x[0] == 'B' else None   # None: por ponteiro
    for f in FS.values():
        f.calls = [(i, key(x)) for i, x in enumerate(f.n) if i in f.live and (x[0] in ('C', 'D', 'T', 'X') or x[0] == 'B' and x[1] is None)]
        f.proper = CS if f.name in ABIDE else 0
        for q in f.sv:
            if q and (CS | 1 << 31) >> q[0] & 1: f.proper |= 1 << q[0]
    for f in FS.values(): f.cut = LIXO & ~own_reads(f) if not (f.skip or os.environ.get('LEGADO')) else 0
    while True:                                            # MOD com os salvos validos; volta se algum nao se confirmar
        for f in FS.values(): f.mod = 0 if f.name in THROW else f.own & ~f.proper & ~(M28 | M29 | 1)
        ch = True
        while ch:
            ch = False
            for f in FS.values():
                m = f.mod
                for _, k in f.calls if f.name not in THROW else (): m |= (U if k not in FS else FS[k].mod) & ~f.proper
                if m != f.mod: f.mod = m; ch = True
        def MOD(x): k = key(x); return FS[k].mod if k in FS else U
        bad = 0
        for f in FS.values():
            p = f.proper; r = 0
            while p >> r:
                if p >> r & 1 and not (f.name in ABIDE and CS >> r & 1) and not f.check(r, MOD): f.proper &= ~(1 << r); bad += 1
                r += 1
        if not bad: break
    for f in FS.values():
        wide = 0
        for i, x in enumerate(f.n):
            if x[0] in ('S', 'Q', 'I'):
                q = f.sv[i] or f.rs[i]
                for m in QR.finditer(x[1]):
                    if not (q and q[0] == int(m[1]) and f.proper >> q[0] & 1 and f.slot.get(q[0]) == q[1]): wide |= 1 << int(m[1])
        f.loc = 0 if f.skip or os.environ.get('LEGADO') else f.men & ~wide & ~(M28 | M29 | 1); f.priv = f.loc & f.proper; f.use = 0; f.weak = 0; f.ret = 0
    while True:
        while True:                                       # vida dos registradores, para tras, no programa todo
            ch = False; RU = 0xc | 3 << 32
            for f in FS.values():
                N = len(f.n); out = getattr(f, 'out', None)
                if out is None: f.lin = [0] * (N + 1); f.lw = [0] * (N + 1)
                lin = f.lin; lw = f.lw; hide = f.proper; end = f.ret & f.mod; cs = {}
                for i, k in f.calls: cs[i] = (FS[k].mod, FS[k].use, FS[k], FS[k].weak) if k in FS else (U, 0, None, UU)
                w = list(range(N)) if out is None else sorted(set(cs) | {i for i in range(N) if f.n[i][0] in ('R', 'T', 'X')}); f.out = 1; inq = set(w)
                while w:
                    i = w.pop(); inq.discard(i); k = f.n[i][0]; o = 0; ow = 0; z = 0
                    for j in f.succ[i]: o |= lin[j]; ow |= lw[j]
                    if k == 'R': v = end; z = WR & f.mod & ~end
                    elif k == 'Y': v = 0
                    elif k in ('T', 'X') or k == 'B' and f.n[i][1] is None:
                        md, us, g, z = cs[i]; v = us | end & ~md | (o if k == 'B' else 0); rr = f.ret & md; z |= ow | WR & f.mod & ~md & ~end
                        if g is None: RU |= rr
                        elif rr & ~g.ret: g.ret |= rr; ch = True
                    elif k in ('C', 'D'):
                        md, us, g, z = cs[i]; o &= ~(md & f.cut); z |= ow & ~(md & f.cut) & ~us; v = o & ~md | us; rr = o & md
                        if g is None: RU |= rr
                        elif rr & ~g.ret: g.ret |= rr; ch = True
                    else:
                        u, d, kk = f.ud[i]
                        if f.sv[i] and f.proper >> f.sv[i][0] & 1 and f.slot.get(f.sv[i][0]) == f.sv[i][1]: u &= ~(1 << f.sv[i][0])
                        va = f.va.get(i, 0); u &= ~va; v = o & ~kk | u; z = ow & ~kk | va
                    if v != lin[i] or z != lw[i]:
                        lin[i] = v; lw[i] = z
                        for p in f.pred[i]:
                            if p not in inq: inq.add(p); w.append(p)
                u = 0 if f.name in THROW else lin[0] & ~hide & ~(M28 | M29 | 1)
                if u != f.use: f.use = u; ch = True
                u = 0 if f.name in THROW else lw[0] & ~hide & ~(M28 | M29 | 1)
                if u != f.weak: f.weak = u; ch = True
            for k in dyn:
                if RU & ~FS[k].ret: FS[k].ret |= RU; ch = True
            if not ch: break
        dem = 0                                            # quem e chamado le um registrador que aqui era so local: volta a morar em Ctx
        for f in FS.values():
            for i, k in f.calls:
                b = f.priv & ((FS[k].use | FS[k].weak) if k in FS else UU)
                if b: f.priv &= ~b; f.loc &= ~b; dem += 1
        if not dem: break
    return U, UU
# Chamadas em registradores: o Xenon para uns 40 ciclos ao ler o que acabou de gravar, e a passagem por Ctx fazia isso em toda chamada.
# Cada funcao X vira X_r(c, pilha, o que ela le...), que devolve r2 (ou f0); X, de assinatura fixa, e a que vai na tabela de chamadas por ponteiro.
# Ctx continua recebendo o que ja recebia, menos os argumentos que vao direto (chg em emit: quem os recebe assim nao conta com Ctx).
DYN = [29, 4, 5, 6, 7, 8, 44, 45, 46]                 # r29, r4 a r8, f12 a f14
def params(f):
    if f.skip: return []
    q = (f.use | f.weak) & ~f.proper & f.loc; g = sorted((r for r in range(1, 32) if q >> r & 1), key=lambda r: (not f.use >> r & 1, r)); v = sorted((r for r in range(32, 64) if q >> r & 1), key=lambda r: (not f.use >> r & 1, r))
    return [29] * bool(f.men & M29) + sorted(g[:6]) + sorted(v[:8])
def kind(f):
    r = 0 if f.skip else f.ret & f.mod
    if r & 4 and not f.loc >> 2 & 1: r &= ~4           # r2 mora em Ctx (128 bits): le-lo aqui para devolver espera ~40 ciclos pela gravacao, e quase sempre ninguem usa; quem usar le de Ctx
    return 'u' if r & 4 else 'v' if r >> 32 & 1 else ''
def head(f, FS, dyn=False):
    ty = lambda r: ('u64 g%d' % r if r < 32 else 'V4 f%d' % (r - 32))
    if dyn: return 'u64 %s(Ctx *c, %s)' % (f.name, ', '.join(ty(r) for r in DYN))
    return '%s %s_r(%s)' % ({'u': 'u64', 'v': 'V4', '': 'void'}[kind(f)], f.name, ', '.join(['Ctx *c'] + [ty(r) for r in params(f)]))
Q_LD = re.compile(r'^c->r\[(\d+)\] = ld128\((.*)\);$'); Q_ST = re.compile(r'^st128\((.*), c->r\[(\d+)\]\);$')
Q_GET = re.compile(r'^c->r\[(\d+)\] = vget\(c, (\d+)\);$'); Q_SET = re.compile(r'^vset\(c, (\d+), c->r\[(\d+)\]\);$'); F_SET = re.compile(r'^(c->f\[\d+\]) = v_seti\(W\((\d+)\)\);$')
MMI = re.compile(r'^c->r\[(\d+)\] = op_(pcpyld|pcpyud|pextlw|pextuw|pextlb|pextub|pand|por|pxor|pnor|paddh|psubb|paddub|pminh|pmaxh|pcgth|padduw|psubw)\(c->r\[(\d+)\], c->r\[(\d+)\], \d+\);$')
GRAVA = re.compile(r'\bR\((\d+)\) = |c->r\[(\d+)\](?:\.\w+)? = '); GRAVA_V = re.compile(r'c->vf\[(\d+)\] = |vset\(c, (\d+),')
def vetor(t, de):
    """Texto de uma instrucao com os 128 bits so em registrador vetorial. de: {registrador: vf} dos QMFC2 ainda validos neste trecho reto; o MTC1 seguinte copia do vetor."""
    m = F_SET.match(t)
    if m and int(m[2]) in de: return '%s = v_bc(c->vf[%d], 0);' % (m[1], de[int(m[2])])
    n = Q_GET.match(t)
    for x in GRAVA.finditer(t): de.pop(int(x[1] or x[2]), None)
    v = {int(x[1] or x[2]) for x in GRAVA_V.finditer(t)}
    for r in [r for r in de if de[r] in v]: del de[r]
    if n: de[int(n[1])] = int(n[2]); return 'c->r[%s].v = v_pairs(c->vf[%s]);' % (n[1], n[2])
    if 'ps2_' in t or 'mmio' in t: de.clear()
    m = Q_LD.match(t)
    if m: return 'c->r[%s].v = ld128v(%s);' % (m[1], m[2])
    m = Q_ST.match(t)
    if m: return 'st128v(%s, c->r[%s].v);' % (m[1], m[2])
    m = MMI.match(t)
    if m:
        a, b = ('VQ0' if q == '0' else 'c->r[%s].v' % q for q in (m[3], m[4]))
        if m[3] == m[4] == '0' and m[2] not in ('pnor', 'pcgth'): return 'c->r[%s].v = VQ0;' % m[1]
        if m[2] not in ('padduw', 'psubw'): return 'c->r[%s].v = vq_%s(%s, %s);' % (m[1], m[2], a, b)
    m = Q_SET.match(t)
    if m and int(m[1]): return 'c->vf[%s] = v_pairs(c->r[%s].v);' % (m[1], m[2])
    return t
def emit(f, FS, U, UU):
    """Texto C da funcao."""
    hot = '__attribute__((hot)) ' if f.key[1] in HOT else ''; out = ['%s%s\n{' % (hot, head(f, FS))]; o = out.append; par = params(f); P = sum(1 << r for r in par); kd = kind(f)
    loc = f.loc; bits = lambda m: [r for r in range(1, 64) if m >> r & 1]; use29 = f.men & M29 and not f.skip
    nm = lambda r: 'g%d' % r if r < 32 else 'f%d' % (r - 32); cx = lambda r: 'c->r[%d].lo' % r if r < 32 else 'c->f[%d]' % (r - 32)
    def sub(t):
        if f.skip: return t
        d29 = t.startswith('R(29) = ')
        def g(m):
            r = int(m[2])
            if r == 0: return '(u64)0' if m[1] == 'R' else '0u'
            if r == 28 and FS.gp: return ('SX32(0x%xu)' if m[1] == 'R' else '0x%xu') % GP
            if r == 29 or loc >> r & 1: return 'g%d' % r if m[1] == 'R' else '(u32)g%d' % r
            return m[0]
        t = RD.sub(g, t); t = FR.sub(lambda m: 'f%s' % m[1] if loc >> 32 + int(m[1]) & 1 else m[0], t); t = t.replace('c->fcc', 'fcc_')
        return t + ' c->r[29].lo = g29;' if d29 else t
    if not f.skip:
        g = [r for r in bits(loc) if r < 32]; v = [r for r in bits(loc) if r > 31]; live = (f.use | f.weak) & ~f.proper; g = [r for r in g if not P >> r & 1]; v = [r for r in v if not P >> r & 1]
        if g: o('    u64 ' + ', '.join(['g%d = %s' % (r, cx(r) if live >> r & 1 else '0') for r in g]) + ';')
        if v: o('    V4 ' + ', '.join('%s = %s' % (nm(r), cx(r) if live >> r & 1 else 'VZERO') for r in v) + ';')
        o('    int fcc_ = 0; (void)fcc_;')
    if os.environ.get('TRACO'): o('    TRACE(c, 0x%xu);' % f.key[1])
    chg = f.own | P                                            # o que aqui nunca muda ja esta certo em Ctx
    for _, k in f.calls: chg |= FS[k].mod if k in FS else U
    def pre(k, i): us = ok[i] & ((FS[k].use | FS[k].weak) & ~sum(1 << r for r in params(FS[k])) if k in FS else UU); return ''.join('%s = %s; ' % (cx(r), nm(r)) for r in bits(loc & us & chg & ~f.priv))
    def post(k, i): md = (FS[k].mod if k in FS else U) & ~(back(k)[1]); return ''.join(' %s = %s;' % (nm(r), cx(r)) for r in bits(loc & md & ~f.cut & (f.lin[i + 1] | f.lw[i + 1] & WR) & ~f.priv))
    end = ''.join('%s = %s; ' % (cx(r), nm(r)) for r in bits(loc & f.own & (f.ret | WR) & f.mod))
    ok = [0] * (len(f.n) + 1); ok[0] = (1 << 64) - 1; w = [0]; cs = {i: FS[k].mod if k in FS else U for i, k in f.calls}
    while w:
        i = w.pop(); v = ok[i] | f.ud[i][1]
        if i in cs and f.n[i][0] in 'CD': v &= ~(cs[i] & f.cut)
        for j in f.succ[i]:
            if v & ~ok[j]: ok[j] |= v; w.append(j)
    val = lambda r: nm(r) if loc >> r & 1 or r == 29 and use29 else cx(r)
    def back(k):                                       # (tipo do que volta, registrador que entao nao precisa ser lido de Ctx)
        t = kind(FS[k]) if k in FS else 'u'; r = {'u': 2, 'v': 32, '': 0}[t]; return t, 1 << r if r and loc >> r & 1 else 0
    def raw(k, t=None): return '%s_r(%s)' % (FS[k].name, ', '.join(['c'] + [val(r) for r in params(FS[k])])) if k in FS else 'dispatch_r(c, %s, %s)' % (t, ', '.join(val(r) for r in DYN))
    def call(k, t=None, i=None):
        b = back(k)[1]; r = 2 if b == 4 else 32
        return (nm(r) + ' = ' if b and (i is None or (f.lin[i + 1] | f.lw[i + 1]) & b) else '') + raw(k, t) + ';'
    ZERO = {'u': 'return 0;', 'v': 'return VZERO;', '': 'return;'}[kd]; RV = {'u': 'return %s;' % val(2), 'v': 'return %s;' % val(32), '': 'return;'}[kd]
    def tail(k, t=None):                               # chamada final
        if not kd: return raw(k, t) + '; return;'
        return 'return %s;' % raw(k, t) if (kind(FS[k]) if k in FS else 'u') == kd else raw(k, t) + '; return %s;' % cx(2 if kd == 'u' else 32)
    de = {}; folga = 0
    for i, x in enumerate(f.n):
        k = x[0]
        if k not in 'SQB' : de.clear()   # outro caminho ou outra funcao pode ter mexido
        if k == 'S' or k == 'Q':
            q = f.sv[i] or f.rs[i]
            if q and f.priv >> q[0] & 1 and f.slot.get(q[0]) == q[1]: continue
            if x[1]: o('    ' + sub(vetor(x[1], de) if k == 'S' and not f.skip else x[1]))
        elif k == 'L':
            o('L%08x: __attribute__((unused));' % x[1])
            if len(f.n) > 2500 and i - folga > 300: o('    FOLGA'); folga = i      # funcao enorme: ver ps2rt.h
        elif k == 'I': o('    if (%s) {' % sub(x[1]))
        elif k == 'E': o('    }')
        elif k == 'G': o('    goto L%08x;' % x[1])
        elif k == 'K': o('    case 0x%08xu: goto L%08x;' % (x[1], x[1]))
        elif k == 'R': o('    %s%s' % (end, RV))
        elif k == 'Y': o(x[1].replace('return;', ZERO))
        elif k == 'C': ra = '' if x[2] is None else 'c->r[31].lo = 0x%xu; ' % x[2]; o('    %s%s%s%s' % (pre(x[1], i), ra, call(x[1], None, i), post(x[1], i)))
        elif k == 'D': o('    %s%s%s' % (pre(None, i), call(None, x[1], i), post(None, i)))
        elif k == 'T': o('    %s%s%s' % (end, pre(x[1], i), tail(x[1])))
        elif k == 'X': o('    %s%s%s%s%s' % (x[2], end, pre(None, i), tail(None, x[1]), x[3]))
        elif k == 'B': o('    if (t_) %s' % ('goto L%08x;' % x[1] if x[1] is not None else '{ %s%s%s }' % (end, pre(x[3], i), tail(x[3]) if x[3] in FS else tail(None, x[4]))))
    o('}'); o('%s%s\n{' % (hot, head(f, FS, True))); q = '%s_r(%s)' % (f.name, ', '.join(['c'] + [nm(r) if r in DYN else cx(r) for r in par]))
    o('    return %s;' % q if kd == 'u' else '    %s; return c->r[2].lo;' % q); o('}\n'); return '\n'.join(out)
class Prog(dict): gp = False
def one_gp(FS):
    """gp vale sempre GP? (so o inicio do programa o escreve)"""
    w = [(f.name, x[1]) for f in FS.values() for x in f.n if x[0] == 'S' and x[1].startswith('R(28) = ')]; print('gp escrito em', w[:4], len(w)); return len({q[0] for q in w}) <= 1
def report(FS, dyn, U, UU):
    b = lambda m: ' '.join('%s%d' % ('rf'[r > 31], r & 31) for r in range(64) if m >> r & 1); n = len(FS)
    junk = lambda f: any(x[0] == 'S' and ('ps2_trap' in x[1] or x[1].startswith(('R(28) = ', 'R(26) = ', 'R(27) = '))) for x in f.n)
    called = set()
    for f in FS.values():
        if not junk(f): called.update(k for _, k in f.calls)
    real = [f for k, f in FS.items() if not junk(f) and (k in called or k in dyn)]; print('de verdade:', len(real))
    q = [(f.name, b(f.use & ~UU)) for f in real if f.key in dyn and f.use & ~UU]; print('por ponteiro, leem fora da regra:', len(q), q[:14])
    print(n, 'funcoes,', len(dyn), 'por ponteiro; por ponteiro leem:', b(UU), '| mudam:', b(U)); print('registradores locais', sum(bin(f.loc).count('1') for f in FS.values()), 'so daqui', sum(bin(f.priv).count('1') for f in FS.values()), '; sem analise', sum(f.skip for f in FS.values()))
    q = [(f.name, b(f.mod & CS)) for f in real if f.mod & CS]; print('mudam registrador que deviam preservar:', len(q), q[:14]); q = [(f.name, b(f.use & CS)) for f in real if f.use & CS]; print('leem registrador que nao e argumento:', len(q), q[:14])
def roots(FS, dyn):
    """Funcoes que fogem da convencao por conta propria (nao por quem chamam)."""
    CS = 0x40ff0000 | 0xfff << 52; b = lambda m: ' '.join('%s%d' % ('rf'[r > 31], r & 31) for r in range(64) if m >> r & 1); out = []
    for f in FS.values():
        if any(x[0] == 'S' and ('ps2_trap' in x[1] or x[1].startswith(('R(28) = ', 'R(26) = '))) for x in f.n): continue
        o = 0
        for u, d, _ in f.ud: o |= d
        o &= CS & ~f.proper
        if o: out.append((f.name, b(o), 'dyn' if f.key in dyn else '', {('rf'[r > 31] + str(r & 31)): v for r, v in f.why.items() if v is not True}))
    return out
