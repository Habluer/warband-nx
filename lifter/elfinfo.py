"""ELF facts the lifter needs: sections, symbols, dynamic relocations, FDE ranges + CFI, LSDA.

Everything is computed once and cached in a pickle next to the output (see cache.py)."""
import bisect
import struct

from elftools.elf.elffile import ELFFile
from elftools.elf.relocation import RelocationSection
from elftools.dwarf.callframe import FDE, CIE


class Image:
    def __init__(self, path):
        self.path = path
        f = open(path, 'rb')
        self.raw = f.read()
        f.seek(0)
        elf = ELFFile(f)
        self.sections = {}
        for s in elf.iter_sections():
            if s['sh_addr']:
                self.sections[s.name] = (s['sh_addr'], s['sh_size'], s['sh_offset'], s['sh_type'], s['sh_flags'])
        self.segments = []
        for seg in elf.iter_segments():
            if seg['p_type'] == 'PT_LOAD':
                self.segments.append((seg['p_vaddr'], seg['p_memsz'], seg['p_offset'], seg['p_filesz'], seg['p_flags']))
            if seg['p_type'] == 'PT_TLS':
                self.tls = (seg['p_vaddr'], seg['p_memsz'], seg['p_filesz'], seg['p_align'])
        # symbols (dynsym: -rdynamic exports almost everything)
        self.syms = {}            # addr -> name (functions/objects, first name wins, prefer FUNC)
        self.sym_size = {}
        self.name2addr = {}
        self.imports = {}         # name -> None (undefined dynsym)
        for sec in ('.dynsym', '.symtab'):
            st = elf.get_section_by_name(sec)
            if st is None:
                continue
            for sym in st.iter_symbols():
                n, v = sym.name, sym['st_value']
                if not n:
                    continue
                if sym['st_shndx'] == 'SHN_UNDEF':
                    self.imports[n] = None
                    continue
                if sym['st_info']['type'] in ('STT_FUNC', 'STT_OBJECT', 'STT_NOTYPE', 'STT_TLS') and v:
                    if sym['st_info']['type'] == 'STT_TLS':
                        continue
                    if v not in self.syms or sym['st_info']['type'] == 'STT_FUNC':
                        self.syms[v] = n
                        self.sym_size[v] = sym['st_size']
                    self.name2addr.setdefault(n, v)
        self.tls_syms = {}
        st = elf.get_section_by_name('.dynsym')
        for sym in st.iter_symbols():
            if sym['st_info']['type'] == 'STT_TLS' and sym['st_shndx'] != 'SHN_UNDEF':
                self.tls_syms[sym.name] = (sym['st_value'], sym['st_size'])
        # dynamic relocations
        self.plt_slots = {}       # got.plt slot addr -> import name
        self.glob_dat = {}        # got slot -> symbol name
        self.copies = []          # (addr, size, name)
        self.tpoff = {}           # got slot -> tls symbol name
        dynsym = elf.get_section_by_name('.dynsym')
        for sec in elf.iter_sections():
            if not isinstance(sec, RelocationSection):
                continue
            for r in sec.iter_relocations():
                sym = dynsym.get_symbol(r['r_info_sym'])
                t = r['r_info_type']
                name = sym.name
                if t == 7:      # JUMP_SLOT
                    self.plt_slots[r['r_offset']] = name
                elif t == 6:    # GLOB_DAT
                    self.glob_dat[r['r_offset']] = name
                elif t == 5:    # COPY
                    self.copies.append((r['r_offset'], sym['st_size'], name))
                elif t == 18:   # TPOFF64
                    self.tpoff[r['r_offset']] = name
                else:
                    raise ValueError(f'unhandled reloc type {t} for {name}')
        self.copies.sort()
        self._parse_plt()
        self._parse_eh_frame(elf)

    # ---- raw access ----
    def sec(self, name):
        return self.sections[name]

    def off_of(self, addr):
        for va, msz, off, fsz, _ in self.segments:
            if va <= addr < va + fsz:
                return off + addr - va
        return None

    def read(self, addr, n):
        o = self.off_of(addr)
        if o is None:
            return None
        return self.raw[o:o + n]

    def u64(self, a):
        b = self.read(a, 8)
        return struct.unpack('<Q', b)[0] if b and len(b) == 8 else None

    def s32(self, a):
        b = self.read(a, 4)
        return struct.unpack('<i', b)[0] if b and len(b) == 4 else None

    # ---- PLT: stub address -> import name ----
    def _parse_plt(self):
        self.plt = {}
        va, sz, off, _, _ = self.sections['.plt']
        # each 16-byte stub: jmp *slot(%rip) ; push n ; jmp plt0
        for a in range(va + 16, va + sz, 16):
            b = self.read(a, 6)
            assert b[0:2] == b'\xff\x25', hex(a)
            slot = a + 6 + struct.unpack('<i', b[2:6])[0]
            self.plt[a] = self.plt_slots[slot]
        if '.plt.got' in self.sections:
            va, sz, _, _, _ = self.sections['.plt.got']
            for a in range(va, va + sz, 8):
                b = self.read(a, 6)
                if b[0:2] == b'\xff\x25':
                    slot = a + 6 + struct.unpack('<i', b[2:6])[0]
                    self.plt[a] = self.glob_dat.get(slot, f'gotslot_{slot:x}')

    # ---- .eh_frame: function ranges, CFI rows (saved registers), LSDA ----
    def _parse_eh_frame(self, elf):
        di = elf.get_dwarf_info()
        self.fdes = []            # (start, end, lsda or None)
        self.cfi_saves = {}       # fde start -> {dwarf_regno: cfa offset}
        for e in di.EH_CFI_entries():
            if not isinstance(e, FDE):
                continue
            start = e['initial_location']
            end = start + e['address_range']
            lsda = e.lsda_pointer
            self.fdes.append((start, end, lsda))
            saves = {}
            daf = e.cie['data_alignment_factor']
            for ci in e.instructions:
                nm = ci.opcode
                if nm in (0x80, 0x05, 0x11):        # DW_CFA_offset, offset_extended, offset_extended_sf
                    reg, n = ci.args[0], ci.args[1]
                    saves.setdefault(reg, n * daf)
            self.cfi_saves[start] = saves
        self.fdes.sort()
        self.fde_starts = [f[0] for f in self.fdes]

    def fde_at(self, addr):
        i = bisect.bisect_right(self.fde_starts, addr) - 1
        if i >= 0 and self.fdes[i][0] <= addr < self.fdes[i][1]:
            return self.fdes[i]
        return None

    # ---- address classes ----
    def code_range(self):
        lo = self.sections['.init'][0]
        hi = self.sections['.fini'][0] + self.sections['.fini'][1]
        return lo, hi

    def data_range(self):
        lo = self.sections['.rodata'][0]
        b = self.sections['.bss']
        return lo, b[0] + b[1]

    def copy_at(self, addr):
        for a, s, n in self.copies:
            if a <= addr < a + max(s, 1):
                return a, s, n
        return None


# DWARF register numbers (x86-64)
DW_REG = {0: 'rax', 1: 'rdx', 2: 'rcx', 3: 'rbx', 4: 'rsi', 5: 'rdi', 6: 'rbp', 7: 'rsp',
          8: 'r8', 9: 'r9', 10: 'r10', 11: 'r11', 12: 'r12', 13: 'r13', 14: 'r14', 15: 'r15', 16: 'rip'}
