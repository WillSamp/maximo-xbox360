"""Gera imagens.bin: letras que a fonte nao tem (montadas com pedacos dela), bandeira do Brasil e "Portugues".
Tambem botoes, controle e HD do Xbox. Uso: imagens.py recomp/texturas recomp/desenhos saida main.bin. As texturas vem de PS2_TEXTURAS=pasta; os desenhos, de desenha.ps1, desenha2.ps1 e desenha3.ps1.
Formato, tudo big-endian: 'IMGS', n; n vezes {largura (bit 31: so em portugues), altura, resumo da textura original, x, y, l, a}, depois os pixels 0xAARRGGBB; em seguida n letras {codigo, 7 floats}."""
import sys, struct, glob
tx, ds, out = sys.argv[1:4]
def raw(p, w): d = open(p, 'rb').read(); return [list(struct.unpack_from('<%dI' % w, d, o)) for o in range(0, len(d), w * 4)]
def resumo(t):
    h = 0x811c9dc5
    for r in t:
        for v in r: h = ((h ^ v) * 0x01000193) & 0xffffffff
    return h
class Px(int): pass                                    # cor que lembra de onde veio: as letras novas saem como copias dentro da propria fonte, sem nenhum desenho do jogo no arquivo
F = raw(tx + '/fonte_512x256.raw', 512)
for y_, r_ in enumerate(F):
    for x_, v_ in enumerate(r_): r_[x_] = Px(v_); r_[x_].o = (y_, x_)
N = raw(tx + '/nomes_256x256.raw', 256); I = raw(tx + '/italia_128x128.raw', 128)
M = open(sys.argv[4], 'rb').read()                                     # main.bin: medidas das letras em 0x250ba0
def letra(c):
    w, h, y, on, u0, v0, u1, v1 = struct.unpack_from('<8f', M, 0x150ba0 + (ord(c) - 33) * 32); assert on == 1
    x0, x1, y0, y1 = round(u0 * 512), round(u1 * 512), round(v1 * 256), round(v0 * 256); return [r[x0:x1] for r in F[y0:y1]], (w, h, y)
def sobre(b, a):                                                       # a por cima de b
    p, q = a >> 24, b >> 24
    return a if p >= q else b
def monta(base, acento, linhas, corta):
    """Acento = primeiras linhas da letra acentuada; corta: linhas tiradas do topo da base (o acento dela)."""
    b, (w, h, y) = letra(base); a, _ = letra(acento); a = [r[:] for r in a[:linhas]]; b = [r[:] for r in b[corta:]]; W = len(b[0])
    xs = lambda g: [i for r in g for i, v in enumerate(r) if (v & 0xff) > 90 and v >> 24 > 90]
    ca, cb = xs(a), xs(b); d = round((min(cb) + max(cb)) / 2 - (min(ca) + max(ca)) / 2); topo = [[0] * W for _ in range(linhas)]
    for j, r in enumerate(a):
        for i, v in enumerate(r):
            if 0 <= i + d < W: topo[j][i + d] = v
    extra = (linhas - corta) / 18.2; return topo + b, (w, h + extra, y + extra)
