"""Extrai os textos em ingles e italiano, alinhados pela estrutura das tabelas. Uso: textos.py jogo.iso traducao/textos.json

0x250b80 guarda a raiz de cada idioma (en, en, fr, es, de, it). A raiz tem textos, posicoes e ponteiros para subtabelas.
"""
import sys, os, json
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import ps2
MESTRE = 0x250b80; ORDEM = ('en', 'en2', 'fr', 'es', 'de', 'it')
BLOCO = {'en': (0x23bc00, 0x23fe00), 'it': (0x24c7b0, 0x250b80)}

class Txt:
    def __init__(s, iso):
        s.iso, s.mods = ps2.load(iso); s.m = s.mods[0]; s.d = s.m.data; s.B = s.m.base; s.w = s.m.w
        s.raiz = {n: s.at(MESTRE + i * 4) for i, n in enumerate(ORDEM)}
    def at(s, a): return s.w[(a - s.B) >> 2]
    def cs(s, a):
        """Texto em a, ou None. Exige inicio de string de verdade."""
        o = a - s.B
        if 0x2b4000 <= a < s.B + len(s.d):            # palavras curtas (YES, NO, OPTIONS) ficam numa area separada
            t = s.d[o:s.d.find(b'\0', o)]; return t.decode('latin1') if 1 < len(t) < 20 and t.isupper() else None
        if not (0x230000 <= a < 0x2b4000) or s.d[o - 1] != 0: return None
        t = s.d[o:s.d.find(b'\0', o)]
        return t.decode('latin1') if all(c >= 0x20 or c in (9, 10, 13) for c in t) else None

PALAVRAS = 4168                                      # tamanho da tabela de cada idioma, em palavras de 32 bits
def extrair(t):
    """Lista de {k, en, it, pt}: k e a posicao na tabela, igual em todos os idiomas."""
    out = []
    for k in range(PALAVRAS):
        ve, vi = t.at(t.raiz['en'] + k * 4), t.at(t.raiz['it'] + k * 4); e, i = t.cs(ve), t.cs(vi)
        if e is None and i is not None and 0x230000 <= ve < 0x2b4000:   # texto sem zero antes (0x23bbf0)
            o = ve - t.B; e = t.d[o:t.d.find(b'\0', o)].decode('latin1')
        if e and i is not None and any(c.isalpha() for c in e): out.append({'k': k, 'en': e, 'it': i, 'pt': ''})
    return out

if __name__ == '__main__':
    t = Txt(sys.argv[1]); novo = extrair(t); velho = {}
    if os.path.exists(sys.argv[2]): velho = {q['k']: q['pt'] for q in json.load(open(sys.argv[2], encoding='utf-8'))}   # preserva o que ja foi traduzido
    for q in novo: q['pt'] = velho.get(q['k'], '')
    with open(sys.argv[2], 'w', encoding='utf-8', newline='\n') as f:
        f.write('[\n' + ',\n'.join(json.dumps(q, ensure_ascii=False) for q in novo) + '\n]\n')
    print(len(novo), 'textos,', sum(1 for q in novo if q['pt']), 'traduzidos,', sum(len(q['en']) for q in novo), 'letras')
