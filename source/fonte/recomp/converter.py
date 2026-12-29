"""Gera C a partir do executavel do jogo. Uso: converter.py jogo.iso pasta_saida"""
import re, sys, os, collections
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import ps2, regs
unimpl = collections.Counter()

# Registradores que com certeza nao guardam infinito/NaN neste ponto (resultado de conta ja saturada): dispensam saturar de novo. Vale ate o proximo rotulo ou chamada.
CLEAN_F, CLEAN_V = set(), set()
def forget(): CLEAN_F.clear(); CLEAN_V.clear()
def s16(x): return ((x & 0xffff) ^ 0x8000) - 0x8000

def emit(a, x, n):
    """C de uma instrucao sem desvio."""
    rs, rt, rd, sa, imm = x >> 21 & 31, x >> 16 & 31, x >> 11 & 31, x >> 6 & 31, x & 0xffff
    S, T = 'R(%d)' % rs, 'R(%d)' % rt
    ws, wt = 'W(%d)' % rs, 'W(%d)' % rt
    ea = '%s + (u32)%d' % (ws, s16(x))
    def D(e, r=rd): return 'R(%d) = %s;' % (r, e) if r else ''
    def DT(e): return D(e, rt)
    if n in ('nop', 'sync', 'cache', 'pref', 'vnop', 'vwaitq'): return ''
    if n == 'ei': return 'c->cop0[12] |= 0x10000u;'
    if n == 'di': return 'c->cop0[12] &= ~0x10000u;'
    alu = {'addu': 'SX32(%s + %s)' % (ws, wt), 'subu': 'SX32(%s - %s)' % (ws, wt), 'daddu': '%s + %s' % (S, T), 'dsubu': '%s - %s' % (S, T),
           'and': '%s & %s' % (S, T), 'or': '%s | %s' % (S, T), 'xor': '%s ^ %s' % (S, T), 'nor': '~(%s | %s)' % (S, T),
           'slt': '(s64)%s < (s64)%s' % (S, T), 'sltu': '%s < %s' % (S, T),
           'sll': 'SX32(%s << %d)' % (wt, sa), 'srl': 'SX32(%s >> %d)' % (wt, sa), 'sra': 'SX32((s32)%s >> %d)' % (wt, sa),
           'sllv': 'SX32(%s << (%s & 31))' % (wt, ws), 'srlv': 'SX32(%s >> (%s & 31))' % (wt, ws), 'srav': 'SX32((s32)%s >> (%s & 31))' % (wt, ws),
           'dsll': '%s << %d' % (T, sa), 'dsrl': '%s >> %d' % (T, sa), 'dsra': '(u64)((s64)%s >> %d)' % (T, sa),
           'dsll32': '%s << %d' % (T, sa + 32), 'dsrl32': '%s >> %d' % (T, sa + 32), 'dsra32': '(u64)((s64)%s >> %d)' % (T, sa + 32),
           'dsllv': '%s << (%s & 63)' % (T, ws), 'dsrlv': '%s >> (%s & 63)' % (T, ws), 'dsrav': '(u64)((s64)%s >> (%s & 63))' % (T, ws),
           'mfhi': 'c->hi.lo', 'mflo': 'c->lo.lo', 'mfhi1': 'c->hi.hi', 'mflo1': 'c->lo.hi', 'mfsa': 'c->sa'}
    alu['add'], alu['sub'], alu['dadd'], alu['dsub'] = alu['addu'], alu['subu'], alu['daddu'], alu['dsubu']
    if n in alu: return D(alu[n])
    alui = {'addiu': 'SX32(%s)' % ea, 'daddiu': '%s + (u64)(s64)%d' % (S, s16(x)), 'slti': '(s64)%s < %d' % (S, s16(x)), 'sltiu': '%s < (u64)(s64)%d' % (S, s16(x)),
            'andi': '%s & 0x%xu' % (S, imm), 'ori': '%s | 0x%xu' % (S, imm), 'xori': '%s ^ 0x%xu' % (S, imm), 'lui': 'SX32(0x%xu)' % (imm << 16),
            'lb': '(u64)(s64)(s8)ld8(c, %s)' % ea, 'lbu': 'ld8(c, %s)' % ea, 'lh': '(u64)(s64)(s16)ld16(c, %s)' % ea, 'lhu': 'ld16(c, %s)' % ea,
            'lw': 'SX32(ld32(c, %s))' % ea, 'lwu': 'ld32(c, %s)' % ea, 'ld': 'ld64(c, %s)' % ea}
    alui['addi'], alui['daddi'] = alui['addiu'], alui['daddiu']
    if n in alui: return DT(alui[n])
    if n in ('lwl', 'lwr', 'ldl', 'ldr'): return DT('op_%s(c, %s, %s)' % (n, ea, T))
    if n in ('swl', 'swr'): return 'op_%s(c, %s, %s);' % (n, ea, wt)
    if n in ('sdl', 'sdr'): return 'op_%s(c, %s, %s);' % (n, ea, T)
    if n in ('sb', 'sh', 'sw', 'sd'): return 'st%d(c, %s, (u%d)%s);' % (*[({'sb': 8, 'sh': 16, 'sw': 32, 'sd': 64}[n])], ea, {'sb': 8, 'sh': 16, 'sw': 32, 'sd': 64}[n], T)
    if n == 'lq': return 'c->r[%d] = ld128(c, %s);' % (rt, ea) if rt else ''
    if n == 'sq': return 'st128(c, %s, c->r[%d]);' % (ea, rt)
    if n == 'lwc1':
        CLEAN_F.discard(rt); return 'c->f[%d] = v_ldw(c, %s);' % (rt, ea)
    if n == 'swc1': return 'v_stw(c, %s, c->f[%d]);' % (ea, rt)
    if n == 'lqc2':
        if not rt: return ''
        CLEAN_V.discard(rt); return 'c->vf[%d] = v_ldq(c, %s);' % (rt, ea)
    if n == 'sqc2': return 'v_stq(c, %s, c->vf[%d]);' % (ea, rt)
    if n in ('movz', 'movn'): return 'if (%s %s 0) %s' % (T, '==' if n == 'movz' else '!=', D(S)) if rd else ''
    mt = {'mthi': 'c->hi.lo', 'mtlo': 'c->lo.lo', 'mthi1': 'c->hi.hi', 'mtlo1': 'c->lo.hi'}
    if n in mt: return '%s = %s;' % (mt[n], S)
    if n == 'mtsa': return 'c->sa = %s;' % ws
    if n == 'mtsab': return 'c->sa = (%s ^ %d) & 15;' % (ws, imm & 15)
    if n == 'mtsah': return 'c->sa = ((%s ^ %d) & 7) * 2;' % (ws, imm & 7)
    if n.rstrip('1') in ('mult', 'multu', 'madd', 'maddu'):
        b = n.rstrip('1'); e = 'op_mult(c, %d, %s, %s, %d, %d)' % (n[-1] == '1', ws, wt, b[-1] != 'u', b[1] == 'a')
        return D(e) or e + ';'
    if n.rstrip('1') in ('div', 'divu'): return 'op_div(c, %d, %s, %s, %d);' % (n[-1] == '1', ws, wt, 'u' not in n)
    tr = {'tge': '(s64)%s >= (s64)%s', 'tgeu': '%s >= %s', 'tlt': '(s64)%s < (s64)%s', 'tltu': '%s < %s', 'teq': '%s == %s', 'tne': '%s != %s'}
    if n in tr: return 'if (%s) ps2_trap(c, 0x%xu, 0x%xu, "trap");' % (tr[n] % (S, T), a, x)
    if n == 'break': return 'ps2_trap(c, 0x%xu, 0x%xu, "break");' % (a, x)
    if n == 'syscall': return 'ps2_syscall(c, 0x%xu);' % a
    if n == 'mfc0' and rd == 9: return DT('SX32(ps2_count(c))')
    if n == 'mfc0' and rd == 25 and x & 1: return DT('SX32(ps2_pcr_read(c, %d))' % (x >> 1 & 1))   # contador de desempenho
    if n == 'mfc0': return DT('SX32(c->cop0[%d])' % rd)
    if n == 'mtc0' and rd == 25 and x & 1: return 'ps2_pcr_write(c, %d, %s);' % (x >> 1 & 1, wt)
    if n == 'mtc0': return 'c->cop0[%d] = %s;' % (rd, wt)
    # FPU: fs=rd ft=rt fd=sa
    if n == 'mfc1': return DT('SX32(v_lanei(c->f[%d], 0))' % rd)
    if n == 'mtc1': CLEAN_F.discard(rd); return 'c->f[%d] = v_seti(%s);' % (rd, wt)
    if n == 'cfc1': return DT('SX32((c->fcr31 & ~0x800000u) | (u32)c->fcc << 23)' if rd == 31 else '0x2e00')
    if n == 'ctc1': return 'c->fcr31 = %s; c->fcc = c->fcr31 >> 23 & 1;' % wt if rd == 31 else ''
    I = lambda k: 'c->f[%d]' % k if k in CLEAN_F else 'VIN(c->f[%d])' % k
    fs, ft = I(rd), I(rt); acc = 'c->facc'
    fp = {'add.s': 'VCL(v_add(%s, %s))' % (fs, ft), 'sub.s': 'VCL(v_sub(%s, %s))' % (fs, ft), 'mul.s': 'VCL(v_mul(%s, %s))' % (fs, ft), 'div.s': 'vs_div(%s, %s)' % (fs, ft),
          'sqrt.s': 'vs_sqrt(%s)' % ft, 'rsqrt.s': 'vs_div(%s, vs_sqrt(%s))' % (fs, ft), 'madd.s': 'VCL(v_add(%s, VCL(v_mul(%s, %s))))' % (acc, fs, ft), 'msub.s': 'VCL(v_sub(%s, VCL(v_mul(%s, %s))))' % (acc, fs, ft),
          'cvt.s.w': 'v_itof(c->f[%d])' % rd, 'max.s': 'v_max(%s, %s)' % (fs, ft), 'min.s': 'v_min(%s, %s)' % (fs, ft)}
    if n in fp: CLEAN_F.add(sa); return 'c->f[%d] = %s;' % (sa, fp[n])
    fa = {'adda.s': 'add.s', 'suba.s': 'sub.s', 'mula.s': 'mul.s', 'madda.s': 'madd.s', 'msuba.s': 'msub.s'}
    if n in fa: return 'c->facc = %s;' % fp[fa[n]]
    if n in ('mov.s', 'neg.s', 'abs.s'):
        (CLEAN_F.add if rd in CLEAN_F else CLEAN_F.discard)(sa); return 'c->f[%d] = %s;' % (sa, {'m': '%s', 'n': 'v_neg(%s)', 'a': 'v_abs(%s)'}[n[0]] % ('c->f[%d]' % rd))
    if n == 'cvt.w.s': CLEAN_F.discard(sa); return 'c->f[%d] = v_ftoi(%s);' % (sa, fs)
    if n == 'c.f.s': return 'c->fcc = 0;'
    if n in ('c.eq.s', 'c.lt.s', 'c.le.s'): return 'c->fcc = vs_%s(%s, %s);' % (n[2:4], fs, ft)
    # MMI
    if n in 'paddh psubh pcgth pminh pmaxh psllh psrlh psrah psubb paddub psubub psubw pcgtw padduw pand por pxor pnor pcpyld pcpyud pcpyh pextlw pextuw prot3w pextlb pextub ppacb'.split():
        return 'c->r[%d] = op_%s(c->r[%d], c->r[%d], %d);' % (rd, n, rs, rt, sa) if rd else ''
    if n == 'qfsrv': return 'c->r[%d] = op_qfsrv(c->r[%d], c->r[%d], c->sa);' % (rd, rs, rt) if rd else ''
    if n in ('pmfhi', 'pmflo'): return 'c->r[%d] = c->%s;' % (rd, n[3:]) if rd else ''
    if n == 'pmaddh': return ('c->r[%d] = ' % rd if rd else '') + 'op_pmaddh(c, c->r[%d], c->r[%d]);' % (rs, rt)
    if n == 'pmfhl' and sa in (0, 1, 3): return 'c->r[%d] = op_pmfhl(c, %d);' % (rd, sa) if rd else ''
    # COP2
    if n == 'qmfc2': return 'c->r[%d] = vget(c, %d);' % (rt, rd) if rt else ''
    if n == 'qmtc2': CLEAN_V.discard(rd); return 'vset(c, %d, c->r[%d]);' % (rd, rt)
    if n in ('cfc2', 'ctc2') and rd in (21, 22):       # I e Q moram em vetores
        v = 'c->vq' if rd == 22 else 'c->vimm'; return DT('SX32(v_lanei(%s, 0))' % v) if n == 'cfc2' else '%s = VIN(v_seti(%s));' % (v, wt)
    if n == 'cfc2': return DT('SX32(c->vi[%d])' % rd)
    if n == 'ctc2': return 'c->vi[%d] = %s;' % (rd, wt) if rd else ''
    if n == 'vcallms': return 'ps2_vcallms(c, 0x%xu, 0x%xu);' % (a, (x >> 6 & 0x7fff) * 8)
    if n[0] == 'v':
        m = (x >> 24 & 1) | (x >> 23 & 1) << 1 | (x >> 22 & 1) << 2 | (x >> 21 & 1) << 3
        fsf, ftf = x >> 21 & 3, x >> 23 & 3
        A = lambda k: 'c->vf[%d]' % k if k in CLEAN_V or not k else 'VIN(c->vf[%d])' % k
        L = lambda k, l: ('1.0f' if l == 3 else '0.0f') if not k else 'cl(v_lane(c->vf[%d], %d))' % (k, l)
        def put(d, m, e, clean=True):                 # resultado parcial so e limpo se o resto ja era
            if not d or not m: return ''
            if clean and (m == 15 or d in CLEAN_V): CLEAN_V.add(d)
            else: CLEAN_V.discard(d)
            return 'c->vf[%d] = %s;' % (d, e if m == 15 else 'v_poe(c->vf[%d], %s, %d)' % (d, e, m))
        def puta(m, e): return 'c->vacc = %s;' % (e if m == 15 else 'v_poe(c->vacc, %s, %d)' % (e, m))
        if n == 'vdiv': return 'c->vq = v_set1(ps_div(%s, %s));' % (L(rd, fsf), L(rt, ftf))
        if n == 'vsqrt': return 'c->vq = v_set1(sqrtf(fabsf(%s)));' % L(rt, ftf)
        if n == 'vrsqrt': return 'c->vq = v_set1(ps_div(%s, sqrtf(fabsf(%s))));' % (L(rd, fsf), L(rt, ftf))
        if n == 'vmove': return put(rt, m, 'c->vf[%d]' % rd, rd in CLEAN_V or not rd)
        if n == 'vmr32': return put(rt, m, 'v_rot1(c->vf[%d])' % rd, rd in CLEAN_V or not rd)
        if n == 'vabs': return put(rt, m, 'v_abs(%s)' % A(rd))
        if n[:5] == 'vitof': k = int(n[5:]); e = 'v_itof(c->vf[%d])' % rd; return put(rt, m, 'v_mul(%s, v_set1(1.0f / %d))' % (e, {4: 16, 12: 4096, 15: 32768}[k]) if k else e)
        if n[:5] == 'vftoi': k = int(n[5:]); e = A(rd); return put(rt, m, 'v_ftoi(%s)' % ('VCL(v_mul(%s, v_set1(%d)))' % (e, {4: 16, 12: 4096, 15: 32768}[k]) if k else e), False)
        if n in ('vopmula', 'vopmsub'):
            e = 'VCL(v_mul(v_yzx(%s), v_zxy(%s)))' % (A(rd), A(rt))
            return puta(7, e) if n == 'vopmula' else put(sa, 7, 'VCL(v_sub(c->vacc, %s))' % e)
        b = n[1:]; fn = x & 63
        if fn < 48 or fn >= 60:
            mul = 'VCL(v_mul({a}, {b}))'
            for op, e in (('madd', 'VCL(v_add(c->vacc, %s))' % mul), ('msub', 'VCL(v_sub(c->vacc, %s))' % mul), ('mini', 'v_min({a}, {b})'), ('max', 'v_max({a}, {b})'), ('mul', mul), ('add', 'VCL(v_add({a}, {b}))'), ('sub', 'VCL(v_sub({a}, {b}))')):
                if b.startswith(op):
                    t = b[len(op):]; toacc = fn >= 60
                    if toacc: assert t[0] == 'a'; t = t[1:]
                    B = A(rt) if t == '' else 'c->vq' if t == 'q' else 'c->vimm' if t == 'i' else 'v_bc(%s, %d)' % (A(rt), 'xyzw'.index(t))
                    e = e.format(a=A(rd), b=B); return puta(m, e) if toacc else put(sa, m, e)
    unimpl[n] += 1
    return 'ps2_trap(c, 0x%xu, 0x%xu, "nao implementada: %s");' % (a, x, n)

