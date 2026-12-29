"""Monta o port de Maximo vs Army of Zin para Xbox 360 a partir da ISO europeia da propria pessoa. Uso: MONTAR.bat (arraste a ISO para cima) ou montar.py jogo.iso [pasta de texturas].
Nada do jogo vem neste pacote: programa, microprogramas e textos originais saem da ISO, aqui no PC."""
import sys, os, re, json, hashlib, shutil, subprocess, time, traceback
from concurrent.futures import ThreadPoolExecutor
AQUI = os.path.dirname(os.path.abspath(__file__)); FONTE = os.path.join(AQUI, 'fonte'); TRAB = os.path.join(AQUI, 'trabalho'); SAIDA = os.path.join(AQUI, 'Maximo vs Army of Zin')
GCC = os.path.join(AQUI, 'compilador', 'bin', 'powerpc-xsdk-elf-gcc.exe'); XSDK = os.path.join(AQUI, 'xsdk'); PY = sys.executable
SHA1 = 'b7b9f37270577c681193507a05a407ef8f65174e'; ELF = 'SLES_517.59'
PT = __import__('locale').getlocale()[0] or ''; PT = PT.lower().startswith(('pt', 'portug')) and os.environ.get('MAXIMO_LANG') != 'en'; T = lambda pt, en: pt if PT else en
class Erro(Exception): pass
for f_ in (sys.stdout, sys.stderr): f_.reconfigure(encoding='utf-8', errors='replace')
def diz(s): print(s, flush=True)
def acha_iso(args):
    for a in args:
        if a.lower().endswith('.iso') and os.path.isfile(a): return a
    L = [os.path.join(AQUI, f) for f in os.listdir(AQUI) if f.lower().endswith('.iso')]
    if len(L) == 1: return L[0]
    raise Erro(T('Nao achei a ISO. Arraste a ISO europeia do jogo para cima de MONTAR.bat, ou deixe so ela nesta pasta.', 'No ISO found. Drag your European ISO onto BUILD.bat, or leave just that ISO in this folder.'))
def confere(iso):
    with open(iso, 'rb') as f:
        f.seek(16 * 2048); p = f.read(2048)
        if p[1:6] != b'CD001': raise Erro(T('Este arquivo nao e uma ISO de PS2 valida.', 'This file is not a valid PS2 ISO.'))
        h = hashlib.sha1(); f.seek(0); n = os.path.getsize(iso); lido = 0; ult = -1
        while (b := f.read(8 << 20)):
            h.update(b); lido += len(b); q = lido * 10 // n
            if q != ult: ult = q; print('\r   %d%%' % (q * 10), end='', flush=True)
        print()
    if h.hexdigest() == SHA1: return
    raise Erro(T('Esta ISO nao e a europeia (%s) em que o port se baseia, ou foi modificada.\n   SHA-1 dela:     %s\n   SHA-1 esperado: %s', 'This ISO is not the European one (%s) this port is based on, or it was modified.\n   Its SHA-1:      %s\n   Expected SHA-1: %s') % (ELF, h.hexdigest(), SHA1))
def roda(cmd, cwd=TRAB):
    r = subprocess.run(cmd, cwd=cwd, env={**os.environ, 'TMP': '.', 'TEMP': '.', 'PYTHONUTF8': '1'}, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, creationflags=getattr(subprocess, 'CREATE_NO_WINDOW', 0))
    if r.returncode: raise Erro(T('Um passo da montagem falhou:\n', 'A build step failed:\n') + ' '.join(map(str, cmd))[:300] + '\n' + r.stdout.decode('utf-8', 'replace')[-1500:])
def microprogramas(iso):
    with open(iso, 'rb') as f:
        for nome, q in json.load(open(os.path.join(FONTE, 'receitas.json'))).items():
            d = bytearray(q['tam'])
            for de, n, a in q['partes']: f.seek(de); d[a:a + n] = f.read(n)
            if hashlib.md5(d).hexdigest() != q['md5']: raise Erro('receita ' + nome)
            open(os.path.join(FONTE, 'recomp', nome), 'wb').write(d)
