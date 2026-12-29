"""Refaz lacos simples da VU1 (um bloco so, contado) para trabalhar quatro voltas por vez: no Xenon cada conta vetorial leva 12 ciclos, e em fila quase tudo e espera.
Trabalha sobre o texto de vu.py. Cada valor vetorial vira um no; o que uma volta passa a seguinte vem de um vetor (indice j) em vez de registrador.
Ordem gerada: todas as leituras e contas, em grupos; depois as gravacoes, na ordem original; depois os inteiros e flags, em fila. Qualquer coisa fora do previsto: o laco fica como estava.
Conferir sempre com PS2_VUCMP=1."""
import re, os
NMAX = 40
U, K, W = (int(x) for x in os.environ.get('LACOS', '4,9999,14').split(','))   # voltas por vez; ciclos por etapa; contas por laco ao juntar partes soltas
class Nao(Exception): pass
VEC = r'(?:f\d+|acc|ur|lr|qv|nq|m\d|mv)'; CONST = {'vf0', 'one', 'zero', 'iv', 'big', 'neg'}
def fecha(s, i):
    """Indice depois do parentese que fecha o aberto em s[i]."""
    n = 0
    while True:
        n += (s[i] == '(') - (s[i] == ')'); i += 1
        if not n: return i
def partes(s):
    out = []; n = 0; a = 0
    for i, c in enumerate(s):
        n += (c == '(') - (c == ')')
        if c == ',' and not n: out.append(s[a:i].strip()); a = i + 1
    return out + [s[a:].strip()]
def comandos(corpo):
    r = []
    for l in corpo.strip('\n').split('\n'):
        l = l.strip()
        while l:
            if l[0] == '{': k = l.index('}') + 1; r.append(l[:k]); l = l[k:].strip(); continue
            k = l.index(';'); r.append(l[:k].strip()); l = l[k + 1:].strip()
    return [x for x in r if x]