def cond(x, n):
    rs, rt = x >> 21 & 31, x >> 16 & 31; b = n[:-1] if n in ps2.BRL else n
    if b in ('beq', 'bne'):
        if rs == rt: return '1' if b == 'beq' else '0'
        return 'R(%d) %s R(%d)' % (rs, '==' if b == 'beq' else '!=', rt)
    if not rs and b in ('blez', 'bgtz', 'bltz', 'bgez'): return '1' if b in ('blez', 'bgez') else '0'
    if b in ('blez', 'bgtz', 'bltz', 'bgez'): return '(s64)R(%d) %s 0' % (rs, {'blez': '<=', 'bgtz': '>', 'bltz': '<', 'bgez': '>='}[b])
    if b in ('bc1f', 'bc1t'): return ('!' if b == 'bc1f' else '') + 'c->fcc'
    return {'bc0f': '0', 'bc0t': '1', 'bc2f': '1', 'bc2t': '0'}[b]   # DMA/VU0 sempre prontos

# funcoes do jogo trocadas por versoes nossas: endereco -> (declaracao, corpo)
TROCAS = {
    0x134930: 'R(5) = 2; main_00135980(c);   /* tela de modo de video: escolhe 60 Hz sozinho */',
    0x131de0: 'R(2) = movie_play(c, W(5), W(6));   /* toca um video PSS */',
}
# Codigo antes de uma funcao do jogo. 0x185ab0: primeira chamada depois que o jogo troca de lista de texturas; so ai o envio de 0x1859d0 pode interromper.
# 0x133950: monta uma linha de texto (r6); serve para saber que a tela "APERTE START" esta no ar.
ANTES = { 0x185ab0: 'hw_vif1_go(c);', 0x133950: 'if (title_text && W(6) == title_text) title_seen = 1;',
    0x165ca0: 'air_step(c);',
    0x14a8a0: 'logic_begin(c, W(4));', 0x132120: 'logic_end(c);',   # toda a logica do jogo, idem
    0x178b30: 'cam_begin(c, W(4));',   # camera: uma volta por 1/60 de segundo, como no PS2
    0x13eeb0: 'if (start_level >= 0) set_level(c, W(4));' }   # teste: abre direto numa fase (PS2_FASE)
