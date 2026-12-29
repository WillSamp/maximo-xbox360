"""Leitura da ISO e do executavel, decodificacao R5900 e descoberta de funcoes."""
import struct, collections

MAIN = 'SLES_517.59'
OVL_BASE = 0x515b00

class Iso:
    def __init__(self, path):
        self.f = open(path, 'rb'); self.files = {}
        p = self.rd(16, 2048)
        assert p[1:6] == b'CD001', 'ISO invalida'
        self._walk(struct.unpack_from('<I', p, 158)[0], struct.unpack_from('<I', p, 166)[0], '')
    def rd(self, lba, n):
        self.f.seek(lba * 2048); return self.f.read(n)
    def _walk(self, lba, n, path):
        b = self.rd(lba, n); i = 0
        while i < n:
            L = b[i]
            if L == 0: i = (i // 2048 + 1) * 2048; continue
            l, = struct.unpack_from('<I', b, i + 2); s, = struct.unpack_from('<I', b, i + 10)
            nm = b[i + 33:i + 33 + b[i + 32]]
            if nm not in (b'\0', b'\1'):
                q = path + '/' + nm.decode('latin1').split(';')[0]
                if b[i + 25] & 2: self._walk(l, s, q)
                else: self.files[q] = (l, s)
            i += L
    def read(self, q): return self.rd(*self.files[q])

class Module:
    """Um bloco de codigo: executavel principal ou overlay."""
    def __init__(self, name, base, data, entry=None):
        data = data[:len(data) // 4 * 4]
        self.name, self.base, self.data, self.end, self.entry = name, base, data, base + len(data), entry
        self.w = struct.unpack('<%dI' % (len(data) // 4), data)
    def has(self, a): return self.base <= a < self.end and a & 3 == 0
    def at(self, a): return self.w[(a - self.base) >> 2]

def load(iso_path):
    iso = Iso(iso_path); b = iso.read('/' + MAIN)
    off, va, _, fs = struct.unpack_from('<4I', b, struct.unpack_from('<I', b, 28)[0] + 4)
    mods = [Module('main', va, b[off:off + fs], struct.unpack_from('<I', b, 24)[0])]
    for q in sorted(iso.files):
        if q.startswith('/PSXDATA/OVERLAY/'):
            d = iso.read(q)
            magic, oid, addr, tsz, dsz = struct.unpack_from('<4sIIII', d, 0)
            assert magic == b'MWo3' and addr == OVL_BASE, q
            # o cabecalho faz parte da imagem em memoria (tamanho do arquivo = memsz do ELF)
            mods.append(Module('ovl%d' % oid, addr, d))
    return iso, mods

SPECIAL = {0:'sll',2:'srl',3:'sra',4:'sllv',6:'srlv',7:'srav',8:'jr',9:'jalr',10:'movz',11:'movn',12:'syscall',13:'break',15:'sync',
 16:'mfhi',17:'mthi',18:'mflo',19:'mtlo',20:'dsllv',22:'dsrlv',23:'dsrav',24:'mult',25:'multu',26:'div',27:'divu',
 32:'add',33:'addu',34:'sub',35:'subu',36:'and',37:'or',38:'xor',39:'nor',40:'mfsa',41:'mtsa',42:'slt',43:'sltu',44:'dadd',45:'daddu',46:'dsub',47:'dsubu',
 48:'tge',49:'tgeu',50:'tlt',51:'tltu',52:'teq',54:'tne',56:'dsll',58:'dsrl',59:'dsra',60:'dsll32',62:'dsrl32',63:'dsra32'}
REGIMM = {0:'bltz',1:'bgez',2:'bltzl',3:'bgezl',16:'bltzal',17:'bgezal',18:'bltzall',19:'bgezall',24:'mtsab',25:'mtsah'}
OPS = {2:'j',3:'jal',4:'beq',5:'bne',6:'blez',7:'bgtz',8:'addi',9:'addiu',10:'slti',11:'sltiu',12:'andi',13:'ori',14:'xori',15:'lui',
 20:'beql',21:'bnel',22:'blezl',23:'bgtzl',24:'daddi',25:'daddiu',26:'ldl',27:'ldr',30:'lq',31:'sq',32:'lb',33:'lh',34:'lwl',35:'lw',36:'lbu',37:'lhu',38:'lwr',39:'lwu',
 40:'sb',41:'sh',42:'swl',43:'sw',44:'sdl',45:'sdr',46:'swr',47:'cache',49:'lwc1',51:'pref',54:'lqc2',55:'ld',57:'swc1',62:'sqc2',63:'sd'}
MMI = {0:'madd',1:'maddu',4:'plzcw',16:'mfhi1',17:'mthi1',18:'mflo1',19:'mtlo1',24:'mult1',25:'multu1',26:'div1',27:'divu1',32:'madd1',33:'maddu1',
 48:'pmfhl',49:'pmthl',52:'psllh',54:'psrlh',55:'psrah',60:'psllw',62:'psrlw',63:'psraw'}
MMI0 = 'paddw psubw pcgtw pmaxw paddh psubh pcgth pmaxh paddb psubb pcgtb ? ? ? ? ? paddsw psubsw pextlw ppacw paddsh psubsh pextlh ppach paddsb psubsb pextlb ppacb ? ? pext5 ppac5'.split()
MMI1 = '? pabsw pceqw pminw padsbh pabsh pceqh pminh ? ? pceqb ? ? ? ? ? padduw psubuw pextuw ? padduh psubuh pextuh ? paddub psubub pextub qfsrv ? ? ? ?'.split()
MMI2 = 'pmaddw ? psllvw psrlvw pmsubw ? ? ? pmfhi pmflo pinth ? pmultw pdivw pcpyld ? pmaddh phmadh pand pxor pmsubh phmsbh ? ? ? ? pexeh prevh pmulth pdivbw pexew prot3w'.split()
MMI3 = 'pmadduw ? ? psravw ? ? ? ? pmthi pmtlo pinteh ? pmultuw pdivuw pcpyud ? ? ? por pnor ? ? ? ? ? ? pexch pcpyh ? ? pexcw ?'.split()
FPS = {0:'add.s',1:'sub.s',2:'mul.s',3:'div.s',4:'sqrt.s',5:'abs.s',6:'mov.s',7:'neg.s',22:'rsqrt.s',24:'adda.s',25:'suba.s',26:'mula.s',28:'madd.s',29:'msub.s',30:'madda.s',31:'msuba.s',36:'cvt.w.s',40:'max.s',41:'min.s',48:'c.f.s',50:'c.eq.s',52:'c.lt.s',54:'c.le.s'}
V1 = {**{i*4+j:n+'xyzw'[j] for i,n in enumerate(['vadd','vsub','vmadd','vmsub','vmax','vmini','vmul']) for j in range(4)},
 28:'vmulq',29:'vmaxi',30:'vmuli',31:'vminii',32:'vaddq',33:'vmaddq',34:'vaddi',35:'vmaddi',36:'vsubq',37:'vmsubq',38:'vsubi',39:'vmsubi',
 40:'vadd',41:'vmadd',42:'vmul',43:'vmax',44:'vsub',45:'vmsub',46:'vopmsub',47:'vmini',48:'viadd',49:'visub',50:'viaddi',52:'viand',53:'vior',56:'vcallms',57:'vcallmsr'}
V2 = {**{i*4+j:n+'xyzw'[j] for i,n in {0:'vadda',1:'vsuba',2:'vmadda',3:'vmsuba',6:'vmula'}.items() for j in range(4)},
 16:'vitof0',17:'vitof4',18:'vitof12',19:'vitof15',20:'vftoi0',21:'vftoi4',22:'vftoi12',23:'vftoi15',28:'vmulaq',29:'vabs',30:'vmulai',31:'vclipw',
 32:'vaddaq',33:'vmaddaq',34:'vaddai',35:'vmaddai',36:'vsubaq',37:'vmsubaq',38:'vsubai',39:'vmsubai',40:'vadda',41:'vmadda',42:'vmula',44:'vsuba',45:'vmsuba',46:'vopmula',47:'vnop',
 48:'vmove',49:'vmr32',52:'vlqi',53:'vsqi',54:'vlqd',55:'vsqd',56:'vdiv',57:'vsqrt',58:'vrsqrt',59:'vwaitq',60:'vmtir',61:'vmfir',62:'vilwr',63:'viswr',64:'vrnext',65:'vrget',66:'vrinit',67:'vrxor'}

def decode(x):
    """Mnemonico, ou None se a palavra nao for instrucao conhecida."""
    o = x >> 26; fn = x & 63; rs = x >> 21 & 31; sa = x >> 6 & 31
    if x == 0: return 'nop'
    if o == 0: return SPECIAL.get(fn)
    if o == 1: return REGIMM.get(x >> 16 & 31)
    if o == 16:
        if rs == 0: return 'mfc0'
        if rs == 4: return 'mtc0'
        if rs == 8: return {0:'bc0f',1:'bc0t',2:'bc0fl',3:'bc0tl'}.get(x >> 16 & 31)
        if rs == 16: return {1:'tlbr',2:'tlbwi',6:'tlbwr',8:'tlbp',24:'eret',56:'ei',57:'di'}.get(fn)
        return None
    if o == 17:
        if rs == 8: return {0:'bc1f',1:'bc1t',2:'bc1fl',3:'bc1tl'}.get(x >> 16 & 31)
        if rs == 16: return FPS.get(fn)
        if rs == 20: return 'cvt.s.w' if fn == 32 else None
        return {0:'mfc1',2:'cfc1',4:'mtc1',6:'ctc1'}.get(rs)
    if o == 18:
        if rs & 16:
            return V2.get((x & 3) | (sa << 2)) if fn >= 60 else V1.get(fn)
        if rs == 8: return {0:'bc2f',1:'bc2t',2:'bc2fl',3:'bc2tl'}.get(x >> 16 & 31)
        return {1:'qmfc2',2:'cfc2',5:'qmtc2',6:'ctc2'}.get(rs)
    if o == 28:
        t = {8:MMI0,40:MMI1,9:MMI2,41:MMI3}.get(fn)
        n = t[sa] if t else MMI.get(fn)
        return None if n == '?' else n
    return OPS.get(o)

BR = set('beq bne blez bgtz bltz bgez bltzal bgezal bc0f bc0t bc1f bc1t bc2f bc2t'.split())
BRL = set('beql bnel blezl bgtzl bltzl bgezl bltzall bgezall bc0fl bc0tl bc1fl bc1tl bc2fl bc2tl'.split())
def btarget(a, x): return (a + 4 + (((x & 0xffff) ^ 0x8000) - 0x8000) * 4) & 0xffffffff
def jtarget(a, x): return (a + 4 & 0xf0000000) | (x & 0x3ffffff) << 2

class Func:
    def __init__(self, start): self.start = start; self.ins = {}; self.labels = set(); self.tables = False; self.tab = {}; self.bad = []

def discover(m, mods, extra=()):
    """Repete a busca descartando inicios falsos (dados que parecem codigo)."""
    excl = set()
    while True:
        fs, ext = _discover(m, mods, extra, excl)
        called = {jtarget(a, x) for f in fs.values() if not f.bad for a, (x, n) in f.ins.items() if n == 'jal'}
        new = {s for s, f in fs.items() if f.bad and s not in called and s != m.entry and s not in extra}
        if not new: return fs, ext
        excl |= new

def table(m, a):
    """Destinos do switch cujo jr esta em a: sltiu rX, limite ... lui/addiu tabela ... lw rJ, desl(..) ; jr rJ. None se o padrao nao bate."""
    j = m.at(a) >> 21 & 31; lw = off = n = None; q = a - 4
    while q > a - 100 and m.has(q):
        x = m.at(q); k = decode(x); rs, rt = x >> 21 & 31, x >> 16 & 31; s = ((x & 0xffff) ^ 0x8000) - 0x8000
        if lw is None:
            if k == 'lw' and rt == j: lw = s; hi = None; add = {}
        else:
            if k == 'addiu' and rs == rt and rt not in add: add[rt] = s
            elif k == 'lui' and hi is None: hi = (x & 0xffff) << 16; off = add.get(rt, 0)
            elif k == 'sltiu' and n is None: n = s
        if n is not None and lw is not None and hi is not None: break
        q -= 4
    if lw is None or n is None or hi is None or not 0 < n < 1024: return None
    t = hi + off + lw
    if not m.has(t) or not m.has(t + n * 4 - 4): return None
    v = [m.at(t + i * 4) for i in range(n)]; return v if all(m.has(y) and not y & 3 and decode(m.at(y)) for y in v) else None

def _discover(m, mods, extra, excl):
    """Percorre o codigo a partir dos pontos de entrada. Devolve {endereco: Func}."""
    def startlike(a):
        # primeira instrucao apos "jr ra; delay; nops"
        if not m.has(a) or decode(m.at(a)) is None or m.at(a) == 0: return False
        if m.at(a) & 0xffff8000 == 0x27bd8000: return True      # prologo: addiu sp, sp, -N
        p = a - 4
        while m.has(p) and m.at(p) == 0 and a - p < 256: p -= 4
        for q in (p - 4, p):
            if m.has(q) and (m.at(q) in (0x03e00008, 0x03200008) or m.at(q) == 0x42000018 or m.at(q) >> 26 == 2): return True
        return False
    starts = set(x for x in extra if m.has(x))
    if m.entry: starts.add(m.entry)
    elif m.has(m.base + 0x80) and m.at(m.base + 0x80) and decode(m.at(m.base + 0x80)): starts.add(m.base + 0x80)   # overlay: a primeira funcao vem depois do cabecalho, sem outra antes
    for i, x in enumerate(m.w):                       # ponteiros em dados e jal
        if startlike(x): starts.add(x)
    for o in mods:
        if o is not m and (o.name == 'main' or m.name == 'main'):
            starts.update(x for x in o.w if startlike(x))
    regs = {}
    for i, x in enumerate(m.w):                       # lui/addiu formando endereco de codigo
        if x >> 26 == 15: regs[x >> 16 & 31] = ((x & 0xffff) << 16, i)
        elif x >> 26 == 9:
            r = regs.get(x >> 21 & 31)
            if r and i - r[1] < 12:
                v = r[0] + (((x & 0xffff) ^ 0x8000) - 0x8000)
                if startlike(v): starts.add(v)
    starts -= excl
    ptrs = sorted({x for x in m.w if m.has(x)})
    import bisect
    ext = set(); done = {}
    while True:
        todo = sorted(starts - set(done))
        if not todo:                                      # buracos: codigo que so e chamado por ponteiros montados em tempo de execucao
            cov = set()
            for f in done.values():
                for q, (x, n) in f.ins.items(): cov.add(q); cov.add(q + 4) if n in BR or n in BRL or n in ('j', 'jal', 'jr', 'jalr') else None
            novos = set(); lo, hi, top = min(done), m.end - 4, max(cov)   # depois do ultimo codigo conhecido so vale prologo
            for q in range(lo, hi, 4):
                if (q & 7 or q > top) and m.at(q) & 0xffff8000 != 0x27bd8000: continue
                if q in cov or q in excl or m.at(q) == 0 or not startlike(q) or q - 4 in cov and m.at(q - 4) >> 26 == 2: continue
                k = q
                while k < hi and k not in cov and decode(m.at(k)) and m.at(k) not in (0x03e00008, 0x03200008) and m.at(k) >> 26 != 2: k += 4   # precisa chegar a um retorno sem lixo no caminho
                if k < hi and k not in cov and (m.at(k) in (0x03e00008, 0x03200008) or m.at(k) >> 26 == 2): novos.add(q)
            novos -= set(done)
            if not novos: break
            starts |= novos; continue
        for s in todo:
            f = done[s] = Func(s); st = [s]
            while st:
                a = st.pop()
                while a not in f.ins:
                    if not m.has(a): f.bad.append((a, 'fora')); break
                    x = m.at(a); n = decode(x)
                    if n is None: f.bad.append((a, x)); f.ins[a] = (x, None); break
                    f.ins[a] = (x, n)
                    if n in BR or n in BRL:
                        t = btarget(a, x); f.labels.add(t); st.append(t); a += 8; continue
                    if n == 'jal':
                        t = jtarget(a, x)
                        (starts if m.has(t) else ext).add(t); a += 8; continue
                    if n == 'j':
                        t = jtarget(a, x)
                        if m.has(t) and t not in excl and startlike(t): starts.add(t)
                        elif m.has(t) and t not in starts: f.labels.add(t); st.append(t)
                        elif not m.has(t): ext.add(t)
                        break
                    if n == 'jalr': a += 8; continue
                    if n == 'jr':
                        if x >> 21 & 31 not in (31, 25):  # t9 e chamada final, nao switch: destinos dentro da funcao que contem o jr
                            f.tables = True; tb = table(m, a)
                            if tb:
                                f.tab[a] = sorted(set(tb))
                                for t in f.tab[a]: f.labels.add(t); st.append(t)
                                break
                            lo = max([q for q in starts if q <= a] or [m.base]); hi = min([q for q in starts if q > a] or [m.end])
                            for t in ptrs[bisect.bisect_left(ptrs, lo):bisect.bisect_left(ptrs, hi)]:
                                f.labels.add(t); st.append(t)
                        break
                    if n == 'eret': break
                    a += 4
                    if a in starts and a != s: break
    return done, ext