class Laco:
    def __init__(s, corpo):
        s.no = []; s.lin = {}; s.env = {}; s.grav = []; s.esc = []; s.esc_i = set(); s.cond = None; s.ordem = 0
        cmds = comandos(corpo); s.passos(cmds)
        for c in cmds: s.ordem += 1; s.cmd(c)
        if s.cond is None: raise Nao('sem condicao')
    # inteiros: quem so anda de passo fixo (iN = iN + k) e linear em j; o resto vai para a fila escalar
    def passos(s, cmds):
        d = {}; ruim = set()
        for c in cmds:
            for v, x in re.findall(r'(?:^|; )(i\d+) = \((.*)\) & 0xffff$', c):
                m = re.match(r'(i\d+) \+ (\d+)u?$', x)
                if m and m[1] == v: d[v] = d.get(v, 0) + int(m[2])
                else: ruim.add(v)
        s.passo = {v: ((p + 0x8000) & 0xffff) - 0x8000 for v, p in d.items() if v not in ruim}; s.esc_i = ruim; s.off = {v: 0 for v in s.passo}
    def ender(s, x):
        m = re.match(r'^(i\d+)(?: \+ (\d+)u?)?$', x)
        if not m or m[1] in s.esc_i: raise Nao('endereco ' + x)
        return m[1], (((s.off.get(m[1], 0) + int(m[2] or 0)) + 0x8000) & 0xffff) - 0x8000
    def ref(s, v):
        if v in s.env: return ('n', s.env[v])
        if v in CONST: return ('c', v)
        return ('p', v)                                # valor da volta anterior (ou de antes do laco)
    def novo(s, txt, deps, tipo='op'):
        s.no.append(dict(t=txt, d=deps, tipo=tipo, o=s.ordem)); return len(s.no) - 1
    def expr(s, e):
        """Texto com {k} no lugar de cada operando, e a lista deles."""
        out = ''; deps = []; i = 0
        def arg(r):
            if r not in deps: deps.append(r)
            return '{%d}' % deps.index(r)
        while i < len(e):
            if e.startswith('v_loadle(VMEM(', i):
                k = fecha(e, i + 8); a = e[i + 14:fecha(e, i + 13) - 1]; b = s.ender(a); key = ('ld',) + b
                n = s.lin.get(key)
                if n is not None and any(g[1] == b for g in s.grav + [x[:1] + x[2:] for x in s.esc if x[1] == 'wr']): raise Nao('rele o que gravou')
                if n is None: n = s.novo('LD', [], 'ld'); s.no[n]['a'] = b; s.lin[key] = n
                out += arg(('n', n)); i = k; continue
            m = re.match(r'[A-Za-z_]\w*', e[i:])
            if m:
                w = m[0]
                if w == 'vu_clip':
                    k = fecha(e, i + 7); x, y = partes(e[i + 8:k - 1]); tx, dx = s.expr('v_clip(%s, %s)' % (x, y)); n = s.novo(tx, dx); out += arg(('n', n)); i = k; continue
                if re.match('^' + VEC + '$', w) or w in CONST: out += arg(s.ref(w)) if w not in ('big', 'neg') else w
                elif re.match(r'^i\d+$|^VMEM|^rd32|^cv$|^c\d$', w): raise Nao('vetor com ' + w)
                else: out += w
                i += len(w); continue
            m = re.match(r'(?:0x)?[0-9a-fA-F.]+f?', e[i:]) if e[i].isdigit() else None
            if m: out += m[0]; i += len(m[0]); continue
            out += e[i]; i += 1
        return out, deps
    def vet(s, e):
        t, d = s.expr(e)
        if t == '{0}': return d[0]
        return ('n', s.novo(t, d))
    def poe(s, v, r):
        s.no.append(dict(t='{0}', d=[r], tipo='op', o=s.ordem)) if r[0] != 'n' else None
        s.env[v] = r[1] if r[0] == 'n' else len(s.no) - 1
    def inteiro(s, e):
        """Expressao inteira para a fila: enderecos e passos viram funcao de j; faixas de vetor viram leitura do vetor guardado."""
        def lane(m):
            r = s.ref(m[1])
            if r[0] != 'n': raise Nao('faixa de ' + m[1])
            s.no[r[1]]['guarda'] = 1; return 'LANE(%d, %s)' % (r[1], m[2])
        e = re.sub(r'v_lanei\((f\d+), (\d)\)', lane, e)
        def sinal(m):
            r = s.ref(m[1])
            if r[0] != 'n':                             # valor da volta anterior: copia
                s.no.append(dict(t='{0}', d=[r], tipo='op', o=s.ordem)); r = ('n', len(s.no) - 1)
            s.no[r[1]]['guarda'] = 1; return 'VET(%d)' % r[1]
        e = re.sub(r'(?<=vu_macbits\()(\w+)', sinal, e)
        if re.search(r'\bv_|\bf\d|rd32|VMEM', e): raise Nao('inteiro ' + e)
        return re.sub(r'\bi(\d+)\b', lambda m: ('LIN(%s, %d)' % (m[0], s.off[m[0]]) if m[0] in s.passo else m[0]), e)
    def cmd(s, c):
        if c == 'QNOW()': s.poe('qv', s.ref('nq')); return
        m = re.match(r'^\{ u8 \*q_ = VMEM\((.*?)\); v_storele\(q_, v_sel\(v_loadle\(q_\), (.*), M\((\d+)\)\)\); \}$', c)
        if m: r = s.vet(m[2]); s.grav.append((s.ordem, s.ender(m[1]), int(m[3]), r)); return
        m = re.match(r'^v_storele\(VMEM\(([^()]*)\), (.*)\)$', c)
        if m: r = s.vet(m[2]); s.grav.append((s.ordem, s.ender(m[1]), 15, r)); return
        m = re.match(r'^wr32\(VMEM\(([^()]*)\) \+ (\d+), (i\d+|0u)\)$', c)
        if m: s.esc.append((s.ordem, 'wr', s.ender(m[1]), int(m[2]), s.inteiro(m[3]))); return
        m = re.match(r'^(c\d) = \((\w+) << 6 \| (vu_clip\(.*\))\) & 0xffffff$', c)
        if m:
            t, d = s.expr(m[3]); n = d[0][1]; s.no[n]['guarda'] = 1; s.esc.append((s.ordem, 'st', '%s = (%s << 6 | LANE(%d, 0)) & 0xffffff;' % (m[1], m[2], n))); return
        if re.match(r'^(cv|c\d) = c\d$', c): s.esc.append((s.ordem, 'st', c + ';')); return
        m = re.match(r'^(i\d+) = \((.*)\) & 0xffff$', c)
        if m:
            if m[1] in s.passo: s.off[m[1]] += int(re.match(r'i\d+ \+ (\d+)u?$', m[2])[1])
            else: s.esc.append((s.ordem, 'st', '%s = (%s) & 0xffff;' % (m[1], s.inteiro(m[2]))))
            return
        m = re.match(r'^t = \(s16\)(\w+) != \(s16\)(\w+)$', c)
        if m:
            if s.cond: raise Nao('duas condicoes')
            a, b = m[1], m[2]
            if a in s.passo and b not in s.passo: a, b = b, a
            if b not in s.passo or a in s.passo or a in s.esc_i: raise Nao('condicao ' + c)
            s.cond = (a, b, s.off[b]); return             # sai quando b + deslocamento = a
        m = re.match(r'^t = \(s16\)(i\d+) > 0$', c)
        if m:
            if s.cond or s.passo.get(m[1]) != -1: raise Nao('condicao ' + c)
            s.cond = (None, m[1], s.off[m[1]]); return
        m = re.match(r'^(' + VEC + r') = (.*)$', c)
        if m: s.poe(m[1], s.vet(m[2])); return
        raise Nao(c)