DDS = re.compile(r'^[0-9a-f]{1,16}-[0-9a-f]{1,16}-[0-9a-f]{1,8}\.dds$', re.I)
def texturas(args):
    """Pacote HD do Panda_Venom (nomes do PCSX2), se a pessoa o tiver: um .7z/.zip ou a pasta ja extraida, ao lado do montador. Converte para texturas.bin."""
    pronto = os.path.join(AQUI, 'texturas.bin')
    if os.path.exists(pronto): return pronto
    tx = os.path.join(TRAB, 'tex'); os.makedirs(tx); fora = {TRAB, SAIDA, FONTE, XSDK, os.path.join(AQUI, 'python'), os.path.join(AQUI, 'compilador')}
    def junta(raiz):
        n = 0
        for r, D, F in os.walk(raiz):
            D[:] = [d for d in D if os.path.join(r, d) not in fora]
            for f in F:
                if DDS.match(f) and not os.path.exists(os.path.join(tx, f)):
                    try: os.link(os.path.join(r, f), os.path.join(tx, f))
                    except OSError: shutil.copyfile(os.path.join(r, f), os.path.join(tx, f))
                    n += 1
        return n
    n = junta(AQUI) + sum(junta(a) for a in args if os.path.isdir(a)); Z = [a for a in args if a.lower().endswith(('.7z', '.zip'))] + [os.path.join(AQUI, f) for f in os.listdir(AQUI) if f.lower().endswith(('.7z', '.zip')) and 'maximo' in f.lower() and 'montador' not in f.lower() and 'builder' not in f.lower()]
    if not n and Z:
        diz(T('   Extraindo as texturas HD', '   Extracting the HD textures')); ex = os.path.join(TRAB, 'extraido'); os.makedirs(ex)
        r = subprocess.run([os.path.join(os.environ.get('SystemRoot', r'C:\Windows'), 'System32', 'tar.exe'), '-xf', os.path.abspath(Z[0]), '-C', ex], stdout=subprocess.PIPE, stderr=subprocess.STDOUT); n = junta(ex)
        if not n: diz(T('   AVISO: nao consegui abrir o pacote de texturas. Extraia-o voce mesmo (com o 7-Zip) nesta pasta e rode de novo. Sigo sem elas.', '   WARNING: could not open the texture pack. Extract it yourself (with 7-Zip) into this folder and run again. Going on without it.'))
    if not n: return None
    diz(T('   Preparando %d texturas HD', '   Preparing %d HD textures') % n); open(os.path.join(TRAB, 'tex.txt'), 'w', newline='\n').write(''.join('tex/%s\n' % f for f in sorted(os.listdir(tx))))
    roda([os.path.join(AQUI, 'ferramentas', 'hd.exe'), 'texturas.bin', '1024', 'tex.txt']); return os.path.join(TRAB, 'texturas.bin')
def copia_iso(iso, para):
    if os.path.exists(para): os.remove(para)
    try: os.link(iso, para)                            # mesmo disco: nao gasta espaco
    except OSError: shutil.copyfile(iso, para)