def menor(c, f, y):
    g, (w, h, _) = letra(c); H, W = round(len(g) * f), round(len(g[0]) * f); o = []
    for j in range(H):
        r = []
        for i in range(W):
            s = [g[min(len(g) - 1, int((j + (k // 3 + .5) / 3) / f))][min(len(g[0]) - 1, int((i + (k % 3 + .5) / 3) / f))] for k in range(9)]
            r.append(s[4])
        o.append(r)
    return o, (w * f, h * f, y)
novas = {'ã': monta('ä', 'ñ', 7, 7), 'õ': monta('ö', 'ñ', 7, 7), 'Ã': monta('A', 'ñ', 7, 0), 'Õ': monta('O', 'ñ', 7, 0), 'Ê': monta('E', 'ô', 7, 0), 'Ô': monta('O', 'ô', 7, 0), 'À': monta('A', 'à', 7, 0), 'ª': menor('a', .65, 1.8132)}
partes, glifos, x, y = [], [], 2, 176
for c, (g, (w, h, yy)) in novas.items():
    H, W = len(g), len(g[0])
    if x + W > 508: x, y = 2, y + 36
    assert not any(F[y + j][x + i] >> 24 for j in range(H) for i in range(W)), c
    partes.append((F, x, y, g)); glifos.append((ord(c), w, h, yy, x / 512, (y + H) / 256, (x + W) / 512, y / 256)); x += W + 4
meio = lambda v, a: (a << 24) | (v >> 1 & 0x7f7f7f)                    # no GS, 128 e o maximo
B = [[(128 << 24) | ((v & 0xfefefe) >> 1) for v in r] for r in raw(ds + '/bandeira.raw', 128)]
T = [[((v >> 24) + 1 >> 1) << 24 | 0x808080 for v in r] for r in raw(ds + '/nome.raw', 256)]
partes += [(I, 0, 0, B), (N, 0, 204, T)]
arte = lambda n, w: [[((v >> 24) + 1 >> 1) << 24 | (v >> 1 & 0x7f7f7f) for v in r] for r in raw(ds + '/' + n + '.raw', w)]
for n, x, y, w in (('bot_A', 86, 96, 26), ('bot_Y', 111, 101, 26), ('bot_X', 136, 101, 26), ('bot_B', 161, 93, 26), ('bot_LB', 186, 94, 23), ('bot_LT', 208, 94, 23), ('bot_RB', 230, 104, 23), ('bot_RT', 252, 113, 23)): partes.append((F, x, y, arte(n, w)))
C = arte('controle', 512); H = arte('hd', 96)
for q in range(4): partes.append((raw(tx + '/pad%d_256x256.raw' % q, 256), 0, 0, [r[(q & 1) * 256:(q & 1) * 256 + 256] for r in C[(q >> 1) * 256:(q >> 1) * 256 + 256]]))
partes += [(raw(tx + '/cartao_256x128.raw', 256), 0, 0, H), (raw(tx + '/mapa_128x128.raw', 128), 0, 0, H)]
# Combate e fim de jogo: so valem com o jogo em portugues (bit 31 da largura)
cru = lambda n, w: [[((v >> 24) + 1 >> 1) << 24 | v & 0xffffff for v in r] for r in raw(ds + '/' + n + '.raw', w)]
HI = raw(tx + '/golpe_256x128.raw', 256); NO = raw(tx + '/notas_256x128.raw', 256); GO = raw(tx + '/fim_512x256.raw', 512)
so_pt = [(HI, 1, 52, cru('golpes', 62)), (HI, 1, 20, cru('golpe', 62)),   # no singular, gs.c usa o de cima (32 linhas acima)
    (NO, 2, 5, cru('fraco', 95)), (NO, 2, 37, cru('ousado', 88)), (NO, 2, 69, cru('bravo', 107)), (NO, 2, 101, cru('temido', 170)), (NO, 130, 6, cru('heroico', 121)), (GO, 12, 52, cru('fim', 490))]
def copias(t, x, y, g):
    """Pedaco copiado da propria textura (bit 30 da largura): n vezes {destino y<<16|x, origem y<<16|x, comprimento}, em ate 512 por pedaco."""
    R = []
    for j, r in enumerate(g):
        for i, v in enumerate(r):
            if not isinstance(v, Px): assert v == 0; continue
            if R and R[-1][0] == (y + j, x + i - R[-1][2]) and R[-1][1] == (v.o[0], v.o[1] - R[-1][2]): R[-1][2] += 1
            else: R.append([(y + j, x + i), v.o, 1])
    b = b''
    for k in range(0, len(R), 512): q = R[k:k + 512]; b += struct.pack('>7I', len(t[0]) | 1 << 30, len(t), resumo(t), 0, 0, len(q), 3) + b''.join(struct.pack('>3I', d[0] << 16 | d[1], s[0] << 16 | s[1], n) for d, s, n in q)
    return b, (len(R) + 511) // 512
letras = [copias(*partes[k]) for k in range(len(novas))]
o = b'IMGS' + struct.pack('>I', sum(n for _, n in letras) + len(partes) - len(novas) + len(so_pt)) + b''.join(b for b, _ in letras)
for i, (t, x, y, g) in list(enumerate(partes + so_pt))[len(novas):]: o += struct.pack('>7I', len(t[0]) | (i >= len(partes)) << 31, len(t), resumo(t), x, y, len(g[0]), len(g)) + b''.join(struct.pack('>%dI' % len(r), *r) for r in g)
o += struct.pack('>I', len(glifos)) + b''.join(struct.pack('>I7f', *g) for g in glifos)
open(out, 'wb').write(o); print(len(partes), 'imagens,', len(glifos), 'letras,', len(o), 'bytes')
if len(sys.argv) > 5:                                                  # conferencia: a fonte ja com as letras
    for t, x, y, g in partes:
        for j, r in enumerate(g): t[y + j][x:x + len(r)] = r
    for n, t in ((sys.argv[5] + '/f_512x256.raw', F), (sys.argv[5] + '/n_256x256.raw', N), (sys.argv[5] + '/b_128x128.raw', I)): open(n, 'wb').write(b''.join(struct.pack('<%dI' % len(r), *r) for r in t))