FAIXA = {'V1_OUT', 'V1_IN', 'V1_MADD', 'V1_MSUB', 'V1_MADDX', 'V1_MSUBX', 'CL', 'v_add', 'v_sub', 'v_mul', 'v_max', 'v_min', 'v_bmax', 'v_bmin', 'v_cl', 'v_ftoi', 'v_itof'}
def por_faixa(s):
    """Refaz os nos sabendo quais faixas (bit 0 = x) cada uso precisa: some com v_sel inutil e com ciclo falso (faixa que so passa adiante)."""
    N = s.no; V = []; memo = {}; carga = {}; adia = []; fim0 = {v: n for v, n in s.env.items() if v not in ('ur', 'lr')}
    def uso(r, L):
        if r[0] == 'c': return r
        if r[0] == 'p':
            v = r[1]
            if v not in fim0: return ('i', v)
            k = '%s@%d' % (v, L)
            if k not in carga: carga[k] = None; adia.append((k, v, L))
            return ('p', k)
        q = N[r[1]]; k = (r[1], 15 if q['tipo'] == 'ld' else L)
        if k in memo:
            if memo[k] is None: raise Nao('no em ciclo')
            return memo[k]
        if q['tipo'] == 'ld': V.append(dict(q, guarda=0)); memo[k] = ('n', len(V) - 1); return memo[k]
        memo[k] = None; deps = []
        def ex(e, L):
            m = re.match(r'^\{(\d+)\}$', e)
            if m:
                x = uso(q['d'][int(m[1])], L)
                if x not in deps: deps.append(x)
                return '{%d}' % deps.index(x)
            m = re.match(r'^(\w+)\((.*)\)$', e)
            if not m: return e
            f, a = m[1], partes(m[2])
            if f == 'M' or f == 'v_set1': return e
            if f == 'v_sel' and re.match(r'^M\(\d+\)$', a[2]):
                w = int(a[2][2:-1])
                if not L & ~w: return ex(a[1], L)
                if not L & w: return ex(a[0], L)
                return 'v_sel(%s, %s, %s)' % (ex(a[0], L & ~w), ex(a[1], L & w), a[2])
            if f == 'v_bc': return 'v_bc(%s, %s)' % (ex(a[0], 1 << int(a[1])), a[1])
            return '%s(%s)' % (f, ', '.join(ex(x, L if f in FAIXA else 15) for x in a))
        t = ex(q['t'], L)
        u = sorted({int(x) for x in re.findall(r'\{(\d+)\}', t)}); t = re.sub(r'\{(\d+)\}', lambda m: '{%d}' % u.index(int(m[1])), t); deps = [deps[i] for i in u]
        if t == '{0}': memo[k] = deps[0]
        else: V.append(dict(t=t, d=deps, tipo='op', o=q['o'])); memo[k] = ('n', len(V) - 1)
        return memo[k]
    grav = [(o, a, m, uso(r, m)) for o, a, m, r in s.grav]
    def faixa(m):
        r = uso(('n', int(m[1])), 1 << int(m[2]))
        if r[0] != 'n': V.append(dict(t='{0}', d=[r], tipo='op', o=0)); r = ('n', len(V) - 1)
        V[r[1]]['guarda'] = 1; return 'LANE(%d, %s)' % (r[1], m[2])
    def vetor(m):
        r = uso(('n', int(m[1])), 15)
        if r[0] != 'n': V.append(dict(t='{0}', d=[r], tipo='op', o=0)); r = ('n', len(V) - 1)
        V[r[1]]['guarda'] = 1; return 'VET(%d)' % r[1]
    esc = [x[:-1] + (re.sub(r'VET\((\d+)\)', vetor, re.sub(r'LANE\((\d+), (\d)\)', faixa, x[-1])),) for x in s.esc]
    saida = {v: uso(('n', n), 15) for v, n in fim0.items()}
    while adia: k, v, L = adia.pop(); carga[k] = uso(('n', fim0[v]), L)
    # quem so passa adiante o proprio valor vale o inicial
    def segue(r, visto=()):
        if r[0] != 'p' or r[1] in visto: return r
        x = carga[r[1]]
        if x == r: return ('i', r[1].split('@')[0])
        y = segue(x, visto + (r[1],)); v = r[1].split('@')[0]
        return y if y == ('i', v) else r
    for q in V: q['d'] = [segue(d) for d in q['d']]
    grav = [(o, a, m, segue(r)) for o, a, m, r in grav]; saida = {v: segue(r) for v, r in saida.items()}
    usado = {d[1] for q in V for d in q['d'] if d[0] == 'p'} | {r[1] for *_, r in grav if r[0] == 'p'} | {r[1] for r in saida.values() if r[0] == 'p'}
    fila = list(usado)
    while fila:
        r = segue(carga[fila.pop()])
        if r[0] == 'p' and r[1] not in usado: usado.add(r[1]); fila.append(r[1])
    fim = {}
    for k in sorted(usado):                            # cada valor que passa de volta tem o seu vetor (o valor inicial e so dele)
        r = segue(carga[k])
        if r[0] == 'n' and r[1] not in fim.values(): fim[k] = r[1]
        else: V.append(dict(t='{0}', d=[r], tipo='op', o=0)); fim[k] = len(V) - 1
    s.no, s.grav, s.esc = V, grav, esc
    return fim, saida

