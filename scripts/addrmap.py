# Map addresses from one build of a PE to another by matching functions.
# usage: addrmap.py OLD.exe OLD_codemap NEW.exe NEW_codemap ADDR [ADDR ...]
# Functions are matched by their normalized instruction sequence (address-like
# immediates, displacements and branch targets masked). Matched functions are
# aligned instruction by instruction to map data addresses and code addresses
# inside functions.
import collections, hashlib, struct, sys
import pefile
from capstone import Cs, CS_ARCH_X86, CS_MODE_32
from capstone.x86 import X86_OP_IMM, X86_OP_MEM

LO, HI = 0x400000, 0x1200000


class Image:
    def __init__(self, exe, cmap):
        self.pe = pefile.PE(exe, fast_load=True)
        self.base = self.pe.OPTIONAL_HEADER.ImageBase
        self.mem = self.pe.get_memory_mapped_image()
        self.funcs = []
        for line in open(cmap + '/spans.tsv').read().splitlines()[1:]:
            f, start, size = line.split('\t')[:3]
            if not f:
                self.funcs.append((int(start, 16), int(size)))
        self.funcs.sort()
        self.md = Cs(CS_ARCH_X86, CS_MODE_32)
        self.md.detail = True
        self.cache = {}

    def bytes(self, va, n):
        o = va - self.base
        return self.mem[o:o + n]

    def insns(self, start, size):
        if start not in self.cache:
            out = []
            for i in self.md.disasm(self.bytes(start, size), start):
                vals = []
                key = [i.mnemonic]
                for op in i.operands:
                    if op.type == X86_OP_IMM:
                        v = op.imm & 0xffffffff
                        if i.group(1) or i.group(2) or i.group(7):  # jump/call/branch_relative
                            key.append('T'); vals.append(('T', v))
                        elif LO <= v < HI:
                            key.append('A'); vals.append(('A', v))
                        else:
                            key.append('i%x' % v); vals.append(('i', v))
                    elif op.type == X86_OP_MEM:
                        m = op.mem
                        d = m.disp & 0xffffffff
                        if LO <= d < HI and m.base == 0:
                            key.append('m%d,%d,%d,A' % (m.base, m.index, m.scale)); vals.append(('A', d))
                        elif LO <= d < HI:
                            key.append('m%d,%d,%d,A' % (m.base, m.index, m.scale)); vals.append(('A', d))
                        else:
                            key.append('m%d,%d,%d,%x' % (m.base, m.index, m.scale, d)); vals.append(('d', d))
                    else:
                        key.append('r%d' % op.reg)
                out.append((i.address, tuple(key), vals, i.size))
            self.cache[start] = out
        return self.cache[start]

    def sig(self, start, size):
        h = hashlib.sha1()
        for _, k, _, _ in self.insns(start, size):
            h.update(repr(k).encode())
        return h.hexdigest()

    def func_of(self, va):
        lo, hi = 0, len(self.funcs)
        while lo < hi:
            mid = (lo + hi) // 2
            if self.funcs[mid][0] <= va:
                lo = mid + 1
            else:
                hi = mid
        if lo and self.funcs[lo - 1][0] <= va < self.funcs[lo - 1][0] + self.funcs[lo - 1][1]:
            return self.funcs[lo - 1]
        return None


def main():
    old, new = Image(sys.argv[1], sys.argv[2]), Image(sys.argv[3], sys.argv[4])
    want = [int(a, 16) for a in sys.argv[5:]]
    by = collections.defaultdict(list)
    for s, n in new.funcs:
        by[new.sig(s, n)].append((s, n))
    fmap = {}
    for s, n in old.funcs:
        hit = by.get(old.sig(s, n), [])
        if len(hit) == 1:
            fmap[s] = (n,) + hit[0]
    print('functions: old %d new %d matched %d' % (len(old.funcs), len(new.funcs), len(fmap)), file=sys.stderr)
    # Address votes from aligned instructions.
    votes = collections.defaultdict(collections.Counter)
    imap = {}
    for s, (n, ns, nn) in fmap.items():
        a, b = old.insns(s, n), new.insns(ns, nn)
        for (oa, _, ov, _), (na, _, nv, _) in zip(a, b):
            imap[oa] = na
            for (k1, v1), (k2, v2) in zip(ov, nv):
                if k1 in 'AT':
                    votes[v1][v2] += 1
    for s, (n, ns, nn) in fmap.items():
        votes[s][ns] += 100
    for a in want:
        f = old.func_of(a)
        line = '%08x' % a
        if a in votes:
            (best, cnt), = votes[a].most_common(1)
            alt = len(votes[a]) - 1
            line += ' -> %08x  (%d votes%s)' % (best, cnt, ', %d other' % alt if alt else '')
        elif a in imap:
            line += ' -> %08x  (instruction in matched function)' % imap[a]
        elif f and f[0] in fmap:
            line += ' -> %08x  (offset %#x in matched function %08x)' % (fmap[f[0]][1] + a - f[0], a - f[0], f[0])
        elif not f:
            near = [k for k in votes if a - 0x400 <= k <= a + 0x400 and len(votes[k]) == 1]
            if near:
                k = min(near, key=lambda k: abs(k - a))
                best = votes[k].most_common(1)[0][0]
                line += ' -> %08x  (near %08x -> %08x)' % (best + a - k, k, best)
            else:
                line += ' -> ?  (no reference nearby)'
        else:
            line += ' -> ?  (in unmatched function %08x)' % f[0]
        print(line)


main()