# Codigo antes de uma instrucao. 0x165ca0 (Maximo, uma vez por quadro do jogo) soma 0,008 por quadro ao impulso no ar, mas a posicao e a gravidade andam por vblank: a 30 quadros o pulo saia 40% mais curto.
DENTRO = {
    0x18f3ec: '{ u32 k_ = key_skip(c, W(4), W(7), W(5), (u32)v_lanei(c->f[21], 0)); R(4) = SX32(W(4) + k_ * 16); R(7) = SX32(W(7) + k_); }',   # animacao: procura o trecho entre quadros-chave um a um
    0x165f98: 'R(2) = air_push(W(2));', 0x165fbc: 'R(2) = air_push(W(2));',
    0x17c018: 'cam_end(c);',
    0x160e80: 'c->f[0] = v_seti(run_step((u32)v_lanei(c->f[1], 0), (u32)v_lanei(c->f[0], 0), (u32)v_lanei(c->f[2], 0)));',   # arrancada: +0,02 por quadro ate o limite (f2)
    0x168b58: 'R(3) = air_pow(W(3));', 0x168c64: 'R(3) = air_pow(W(3));', 0x168f58: 'R(3) = air_push(W(3));',   # escudo arremessado: velocidade x 1,01 ou 1,02 por quadro e contagem de quadros ate voltar
    0x168fb0: 'c->f[0] = v_seti(air_pow((u32)v_lanei(c->f[0], 0)));', 0x168fc4: 'c->f[0] = v_seti(air_pow((u32)v_lanei(c->f[0], 0)));', 0x168fd8: 'c->f[0] = v_seti(air_pow((u32)v_lanei(c->f[0], 0)));' }