def gera(corpo, rot, num):
    """(texto da versao de quatro em quatro, resumo). Nao: se nao der."""
    s = Laco(corpo); fim, saida = por_faixa(s); N = s.no; init = lambda v: 'I_' + v.split('@')[0]
    # so o que e usado
    uso = set(); st = [r[1] for *_, r in s.grav if r[0] == 'n'] + [i for i, q in enumerate(N) if q.get('guarda')] + [fim[r[1]] if r[0] == 'p' else r[1] for r in saida.values() if r[0] in 'np']
    while st:
        n = st.pop()
        if n in uso: continue
        uso.add(n)
        for d in N[n]['d']:
            if d[0] == 'n': st.append(d[1])
            elif d[0] == 'p' and d[1] in fim: st.append(fim[d[1]])
    def dep(d):                                        # (no, 1 se da volta anterior)
        return (d[1], 0) if d[0] == 'n' else (fim[d[1]], 1) if d[0] == 'p' and d[1] in fim else None
    st = [fim[r[1]] for *_, r in s.grav if r[0] == 'p' and r[1] in fim]
    while st:
        n = st.pop()
        if n in uso: continue
        uso.add(n); st += [dep(d)[0] for d in N[n]['d'] if dep(d)]
    # nos que dependem de si mesmos na volta anterior (acumuladores): grupo proprio, uma volta por vez
    num = {}; low = {}; pil = []; fila = {}
    def forte(n):
        num[n] = low[n] = len(num); pil.append(n)
        for d in N[n]['d']:
            q = dep(d)
            if not q: continue
            if q[0] not in num: forte(q[0]); low[n] = min(low[n], low[q[0]])
            elif q[0] in pil: low[n] = min(low[n], num[q[0]])
        if low[n] == num[n]:
            c = pil[pil.index(n):]; del pil[pil.index(n):]
            if len(c) > 1 or any(dep(d) and dep(d)[0] == n for d in N[n]['d']):
                for x in c: fila[x] = n
    for n in sorted(uso):
        if n not in num: forte(n)
    if len(fila) > 6: raise Nao('recorrencia de %d nos' % len(fila))
    membros = {}
    for x, c in fila.items(): membros.setdefault(c, []).append(x)
    niv = {}
    def nivel(n):
        if n in niv: return niv[n]
        c = fila.get(n); l = membros[c] if n in fila else [n]; r = 0
        for x in l:
            for d in N[x]['d']:
                q = dep(d)
                if not q or n in fila and fila.get(q[0]) == c: continue
                r = max(r, nivel(q[0]) + (1 if q[1] or n in fila or q[0] in fila else 0))
        for x in l: niv[x] = r
        return r
    for n in uso: nivel(n)
    # etapas curtas dentro de cada nivel: com mais voltas por vez, uma cobre a espera da outra. Leituras nao contam: cada etapa le de novo o que usa
    ld = {n for n in uso if N[n]['tipo'] == 'ld'}
    def custo(t): return 12 * len(re.findall(r'v_(?:add|sub|mul|max|min|ftoi|itof|clip)\(|vu_div\(', t)) + 12 * len(re.findall(r'V1_M\w+\(', t)) + 24 * len(re.findall(r'\bCL\(|V1_M\w+X\(', t)) + 4 * len(re.findall(r'v_(?:cl|sel|bc|yzx|zxy|rot1)\(|V1_IN\(', t)) + 30 * t.count('vu_div(')
    fundo = {}
    def desce(n):
        if n in fundo: return fundo[n]
        r = max([desce(d[1]) for d in N[n]['d'] if d[0] == 'n' and niv[d[1]] == niv[n] and d[1] not in ld and n not in fila] or [0])
        c = custo(N[n]['t']) if n not in ld else 0
        if r % K + c > K and r % K: r += K - r % K      # nao cabe no resto da etapa
        fundo[n] = r + c; return fundo[n]
    for n in uso: desce(n)
    etapa = {n: 0 if n in ld else max(0, fundo[n] - 1) // K for n in uso}
    pai = {n: n for n in uso}
    def raiz(n):
        while pai[n] != n: n = pai[n]
        return n
    for n in uso:
        for d in N[n]['d']:
            if d[0] == 'n' and d[1] not in ld and (niv[d[1]], etapa[d[1]]) == (niv[n], etapa[n]): pai[raiz(n)] = raiz(d[1])
    comp = {}
    for n in sorted(uso - ld): comp.setdefault((niv[n], etapa[n], raiz(n)), []).append(n)
    # partes soltas da mesma etapa vao juntas ate W contas
    grupos = {}; aberto = {}; tam = {}
    for g in sorted(comp, key=lambda g: (g[0], g[1], min(comp[g]))):
        c = sum(1 for n in comp[g] if custo(N[n]['t']) > 11); a = aberto.get(g[:2])
        if g[2] in fila or a is None or tam[a] + c > W: grupos[g] = list(comp[g]); tam[g] = c; aberto[g[:2]] = g if g[2] not in fila else a
        else: grupos[a] += comp[g]; tam[a] += c
    gde = {n: g for g, l in grupos.items() for n in l}
    vetor = {n for n in uso if N[n].get('guarda')} | set(fim.values()) & uso | {r[1] for r in saida.values() if r[0] == 'n'} | {r[1] for *_, r in s.grav if r[0] == 'n'}
    for n in uso:
        for d in N[n]['d']:
            if d[0] == 'n' and d[1] not in ld and gde[d[1]] != gde.get(n): vetor.add(d[1])
    prev = {fim[d[1]]: d[1] for n in uso for d in N[n]['d'] if d[0] == 'p' and d[1] in fim}
    for *_, r in s.grav:
        if r[0] == 'p' and r[1] in fim: prev[fim[r[1]]] = r[1]
    if vetor & ld: g = (-1, 0, min(vetor & ld)); grupos[g] = sorted(vetor & ld); gde.update({n: g for n in vetor & ld})
    # memoria: gravacao de uma volta que cairia em leitura de volta seguinte limita o numero de voltas
    lim = NMAX; faixa = {}
    def alarga(b, o, w):
        x = faixa.setdefault(b, {'l': [], 'g': []}); x[w].append(o)
    leit = [(N[n]['a'], N[n]['o']) for n in uso if N[n]['tipo'] == 'ld']; grav = [(a, o) for o, a, m, r in s.grav] + [(x[2], x[0]) for x in s.esc if x[1] == 'wr']
    for (b, o), _ in leit: alarga(b, o, 'l')
    for (b, o), _ in grav: alarga(b, o, 'g')
    for (bl, ol), pl in leit:
        for (bg, og), pg in grav:
            if bl != bg: continue
            p = s.passo.get(bl, 0)
            if not p:
                if ol == og: raise Nao('le o que grava, parado')
                continue
            if (og - ol) % p: continue
            k = (og - ol) // p                         # a volta j + k le o que a volta j gravou
            if k > 0: lim = min(lim, k)
            elif k == 0 and pg < pl: raise Nao('le o que acabou de gravar')
    for x in s.esc:
        if x[1] != 'wr': continue
        for o, (b, og), m, r in s.grav:
            if b != x[2][0]: continue
            p = s.passo.get(b, 0)
            if not m >> (x[3] // 4) & 1: continue
            if not p or (x[2][1] - og) % p == 0 and ((x[2][1] - og) // p > 0 or x[2][1] == og and o > x[0]): raise Nao('ordem das gravacoes')
    # duas gravacoes vetoriais ficam na ordem original (um laco so)
    if lim < 4: raise Nao('dependencia curta (%d)' % lim)
    L = []; P = L.append; cond = s.cond; pb = s.passo[cond[1]]
    P('    {   /* %d nos em %d grupos */' % (len(uso), len(grupos)))
    if cond[0] is None: P('        const u32 n = (u32)((s32)(s16)(%s + %du) + 1);' % (cond[1], cond[2] & 0xffff))
    elif pb == 1: P('        const u32 n = (%s - (%s + %du)) + 1 & 0xffff;' % (cond[0], cond[1], cond[2] & 0xffff))
    elif pb == -1: P('        const u32 n = (%s + %du - %s) + 1 & 0xffff;' % (cond[1], cond[2] & 0xffff, cond[0]))
    else: raise Nao('passo %d na condicao' % pb)
    P('        int ok = VU_BLOCOS && n >= 3 && n <= %d;' % lim); fx = []
    for b, x in faixa.items():
        p = s.passo.get(b, 0); t = x['l'] + x['g']
        if p < 0: raise Nao('passo negativo na memoria')
        P('        ok &= (int)%s + %d >= 0 && (int)%s + %d + %d * (int)(n + %d) <= 0x400;' % (b, min(t), b, max(t), p, U - 1) if p else '        ok &= (int)%s + %d >= 0 && (int)%s + %d < 0x400;' % (b, min(t), b, max(t)))
        fx.append((b, p, x))
    for i, (b, p, x) in enumerate(fx):
        for c, q, y in fx[i + 1:]:
            if not (x['g'] or y['g']): continue
            P('        ok &= (int)%s + %d + %d * (int)n < (int)%s + %d || (int)%s + %d + %d * (int)n < (int)%s + %d;' % (b, max(x['l'] + x['g']), p, c, min(y['l'] + y['g']), c, max(y['l'] + y['g']), q, b, min(x['l'] + x['g'])))
    P('        if (ok) {'); P('            u32 j;')
    ini = sorted({d[1] for n in uso for d in N[n]['d'] if d[0] in 'pi'} | {r[1] for *_, r in s.grav if r[0] in 'pi'} | set(prev.values()))
    for v in sorted({v.split('@')[0] for v in ini}): P('            const V4 %s = %s;' % (init(v), v))
    for n in sorted(vetor): P('            V4 A%d[%d];%s' % (n, NMAX + U + 1, ' A%d[0] = %s;' % (n, init(prev[n])) if n in prev else ''))
    def nome(d, g, k):
        if d[0] == 'c': return d[1]
        if d[0] == 'i' or d[0] == 'p' and d[1] not in fim: return init(d[1])
        if d[0] == 'p': return 'A%d[j + %d]' % (fim[d[1]], k)
        return 't%d_%d' % (d[1], k) if d[1] in ld or gde[d[1]] == g else 'A%d[j + %d]' % (d[1], k + 1)
    for g in sorted(grupos, key=lambda g: (g[0], g[1], min(grupos[g]))):
        l = []; feito = set(grupos[g]) | ld
        def topo(n):                                   # copias de cadeia tem indice alto: ordena por dependencia
            if n in l: return
            for d in N[n]['d']:
                if d[0] == 'n' and d[1] in feito: topo(d[1])
            l.append(n)
        for n in grupos[g]: topo(n)
        serie = l[0] in fila; P('            for (j = 0; j < n; j += %d) {' % (1 if serie else U))
        for n in l:
            q = N[n]
            for k in range(1 if serie else U):
                if q['tipo'] == 'ld': b, o = q['a']; e = 'v_loadle(d + ((size_t)((int)%s + %d + %d * (int)(j + %d)) << 4))' % (b, o, s.passo.get(b, 0), k)
                else: e = re.sub(r'\{(\d+)\}', lambda m: nome(q['d'][int(m[1])], g, k), q['t'])
                P('                const V4 t%d_%d = %s;' % (n, k, e))
            if n in vetor and gde[n] == g: P('                ' + ' '.join('A%d[j + %d] = t%d_%d;' % (n, k + 1, n, k) for k in range(1 if serie else U)))
        P('            }')
    if s.grav:
        P('            for (j = 0; j < n; j++) {')
        for o, (b, of), m, r in s.grav:
            e = {'c': lambda: r[1], 'n': lambda: 'A%d[j + 1]' % r[1], 'i': lambda: init(r[1]), 'p': lambda: 'A%d[j]' % fim[r[1]]}[r[0]]()
            a = 'd + ((size_t)((int)%s + %d + %d * (int)j) << 4)' % (b, of, s.passo.get(b, 0))
            P('                v_storele(%s, %s);' % (a, e) if m == 15 else '                { u8 *const q_ = %s; v_storele(q_, v_sel(v_loadle(q_), %s, M(%d))); }' % (a, e, m))
        P('            }')
    if s.esc:
        P('            for (j = 0; j < n; j++) {')
        def fixa(e):
            e = re.sub(r'LANE\((\d+), (\d)\)', r'(((const u32 *)&A\1[j + 1])[\2])', e)
            e = re.sub(r'VET\((\d+)\)', r'A\1[j + 1]', e)
            return re.sub(r'LIN\((i\d+), (\d+)\)', lambda m: '((%s + %su + %du * j) & 0xffff)' % (m[1], m[2], s.passo[m[1]] & 0xffff), e)
        for x in s.esc:
            if x[1] == 'st': P('                ' + fixa(x[2]))
            else: P('                wr32(d + ((size_t)((int)%s + %d + %d * (int)j) << 4) + %d, %s);' % (x[2][0], x[2][1], s.passo.get(x[2][0], 0), x[3], fixa(x[4])))
        P('            }')
    for v, r in sorted(saida.items()):
        if r != ('i', v): P('            const V4 S_%s = %s;' % (v, {'c': lambda: r[1], 'i': lambda: r[1], 'n': lambda: 'A%d[n]' % r[1], 'p': lambda: 'A%d[n - 1]' % fim[r[1]]}[r[0]]()))
    for v, r in sorted(saida.items()):
        if r != ('i', v): P('            %s = S_%s;' % (v, v))
    for v, p in sorted(s.passo.items()): P('            %s = (%s + %du * n) & 0xffff;' % (v, v, p & 0xffff))
    if os.environ.get('LACOS_MARCA'):
        L[:] = [re.sub(r'(for \(j = 0; j < n; j(?:\+\+| \+= (\d+))\) \{)', lambda m: m[1] + ' __asm__ volatile("#PASSO %s");' % (m[2] or 1), x) for x in L]; L.insert(next(i for i, x in enumerate(L) if x.strip() == 'u32 j;') + 1, '            __asm__ volatile("#INI %s %d");' % (rot, U)); P('            __asm__ volatile("#FIM");')
    P('            goto %s;' % rot); P('        }'); P('    }')
    return '\n'.join(L) + '\n', 'ate %d voltas' % lim

def aplicar(txt, nome, relato=None):
    n = 0; pos = 0; out = []
    for m in list(re.finditer(r'^(L\d+): ;\n((?:(?!L\d+: ;|.*\bgoto |.*\bswitch |.*vu_kick).*\n)+)    if \(t\) goto \1;\n', txt, re.M)):
        try:
            rot = 'Q%s' % m[1]; q, r = gera(m[2], rot, n); n += 1
            out.append(txt[pos:m.start()] + '%s: ;\n%s%s    if (t) goto %s;\n%s: ;\n' % (m[1], q, m[2], m[1], rot)); pos = m.end()
            if relato is not None: relato.append((nome, m[1], 'ok ' + r))
        except (Nao, ValueError, AttributeError) as x:
            if relato is not None: relato.append((nome, m[1], 'nao: ' + str(x)[:70]))
    return ''.join(out) + txt[pos:], n
