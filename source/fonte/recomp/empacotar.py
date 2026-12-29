"""Gera ptbr.bin: 'TXT2', n, tamanho; n vezes (idioma << 24 | so_texto << 20 | k, deslocamento); textos. Tudo little-endian. Idioma: indice em 0x250b80 (5 = italiano, que vira portugues).
Uso: empacotar.py traducao/textos.json saida jogo.iso"""
import sys, json, struct, os
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__))); import idiomas
T = json.load(open(sys.argv[1], encoding='utf-8')); s = b'\0'; pos = {'': 0}; pares = []
def por(r, k, t):
    global s
    if t not in pos: pos[t] = len(s); s += t.encode('latin1') + b'\0'
    pares.append((r << 24 | k, pos[t]))
for q in T:
    assert q.get('feito'), q
    por(5, q['k'], q['pt'].replace('SELECT', 'BACK').replace('R3 ', 'RS '))
for x in idiomas.lista(sys.argv[3]): por(*x)
assert not any(b in s for b in (b'emory card', b'EMORY CARD', b'emory Card', b'PS2')); s += b'\0' * (-len(s) % 4)
open(sys.argv[2], 'wb').write(b'TXT2' + struct.pack('<II', len(pares), len(s)) + b''.join(struct.pack('<II', *p) for p in pares) + s); print(len(pares), 'linhas,', len(s), 'bytes de texto')