def main(args):
    t0 = time.time(); iso = os.path.abspath(acha_iso(args)); livre = shutil.disk_usage(AQUI).free
    if livre < 4 << 30: raise Erro(T('Falta espaco: deixe pelo menos 4 GB livres neste disco.', 'Not enough space: leave at least 4 GB free on this drive.'))
    diz(T('1/6 Conferindo a ISO', '1/6 Checking the ISO')); confere(iso)
    shutil.rmtree(TRAB, ignore_errors=True); os.makedirs(os.path.join(TRAB, 'gerado')); os.makedirs(os.path.join(TRAB, 'obj')); os.makedirs(SAIDA, exist_ok=True); g = os.path.join(TRAB, 'gerado')
    diz(T('2/6 Lendo o jogo da sua ISO', '2/6 Reading the game from your ISO')); microprogramas(iso)
    diz(T('3/6 Convertendo o jogo (cerca de 1 minuto)', '3/6 Converting the game (about 1 minute)'))
    roda([PY, os.path.join(FONTE, 'recomp', 'converter.py'), iso, g]); roda([PY, os.path.join(FONTE, 'recomp', 'vu.py'), g])
    # copias locais: o compilador so ve caminhos relativos, sem acento nem espaco
    for d in ('runtime', 'xex'): shutil.copytree(os.path.join(FONTE, d), os.path.join(TRAB, d))
    shutil.copytree(os.path.join(XSDK, 'include'), os.path.join(TRAB, 'include')); [shutil.copy(os.path.join(XSDK, f), TRAB) for f in ('xsdk.ld', 'libxsdk.a')]
    F = ['-Iruntime', '-Igerado', '-Ixex', '-isystem', 'include', '-mcpu=cell', '-fno-pic', '-O3', '-DNDEBUG', '-std=gnu17', '-ffp-contract=off', '-fno-strict-aliasing', '-w', '-include', 'xex/xenia.h', '-O2', '-maltivec']
    L = [('xex/' + f, []) for f in ('main.c', 'gpu.c')] + [('runtime/' + f, ['-mtune=7450', '-mvmx128', '-frename-registers'] if f == 'gs.c' else []) for f in sorted(os.listdir(os.path.join(TRAB, 'runtime'))) if f.endswith('.c')]
    L += [('gerado/' + f, ['-mvmx128', '-fstrict-aliasing'] if f.startswith('cod_') else ['-mtune=7450', '-mvmx128', '-frename-registers'] if f == 'vu_gerado.c' else []) for f in sorted(os.listdir(g)) if f.endswith('.c')]
    L.sort(key=lambda q: -os.path.getsize(os.path.join(TRAB, q[0]))); obj = lambda c: 'obj/' + c.replace('/', '_') + '.o'; n = max(1, (os.cpu_count() or 2) - 1); feito = [0]
    diz(T('4/6 Compilando para o Xbox 360 (%d arquivos; alguns minutos)', '4/6 Compiling for the Xbox 360 (%d files; a few minutes)') % len(L))
    def um(q):
        roda([GCC, *F, *q[1], '-c', q[0], '-o', obj(q[0])]); feito[0] += 1; print('\r   %d / %d' % (feito[0], len(L)), end='', flush=True)
    with ThreadPoolExecutor(n) as ex: list(ex.map(um, L))
    print(); diz(T('5/6 Gerando o programa', '5/6 Linking'))
    ordem = [obj(c) for c, _ in sorted(L, key=lambda q: ({'xex': 0, 'runtime': 1, 'gerado': 2}[q[0].split('/')[0]], q[0] != 'xex/main.c', q[0]))]
    roda([GCC, '-mcpu=cell', '-fno-pic', '-O3', '-static', '-nostdlib', '-T', 'xsdk.ld', *ordem, '-Wl,--start-group', 'libxsdk.a', '-lc', '-lm', '-lgcc', '-Wl,--end-group', '-o', 'maximo.elf'])
    roda([PY, os.path.join(XSDK, 'elf2xex.py'), '--title-id', '0x4D5807D3', '--title-name', 'Maximo vs Army of Zin', 'maximo.elf', 'default.xex'])
    diz(T('6/6 Juntando os arquivos', '6/6 Collecting the files'))
    for a, b in ((TRAB + '/default.xex', 'default.xex'), (g + '/main.bin', 'main.bin'), (g + '/ptbr.bin', 'ptbr.bin'), (FONTE + '/traducao/imagens.bin', 'imagens.bin')): shutil.copyfile(a, os.path.join(SAIDA, b))
    copia_iso(iso, os.path.join(SAIDA, 'maximo.iso')); tx = texturas(args)
    if tx: shutil.copyfile(tx, os.path.join(SAIDA, 'texturas.bin'))
    else: diz(T('   Sem texturas HD (sao opcionais; veja o LEIA-ME)', '   No HD textures (they are optional; see README)'))
    if os.path.isdir(os.path.join(AQUI, 'extras')): shutil.copytree(os.path.join(AQUI, 'extras'), SAIDA, dirs_exist_ok=True)   # capas e fundo para o painel
    shutil.copyfile(os.path.join(AQUI, 'CREDITOS.txt'), os.path.join(SAIDA, 'CREDITOS.txt')); shutil.rmtree(TRAB, ignore_errors=True)
    diz(T('\nPRONTO em %d min %02d s! Copie a pasta "Maximo vs Army of Zin" para a pasta de jogos do seu Xbox 360.\nNao publique essa pasta: ela tem o jogo dentro. Para compartilhar, mande o montador.', '\nDONE in %d min %02d s! Copy the "Maximo vs Army of Zin" folder to your Xbox 360 games folder.\nDo not share that folder: it contains the game. Share this builder instead.') % divmod(int(time.time() - t0), 60))
if __name__ == '__main__':
    try: main(sys.argv[1:]); sys.exit(0)
    except Erro as x: diz('\n' + T('ERRO: ', 'ERROR: ') + str(x))
    except Exception: traceback.print_exc(); diz(T('\nERRO inesperado. Copie as linhas acima ao pedir ajuda.', '\nUnexpected ERROR. Copy the lines above when asking for help.'))
    sys.exit(1)