PTRS = set()                                         # toda palavra dos dados que e endereco de codigo
def gen(m, f, name, funcs, mainfuncs):
    """Funcao do jogo -> lista de nos para regs.py: S instrucao, Q abre ou fecha bloco, L rotulo, C chamada, D chamada por ponteiro, T e X chamada final, R retorno, G desvio, B desvio com condicao, I/E se, K caso."""
    if m.name == 'main' and f.start in TROCAS:
        t = TROCAS[f.start]; n = []
        for q in t.split(';'):
            q = q.split('*/')[-1].strip(); z = re.match(r'main_([0-9a-f]{8})\(c\)$', q)
            if z: n.append(('C', ('main', int(z[1], 16)), None))
            elif q and not q.startswith('/*'): n.append(('S', q + ';'))
        return n + [('R',)]
    forget(); n_ = []; o = n_.append; S = lambda t: o(('S', t)) if t else None
    if m.name == 'main' and f.start in ANTES: S(ANTES[f.start])
    def key(t): return (m.name, t) if t in funcs else ('main', t) if m.name != 'main' and t in mainfuncs else None
    def call(t, ra): k = key(t); o(('C', k, 0x185a58 if ra == 0x185a58 else None) if k else ('D', '0x%08xu' % t))   # hw.c olha quem chamou nesse ponto
    def jump(t):
        if t in f.ins: o(('G', t))
        else: k = key(t); o(('T', k) if k else ('X', '0x%08xu' % t, '', ''))
    def delay(a):
        if not m.has(a + 4): return
        x = m.at(a + 4); n = ps2.decode(x)
        if n is None or n in ps2.BR or n in ps2.BRL or n in ('j', 'jal', 'jr', 'jalr', 'eret'): S('ps2_trap(c, 0x%xu, 0x%xu, "delay slot");' % (a + 4, x)); return
        S(emit(a + 4, x, n))
    order = sorted(f.ins); need = set(f.labels)
    fall = {}
    for i, a in enumerate(order):                     # continuacoes nao adjacentes
        x, n = f.ins[a]
        if n is None or n in ('j', 'jr', 'eret'): continue
        nx = a + 8 if n in ps2.BR or n in ps2.BRL or n in ('jal', 'jalr') else a + 4
        if i + 1 >= len(order) or order[i + 1] != nx: fall[a] = nx; need.add(nx)
    need.add(f.start)
    if order[0] != f.start: o(('G', f.start))
    for a in order:
        x, n = f.ins[a]
        if a != f.start and a in funcs and m.at(a) & 0xffff8000 == 0x27bd8000: o(('T', key(a)))   # chamada que nunca volta, colada no comeco de outra funcao
        if a in need: forget(); o(('L', a))
        if n is None: S('ps2_trap(c, 0x%xu, 0x%xu, "nao e instrucao");' % (a, x)); o(('R',)); continue
        if n in ps2.BR:
            t = ps2.btarget(a, x); q = cond(x, n); o(('Q', '{ int t_ = %s;' % q)); delay(a); k = None if t in f.ins else key(t)
            o(('B', t if t in f.ins else None, q == '1', k, '0x%08xu' % t)); o(('Q', '}'))
        elif n in ps2.BRL:
            keep = set(CLEAN_F), set(CLEAN_V); h = len(n_); o(None); delay(a); forget(); CLEAN_F.update(keep[0]); CLEAN_V.update(keep[1])   # so executa se desviar
            jump(ps2.btarget(a, x)); o(('E',)); n_[h] = ('I', cond(x, n), len(n_) - 1)
        elif n == 'jal': S('R(31) = 0x%xu;' % (a + 8)); delay(a); call(ps2.jtarget(a, x), a + 8); forget()
        elif n == 'j': delay(a); jump(ps2.jtarget(a, x))
        elif n == 'jalr':
            rd = x >> 11 & 31; o(('Q', '{ u32 t_ = W(%d);' % (x >> 21 & 31))); S('R(%d) = 0x%xu;' % (rd, a + 8) if rd else ''); delay(a); o(('D', 't_')); o(('Q', '}')); forget()
        elif n == 'jr':
            r = x >> 21 & 31
            if r == 31: delay(a); o(('R',))
            else:
                o(('Q', '{ u32 t_ = W(%d);' % r)); delay(a); o(('Q', 'switch (t_) {'))
                for t in f.tab.get(a, sorted(f.labels)):
                    if t in f.ins and t != f.start and (a in f.tab or t in PTRS): o(('K', t))
                o(('X', 't_', 'default: ', ' } }') if n_[-1][0] != 'K' else ('Y', '    default: ps2_trap(c, 0x%xu, t_, "caso fora da tabela"); return; } }' % a))
        elif n == 'eret': o(('R',))
        else:
            if m.name == 'main' and a in DENTRO: S(DENTRO[a])
            S(emit(a, x, n))
            if n in ('syscall', 'vcallms'): forget()
        if a in fall: jump(fall[a])
    if n_[-1][0] not in ('R', 'T', 'X', 'G'): o(('R',))
    return n_

