"""Extract symbol RVAs (functions + globals + file-static data) from an MSVC PDB.

Usage: python -I pdbsyms.py <exe> <pdb> [regex]
Prints: RVA kind name   (RVA in hex, relative to the exe image base)
Only the standard library is used.
"""
import re
import struct
import sys


def read_pe_sections(path):
    d = open(path, 'rb').read()
    pe = struct.unpack_from('<I', d, 0x3C)[0]
    nsec = struct.unpack_from('<H', d, pe + 6)[0]
    optsz = struct.unpack_from('<H', d, pe + 20)[0]
    sec = pe + 24 + optsz
    out = []
    for i in range(nsec):
        o = sec + i * 40
        name = d[o:o + 8].rstrip(b'\0').decode()
        va = struct.unpack_from('<I', d, o + 12)[0]
        out.append((name, va))
    return out


class Msf:
    def __init__(self, path):
        d = open(path, 'rb').read()
        self.d = d
        bs, _, _, dirsz, _, dirmap = struct.unpack_from('<6I', d, 32)
        self.bs = bs
        nblk = (dirsz + bs - 1) // bs
        dirblocks = struct.unpack_from(f'<{nblk}I', d, dirmap * bs)
        dd = b''.join(d[b * bs:(b + 1) * bs] for b in dirblocks)
        ns = struct.unpack_from('<I', dd)[0]
        self.sizes = struct.unpack_from(f'<{ns}I', dd, 4)
        off = 4 + 4 * ns
        self.blocks = []
        for s in self.sizes:
            n = (s + bs - 1) // bs if s != 0xFFFFFFFF else 0
            self.blocks.append(struct.unpack_from(f'<{n}I', dd, off))
            off += 4 * n

    def stream(self, i):
        if i == 0xFFFF or i >= len(self.sizes):
            return b''
        bs = self.bs
        data = b''.join(self.d[b * bs:(b + 1) * bs] for b in self.blocks[i])
        return data[:self.sizes[i]]


KINDS = {0x110C: 'ldata', 0x110D: 'gdata', 0x110F: 'lproc', 0x1110: 'gproc',
         0x110E: 'pub', 0x1153: 'lthread', 0x1152: 'gthread'}


def parse_records(buf, start, end, sink, modname):
    o = start
    while o + 4 <= end:
        rlen, kind = struct.unpack_from('<HH', buf, o)
        if rlen < 2:
            break
        body = o + 4
        if kind in (0x110C, 0x110D, 0x1152, 0x1153):
            _typ, off, seg = struct.unpack_from('<IIH', buf, body)
            name = buf[body + 10:o + 2 + rlen].split(b'\0')[0].decode('utf-8', 'replace')
            sink.append((seg, off, KINDS[kind], name, modname))
        elif kind in (0x110F, 0x1110):
            off, seg = struct.unpack_from('<IH', buf, body + 28)
            name = buf[body + 35:o + 2 + rlen].split(b'\0')[0].decode('utf-8', 'replace')
            sink.append((seg, off, KINDS[kind], name, modname))
        elif kind == 0x110E:
            _flags, off, seg = struct.unpack_from('<IIH', buf, body)
            name = buf[body + 10:o + 2 + rlen].split(b'\0')[0].decode('utf-8', 'replace')
            sink.append((seg, off, 'pub', name, ''))
        o += 2 + rlen


def main():
    exe, pdb = sys.argv[1], sys.argv[2]
    pat = re.compile(sys.argv[3]) if len(sys.argv) > 3 else None
    secs = read_pe_sections(exe)
    msf = Msf(pdb)
    dbi = msf.stream(3)
    (_sig, _ver, _age, _gsi, _bld, _psi, _pdbdll, symrec, _rbld,
     modsz, secconsz, secmapsz, srcsz, tsmsz, _mfc, optdbgsz, eczsz,
     _flags, _mach, _pad) = struct.unpack_from('<iIIHHHHHHiiiiiIiiHHI', dbi, 0)
    syms = []
    # module streams
    o = 64
    end = 64 + modsz
    while o < end:
        modstream = struct.unpack_from('<H', dbi, o + 34)[0]
        symsz = struct.unpack_from('<I', dbi, o + 36)[0]
        p = o + 64
        n1 = dbi.index(b'\0', p)
        modname = dbi[p:n1].decode('utf-8', 'replace')
        n2 = dbi.index(b'\0', n1 + 1)
        o = (n2 + 1 + 3) & ~3
        ms = msf.stream(modstream)
        if ms:
            parse_records(ms, 4, symsz, syms, modname.split('\\')[-1])
    # global symbol records (publics + globals)
    sr = msf.stream(symrec)
    parse_records(sr, 0, len(sr), syms, '')
    seen = set()
    for seg, off, kind, name, mod in syms:
        if seg == 0 or seg > len(secs):
            continue
        rva = secs[seg - 1][1] + off
        key = (rva, name)
        if key in seen:
            continue
        seen.add(key)
        if pat and not pat.search(name):
            continue
        print(f'{rva:08X} {kind:6} {name}  [{mod}]')


if __name__ == '__main__':
    main()