def main(iso_path, outdir):
    iso, mods = ps2.load(iso_path); os.makedirs(outdir, exist_ok=True)
    # Tela larga (16:9) de verdade: valores do remendo publico do PCSX2 para SLES-51759 (abertura da camera e corte do que esta fora da tela); o do placar (0x345450) fica em main.c.
    larga = {0x19ddc8: (0x3c023fb3, 0x3c023fef), 0x18a9d0: (0x3c033fac, 0x3c033fe5), 0x18a9d8: (0x346328f6, 0x34637d41)}; w = list(mods[0].w)
    for a, (era, fica) in larga.items(): assert w[(a - mods[0].base) >> 2] == era; w[(a - mods[0].base) >> 2] = fica
    mods[0].w = tuple(w)
    for q in os.listdir(outdir):
        if q.endswith(('.c', '.h', '.bin')): os.remove(os.path.join(outdir, q))
    W = lambda n, s: open(os.path.join(outdir, n), 'w', newline='\n').write(s)
    name = lambda m, a: '%s_%08x' % (m.name, a)
    ov = {}; ext = set()
    for m in mods[1:]: ov[m.name], e = ps2.discover(m, mods); ext |= e
    ov['main'] = ps2.discover(mods[0], mods, ext)[0]
    # Quem pode ser chamado por ponteiro: endereco que aparece em dados ou montado por lui/addiu.
    FS = regs.Prog(); refs = set()
    for m in mods:
        refs.update(m.w); PTRS.update(m.w); r = {}
        for i, x in enumerate(m.w):
            if x >> 26 == 15: r[x >> 16 & 31] = ((x & 0xffff) << 16, i)
            elif x >> 26 == 9 and x >> 21 & 31 in r and i - r[x >> 21 & 31][1] < 64: refs.add((r[x >> 21 & 31][0] + (((x & 0xffff) ^ 0x8000) - 0x8000)) & 0xffffffff)
    for m in mods:
        for s in ov[m.name]: FS[(m.name, s)] = regs.F((m.name, s), name(m, s), gen(m, ov[m.name][s], name, ov[m.name], ov['main']))
    dyn = {k for k in FS if k[1] in refs or k[1] == mods[0].entry}; FS.gp = regs.one_gp(FS); U, UU = regs.analyse(FS, dyn); regs.report(FS, dyn, U, UU)
    decl = ['#include "ps2rt.h"']; tab = ['#include "funcs.h"', '#include "tabela.h"']; files = 0
    for m in mods:
        open(os.path.join(outdir, m.name + '.bin'), 'wb').write(m.data)
        fs = ov[m.name]; buf = []; size = 0
        def flush():
            nonlocal buf, size, files
            if buf: W('cod_%s_%03d.c' % (m.name, files), '#include "funcs.h"\n' + '\n'.join(buf)); files += 1
            buf = []; size = 0
        for s in sorted(fs):
            k_ = FS[(m.name, s)]; decl += [regs.head(k_, FS) + ';', regs.head(k_, FS, True) + ';']; t = regs.emit(FS[(m.name, s)], FS, U, UU); buf.append(t); size += len(t)
            if size > 400000: flush()
        flush()
        tab.append('static const Entry t_%s[] = {' % m.name); tab += ['{0x%08xu, %s},' % (s, name(m, s)) for s in sorted(fs)]; tab.append('};')
        print(m.name, len(fs), 'funcoes,', sum(1 for f in fs.values() if f.bad), 'com trecho invalido')
    tab.append('const Module modules[] = {'); tab += ['{"%s", 0x%xu, 0x%xu, t_%s, sizeof t_%s / sizeof(Entry)},' % (m.name, m.base, len(m.data), m.name, m.name) for m in mods]
    tab.append('};\nconst int n_modules = %d;\nconst u32 entry_point = 0x%xu;' % (len(mods), mods[0].entry))
    W('funcs.h', '\n'.join(decl) + '\n'); W('tabela.c', '\n'.join(tab) + '\n')
    pt = os.path.join(os.path.dirname(os.path.abspath(__file__)), 'empacotar.py'); tj = os.path.join(os.path.dirname(pt), '..', 'traducao', 'textos.json')
    if os.path.exists(tj): import subprocess; subprocess.run([sys.executable, pt, tj, os.path.join(outdir, 'ptbr.bin'), iso_path], check=True)
    print(files, 'arquivos C; nao implementadas:', dict(unimpl))
if __name__ == '__main__': main(*sys.argv[1:3])
