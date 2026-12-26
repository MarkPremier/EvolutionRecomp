"""Lift one guest x86 function to native C with registers and x87 slots in
locals (tools/x86_lift.py).

The recompiler's generated code keeps every guest register in a thread-local
global and the x87 stack in a thread-local array, so each instruction is a
round trip through memory, and a guest memory store (to the compiler, possibly
anywhere) forces them to be reloaded. For a few hot functions this lifts the
same instructions again with:

  * the integer registers in C locals, written back to the globals around
    every call into another guest function and at the return;
  * the x87 stack resolved at translation time -- its depth is the same at
    each instruction on every path (checked) -- so st(i) is a local double;
  * the generated code's arithmetic: every x87 result rounded by the control
    word's precision (the RECOMP_FP_PC rule), compares setting C0/C2/C3 as
    RECOMP_FCMP_CC, FNSTSW giving TOP and those bits;
  * guest memory read and written through memcpy (no volatile: the function's
    own stack slots can stay in registers between a store and a reload).

  py -3 tools/x86_lift.py <xbe> <start hex> <end hex> <name> <out.c> [callee=fpdelta ...] [--ordered | --shared]

--ordered keeps every guest memory access volatile and in program order, as
the generated code does: for the Xbox D3D library's functions, which write
push-buffer commands the GPU thread reads as they are written.

--shared does so for all but the function's own stack: for functions nobody
has read, some of which share data with another thread.

A callee that returns a float leaves one more value on the x87 stack; name it
with its delta (cf0c0=1), or the address of one call. A delta only says which
slots are in locals: they are read back from the shared stack after each call
by where the callee left its top, so a wrong one either stops the lifter (a
slot it does not have is used) or changes nothing. tools/find_lifts.py works
them out. The lifter stops at any instruction it does not know, so what it
emits is the whole function or nothing.
"""
import struct, sys
import capstone
from capstone import x86

def load_xbe(path):
    d = open(path, 'rb').read()
    base = struct.unpack_from('<I', d, 0x104)[0]
    n = struct.unpack_from('<I', d, 0x11C)[0]
    sh = struct.unpack_from('<I', d, 0x120)[0] - base
    secs = [struct.unpack_from('<5I', d, sh + i * 56)[1:] for i in range(n)]
    def read(va, size):
        for sva, svs, sra, srs in secs:
            if sva <= va < sva + srs:
                return d[sra + va - sva: sra + va - sva + size]
        raise ValueError(hex(va))
    return read

REG32 = {'eax', 'ecx', 'edx', 'ebx', 'esp', 'ebp', 'esi', 'edi'}
REG16 = {'ax': 'eax', 'cx': 'ecx', 'dx': 'edx', 'bx': 'ebx', 'sp': 'esp', 'bp': 'ebp', 'si': 'esi', 'di': 'edi'}
REG8L = {'al': 'eax', 'cl': 'ecx', 'dl': 'edx', 'bl': 'ebx'}
REG8H = {'ah': 'eax', 'ch': 'ecx', 'dh': 'edx', 'bh': 'ebx'}
JCC = {'je': 'zf', 'jne': '!zf', 'jb': 'cf', 'jae': '!cf', 'jbe': '(cf || zf)', 'ja': '(!cf && !zf)',
       'js': 'sf', 'jns': '!sf', 'jl': '(sf != of)', 'jge': '(sf == of)', 'jle': '(zf || sf != of)',
       'jg': '(!zf && sf == of)', 'jp': 'pf', 'jnp': '!pf'}
FP_POP1 = {'fstp', 'fcomp', 'fucomp', 'faddp', 'fsubp', 'fmulp', 'fdivp', 'fsubrp', 'fdivrp', 'fistp'}

class Lift:
    def __init__(self, read, start, end, name, deltas, trace=(), ordered=False, shared=False, entry=0):
        self.ordered, self.shared = ordered, shared
        self.entry = entry      # x87 values the caller passes in
        self.start, self.end, self.name, self.deltas = start, end, name, deltas
        self.trace = set(trace)
        md = capstone.Cs(capstone.CS_ARCH_X86, capstone.CS_MODE_32)
        md.detail = True
        self.ins = [i for i in md.disasm(read(start, end - start), start)]
        assert self.ins and self.ins[-1].address + self.ins[-1].size <= end
        self.at = {i.address: k for k, i in enumerate(self.ins)}
        self.calls = set()
        self.readmem = read
        self.switches = {}
        self.icall = False
        # push ebp / mov ebp, esp (or lea ebp, [esp - n]): like the generated
        # code, the frame is read from g_ebp and published to g_ebp and g_seh_ebp
        # around every call
        self.frame = (len(self.ins) > 1 and self.ins[0].mnemonic == 'push' and self.ins[0].op_str == 'ebp'
                      and (self.ins[1].mnemonic == 'mov' and self.ins[1].op_str == 'ebp, esp'
                           or self.ins[1].mnemonic == 'lea' and self.ins[1].op_str.startswith('ebp, [esp')))

    # ---- control flow and x87 depth -------------------------------------
    # Where control goes from here when it leaves the function: a tail jump, or
    # running on into the next one.
    def leaves(self, i):
        if i.mnemonic == 'jmp' or i.mnemonic in JCC:
            op = i.operands[0]
            if op.type == x86.X86_OP_IMM and (op.imm & 0xFFFFFFFF) not in self.at: return op.imm & 0xFFFFFFFF
        return None

    def successors(self, k):
        i = self.ins[k]
        m = i.mnemonic
        nxt = [k + 1] if k + 1 < len(self.ins) else []
        if m == 'ret': return []
        if m == 'jmp':
            if self.leaves(i) or self.tail_icall(i): return []
            if self.is_switch(i): return [self.at[t] for t in sorted(set(self.switch(k)))]
            return [self.target(i)]
        if m in JCC:
            return ([] if self.leaves(i) else [self.target(i)]) + nxt
        return nxt

    # jmp [reg*4 + table], bounded by an earlier `cmp reg, n` / `ja`: a switch.
    def is_switch(self, i):
        op = i.operands[0]
        return (op.type == x86.X86_OP_MEM and not op.mem.base and op.mem.index and op.mem.scale == 4
                and not op.mem.segment)

    def tail_icall(self, i):
        if i.mnemonic != 'jmp': return False
        op = i.operands[0]
        return (op.type == x86.X86_OP_REG or
                op.type == x86.X86_OP_MEM and not op.mem.index and not op.mem.segment)

    def switch(self, k):
        if k in self.switches: return self.switches[k][1]
        i = self.ins[k]
        op = i.operands[0]
        reg = i.reg_name(op.mem.index)
        fam = {reg} | {r for r, f in list(REG16.items()) + list(REG8L.items()) if f == reg}
        count = None
        for j in range(k - 1, max(-1, k - 16), -1):
            p = self.ins[j]
            if p.mnemonic == 'cmp' and p.operands[0].type == x86.X86_OP_REG and \
                    p.reg_name(p.operands[0].reg) in fam and p.operands[1].type == x86.X86_OP_IMM:
                count = (p.operands[1].imm & 0xFFFFFFFF) + 1
                break
        if count is None or count > 512: raise SystemExit('unbounded switch at %x' % i.address)
        table = op.mem.disp & 0xFFFFFFFF
        raw = self.readmem(table, 4 * count)
        targets = list(struct.unpack('<%dI' % count, raw))
        for t in targets:
            if t not in self.at: raise SystemExit('switch target out of the function at %x -> %x' % (i.address, t))
        self.switches[k] = (reg, targets)
        return targets

    def target(self, i):
        op = i.operands[0]
        if op.type != x86.X86_OP_IMM: raise SystemExit('indirect jump at %x' % i.address)
        t = op.imm & 0xFFFFFFFF
        if t not in self.at: raise SystemExit('jump out of the function at %x -> %x' % (i.address, t))
        return self.at[t]

    def call_delta(self, i):
        if i.address in self.deltas or i.operands[0].type != x86.X86_OP_IMM: return self.deltas.get(i.address, 0)
        return self.deltas.get(i.operands[0].imm & 0xFFFFFFFF, 0)

    # How many x87 slots the instruction needs to be there.
    def fp_needs(self, i):
        m = i.mnemonic
        if not m.startswith('f') or m in ('fnstsw', 'fldz', 'fld1', 'fild', 'fnstcw', 'fldcw'): return 0
        n = 0 if m == 'fld' else 1
        for op in i.operands:
            if op.type == x86.X86_OP_REG and i.reg_name(op.reg).startswith('st('):
                n = max(n, int(i.reg_name(op.reg)[3]) + 1)
        if m in ('fpatan', 'fcompp', 'fucompp') or not i.operands and (m in FP_POP1 or m in ('fxch', 'fcom', 'fucom')):
            n = max(n, 2)
        return n

    def fp_effect(self, i):
        m = i.mnemonic
        if m == 'call':
            return self.call_delta(i)
        if m in ('fld', 'fild', 'fld1', 'fldz', 'fptan', 'fsincos'): return 1
        if m == 'fpatan': return -1
        if m in ('fcompp', 'fucompp'): return -2
        if m in FP_POP1: return -1
        return 0

    def depths(self):
        depth = {0: self.entry}
        work = [0]
        while work:
            k = work.pop()
            if depth[k] < self.fp_needs(self.ins[k]): raise SystemExit('x87 slot missing at %x' % self.ins[k].address)
            d = depth[k] + self.fp_effect(self.ins[k])
            if not 0 <= d <= 8: raise SystemExit('x87 depth %d at %x' % (d, self.ins[k].address))
            for s in self.successors(k):
                if s in depth:
                    if depth[s] != d:
                        raise SystemExit('x87 depth differs at %x: %d vs %d' % (self.ins[s].address, depth[s], d))
                else:
                    depth[s] = d
                    work.append(s)
        return depth

    # ---- operands --------------------------------------------------------
    def addr(self, op):
        mem = op.mem
        parts = []
        if mem.base: parts.append(self.i.reg_name(mem.base))
        if mem.index: parts.append('%s*%d' % (self.i.reg_name(mem.index), mem.scale))
        if mem.disp or not parts: parts.append('0x%Xu' % (mem.disp & 0xFFFFFFFF))
        if mem.segment:     # fs: the thread's block (the exception list at its start)
            if self.i.reg_name(mem.segment) != 'fs': raise SystemExit('segment override at %x' % self.i.address)
            parts.append('g_fs_base')
        return '(uint32_t)(' + ' + '.join(parts) + ')'

    # '_' for the accessors of the function's own stack (--shared)
    def own(self, op):
        if not self.shared or not op.mem.base or op.mem.segment: return ''
        r = self.i.reg_name(op.mem.base)
        return '_' if r == 'esp' or r == 'ebp' and self.frame else ''

    def read(self, op, size=None):
        size = size or op.size
        if op.type == x86.X86_OP_IMM: return '0x%Xu' % (op.imm & ((1 << (size * 8)) - 1))
        if op.type == x86.X86_OP_REG:
            r = self.i.reg_name(op.reg)
            if r in REG32: return r
            if r in REG16: return '(%s & 0xFFFFu)' % REG16[r]
            if r in REG8L: return '(%s & 0xFFu)' % REG8L[r]
            if r in REG8H: return '((%s >> 8) & 0xFFu)' % REG8H[r]
            raise SystemExit('register %s at %x' % (r, self.i.address))
        a = self.addr(op)
        return {1: 'L8%s(%s)', 2: 'L16%s(%s)', 4: 'L32%s(%s)'}[size] % (self.own(op), a)

    def write(self, op, value, size=None):
        size = size or op.size
        if op.type == x86.X86_OP_REG:
            r = self.i.reg_name(op.reg)
            if r in REG32: return '%s = %s;' % (r, value)
            if r in REG16: return '%s = (%s & 0xFFFF0000u) | ((%s) & 0xFFFFu);' % (REG16[r], REG16[r], value)
            if r in REG8L: return '%s = (%s & 0xFFFFFF00u) | ((%s) & 0xFFu);' % (REG8L[r], REG8L[r], value)
            if r in REG8H: return '%s = (%s & 0xFFFF00FFu) | (((%s) & 0xFFu) << 8);' % (REG8H[r], REG8H[r], value)
            raise SystemExit('register %s at %x' % (r, self.i.address))
        a = self.addr(op)
        return {1: 'S8%s(%s, %s);', 2: 'S16%s(%s, %s);', 4: 'S32%s(%s, %s);'}[size] % (self.own(op), a, value)

    def flags(self, res, size, kind, a=None, b=None):
        bits = size * 8
        mask = '0x%Xu' % ((1 << bits) - 1)
        sign = '0x%Xu' % (1 << (bits - 1))
        out = ['{ uint32_t r_ = (uint32_t)(%s) & %s;' % (res, mask),
               'zf = r_ == 0; sf = (r_ & %s) != 0; pf = PARITY8(r_);' % sign]
        if kind == 'sub':
            out.append('cf = ((%s) & %s) < ((%s) & %s); of = ((((%s) ^ (%s)) & ((%s) ^ r_)) & %s) != 0;'
                       % (a, mask, b, mask, a, b, a, sign))
        elif kind == 'add':
            out.append('cf = r_ < ((%s) & %s); of = (((~((%s) ^ (%s))) & ((%s) ^ r_)) & %s) != 0;'
                       % (a, mask, a, b, a, sign))
        elif kind == 'logic':
            out.append('cf = 0; of = 0;')
        elif kind in ('inc', 'dec'):   # CF unchanged
            out.append('of = r_ == %s;' % (sign if kind == 'inc' else '0x%Xu' % ((1 << (bits - 1)) - 1)))
        elif kind == 'shl':     # OF: as for a shift by one (undefined for more)
            out.append('of = ((r_ >> 31) & 1u) != (uint32_t)cf;')
        elif kind == 'shr':
            out.append('of = (int)(((r_ << 1) ^ r_) >> 31);')
        elif kind == 'sar':
            out.append('of = 0;')
        out.append('}')
        return ' '.join(out)

    # ---- x87 ------------------------------------------------------------
    def st(self, d, i): return 'f%d' % (d - 1 - i)

    def fsrc(self, op, d):
        if op.type == x86.X86_OP_REG:
            r = self.i.reg_name(op.reg)
            return self.st(d, int(r[3]))
        a = self.addr(op)
        if op.size == 4: return '(double)LF%s(%s)' % (self.own(op), a)
        if op.size == 8: return 'LD%s(%s)' % (self.own(op), a)
        raise SystemExit('x87 operand size %d at %x' % (op.size, self.i.address))

    def fp(self, i, d):
        m, ops = i.mnemonic, i.operands
        st = lambda k: self.st(d, k)
        arith = {'fadd': '%s + %s', 'fsub': '%s - %s', 'fmul': '%s * %s', 'fdiv': '%s / %s',
                 'fsubr': '%s - %s', 'fdivr': '%s / %s'}
        # the transcendentals as the generated code has them
        if m == 'fsqrt': return '%s = PC(sqrt(%s));' % (st(0), st(0))
        if m == 'fsin': return '%s = sin(%s);' % (st(0), st(0))
        if m == 'fcos': return '%s = cos(%s);' % (st(0), st(0))
        if m == 'frndint': return '%s = recomp_frndint(%s, g_fp_control_word);' % (st(0), st(0))
        if m == 'fptan': return '%s = tan(%s); f%d = 1.0;' % (st(0), st(0), d)
        if m == 'fsincos': return '{ double a_ = %s; %s = sin(a_); f%d = cos(a_); }' % (st(0), st(0), d)
        if m == 'fpatan': return '%s = atan2(%s, %s);' % (st(1), st(1), st(0))
        if m == 'fld1': return 'f%d = 1.0;' % d
        if m == 'fldz': return 'f%d = 0.0;' % d
        if m == 'fchs': return '%s = -%s;' % (st(0), st(0))
        if m == 'fabs': return '%s = fabs(%s);' % (st(0), st(0))
        if m == 'fild':
            a = self.addr(ops[0])
            cast = {2: '(int16_t)L16%s(%s)', 4: '(int32_t)L32%s(%s)', 8: 'LI64%s(%s)'}[ops[0].size] % (self.own(ops[0]), a)
            return 'f%d = (double)%s;' % (d, cast)
        if m in ('fist', 'fistp'):
            a, bits = self.addr(ops[0]), ops[0].size * 8
            store = {2: 'S16', 4: 'S32', 8: 'SI64'}[ops[0].size] + self.own(ops[0])
            cast = '(int64_t)' if bits == 64 else '(uint32_t)(int32_t)'
            return '%s(%s, %srecomp_fist(%s, g_fp_control_word, %d));' % (store, a, cast, st(0), bits)
        if m in ('fld',):
            if ops[0].type == x86.X86_OP_REG:
                return 'f%d = %s;' % (d, st(int(i.reg_name(ops[0].reg)[3])))
            return 'f%d = %s;' % (d, self.fsrc(ops[0], d))
        if m in ('fst', 'fstp'):
            op = ops[0]
            if op.type == x86.X86_OP_REG:
                k = int(i.reg_name(op.reg)[3])
                return '%s = %s;' % (st(k), st(0)) if k else ';'
            a = self.addr(op)
            if op.size == 4: return 'SF%s(%s, (float)%s);' % (self.own(op), a, st(0))
            if op.size == 8: return 'SD%s(%s, %s);' % (self.own(op), a, st(0))
        if m == 'fxch':
            # capstone lists fxch's operands as st(0), st(i): the last is the other one
            k = int(i.reg_name(ops[-1].reg)[3]) if ops else 1
            return '{ double t_ = %s; %s = %s; %s = t_; }' % (st(0), st(0), st(k), st(k))
        if m in arith:
            rev = m in ('fsubr', 'fdivr')
            op = arith[m]
            if len(ops) == 2:   # st(i), st(0): into st(i)
                k = int(i.reg_name(ops[0].reg)[3])
                x, y = st(k), st(0)
                expr = op % ((y, x) if rev else (x, y))
                return '%s = PC(%s);' % (x, expr)
            if ops[0].type == x86.X86_OP_REG and i.bytes[0] != 0xD8:
                # DC /r register forms write st(i) and swap sub/subr, div/divr.
                raise SystemExit('x87 register form %02X at %x' % (i.bytes[0], i.address))
            src = self.fsrc(ops[0], d)
            expr = op % ((src, st(0)) if rev else (st(0), src))
            return '%s = PC(%s);' % (st(0), expr)
        if m in ('fiadd', 'fisub', 'fimul', 'fidiv', 'fisubr', 'fidivr'):
            src = {2: '(double)(int16_t)L16%s(%s)', 4: '(double)(int32_t)L32%s(%s)'}[ops[0].size] % (self.own(ops[0]), self.addr(ops[0]))
            m = 'f' + m[2:]
            return '%s = PC(%s);' % (st(0), arith[m] % ((src, st(0)) if m in ('fsubr', 'fdivr') else (st(0), src)))
        if m in ('faddp', 'fsubp', 'fmulp', 'fdivp', 'fsubrp', 'fdivrp'):
            k = int(i.reg_name(ops[0].reg)[3]) if ops else 1
            x, y = st(k), st(0)
            expr = {'faddp': (x, '+', y), 'fsubp': (x, '-', y), 'fmulp': (x, '*', y), 'fdivp': (x, '/', y),
                    'fsubrp': (y, '-', x), 'fdivrp': (y, '/', x)}[m]
            return '%s = PC(%s %s %s);' % (x, expr[0], expr[1], expr[2])
        if m in ('fcom', 'fcomp', 'fucom', 'fucomp'):
            src = self.fsrc(ops[0], d) if ops else st(1)
            return 'fcc = FCMP_CC(%s, %s);' % (st(0), src)
        if m in ('fcompp', 'fucompp'):
            return 'fcc = FCMP_CC(%s, %s);' % (st(0), st(1))
        if m == 'fnstsw':
            return 'eax = (eax & 0xFFFF0000u) | (uint32_t)(uint16_t)((((uint32_t)(top0 - %d) & 7u) << 11) | fcc);' % d
        raise SystemExit('x87 %s at %x' % (i.op_str and m + ' ' + i.op_str or m, i.address))

    # ---- calls and exits -------------------------------------------------
    def sync_out(self, d, final=False):
        s = 'g_eax = eax; g_ecx = ecx; g_edx = edx; g_ebx = ebx; g_esi = esi; g_edi = edi; g_esp = esp; '
        if self.frame and not final: s += 'g_ebp = ebp; g_seh_ebp = ebp; '
        for k in range(d):
            s += 'g_fp_stack[(top0 - 1 - %d) & 7] = f%d; ' % (k, k)
        s += 'g_fp_top = (top0 - %d) & 7; g_fp_cc = fcc;' % d
        return s

    def sync_in(self, d):
        s = 'eax = g_eax; ecx = g_ecx; edx = g_edx; ebx = g_ebx; esi = g_esi; edi = g_edi; esp = g_esp; '
        s += 'top0 = (g_fp_top + %d) & 7; ' % d
        for k in range(d):
            s += 'f%d = g_fp_stack[(top0 - 1 - %d) & 7]; ' % (k, k)
        s += 'pc24 = !(g_fp_control_word & 0x300u); fcc = g_fp_cc;'
        return s

    # Into another function for good, as the generated code does it: that one
    # pops the return address.
    def tail(self, d, t):
        self.calls.add(t)
        return '{ %s g_seh_ebp = ebp; sub_%08X(); return; }' % (self.sync_out(d, True), t)

    # ---- one instruction ------------------------------------------------
    def emit(self, i, d):
        self.i = i
        m, ops = i.mnemonic, i.operands
        if m.startswith('f'): return self.fp(i, d)
        if m == 'nop': return ';'
        if m == 'mov': return self.write(ops[0], self.read(ops[1], ops[0].size))
        if m == 'lea': return self.write(ops[0], self.addr(ops[1]))
        if m == 'push':
            return '{ uint32_t v_ = %s; esp -= 4; S32%s(esp, v_); }' % (self.read(ops[0], 4), '_' if self.shared else '')
        if m == 'pop':
            return '{ uint32_t v_ = L32%s(esp); esp += 4; %s }' % ('_' if self.shared else '', self.write(ops[0], 'v_'))
        if m == 'leave':
            return 'esp = ebp; { uint32_t v_ = L32%s(esp); esp += 4; ebp = v_; }' % ('_' if self.shared else '')
        if m in ('sbb', 'adc'):
            size = ops[0].size
            mask, sign, op = '0x%Xu' % ((1 << size * 8) - 1), '0x%Xu' % (1 << (size * 8 - 1)), '-' if m == 'sbb' else '+'
            of = '((a_ ^ b_) & (a_ ^ r_) & %s) != 0' if m == 'sbb' else '(~(a_ ^ b_) & (a_ ^ r_) & %s) != 0'
            return ('{ uint32_t a_ = %s, b_ = %s, r_; uint64_t t_ = (uint64_t)a_ %s b_ %s (uint64_t)(cf != 0); r_ = (uint32_t)t_ & %s; '
                    'cf = (int)((t_ >> %d) & 1); zf = r_ == 0; sf = (r_ & %s) != 0; pf = PARITY8(r_); of = %s; %s }'
                    % (self.read(ops[0]), self.read(ops[1], size), op, op, mask, size * 8, sign, of % sign,
                       self.write(ops[0], 'r_')))
        if m == 'xchg' and all(o.type == x86.X86_OP_REG for o in ops):
            return '{ uint32_t a_ = %s, b_ = %s; %s %s }' % (self.read(ops[0]), self.read(ops[1]),
                                                              self.write(ops[0], 'b_'), self.write(ops[1], 'a_'))
        if m in ('add', 'sub', 'cmp', 'and', 'or', 'xor', 'test'):
            size = ops[0].size
            a, b = self.read(ops[0]), self.read(ops[1], size)
            op = {'add': '+', 'sub': '-', 'cmp': '-', 'and': '&', 'or': '|', 'xor': '^', 'test': '&'}[m]
            kind = 'add' if m == 'add' else 'sub' if m in ('sub', 'cmp') else 'logic'
            res = '(uint32_t)(%s %s %s)' % (a, op, b)
            if m in ('xor',) and ops[0].type == x86.X86_OP_REG and ops[1].type == x86.X86_OP_REG \
                    and ops[0].reg == ops[1].reg:
                return self.write(ops[0], '0') + ' zf = 1; sf = 0; pf = 1; cf = 0; of = 0;'
            out = '{ uint32_t a_ = %s, b_ = %s; %s ' % (a, b, self.flags('a_ %s b_' % op, size, kind, 'a_', 'b_'))
            if m not in ('cmp', 'test'): out += self.write(ops[0], 'a_ %s b_' % op)
            return out + ' }'
        if m in ('inc', 'dec'):
            size = ops[0].size
            op = '+' if m == 'inc' else '-'
            return '{ uint32_t a_ = %s; %s %s }' % (self.read(ops[0]), self.flags('a_ %s 1u' % op, size, m),
                                                     self.write(ops[0], 'a_ %s 1u' % op))
        if m in ('shl', 'sar', 'shr'):
            size = ops[0].size
            cnt = ('(%s & 31u)' % self.read(ops[1], 1)) if ops[1].type != x86.X86_OP_IMM else '%du' % (ops[1].imm & 31)
            a = self.read(ops[0])
            if size != 4:
                # a narrow one: shifted in 32 bits (sar: sign-extended first), the flags by its own width
                bits = size * 8
                if m == 'sar': a = '(uint32_t)(int32_t)(int%d_t)%s' % (bits, a)
                v = {'shl': 'a_ << n_', 'shr': 'a_ >> n_', 'sar': '(uint32_t)((int32_t)a_ >> n_)'}[m]
                c = '(uint32_t)(((uint64_t)a_ << n_) >> %d) & 1u' % bits if m == 'shl' else \
                    '((uint32_t)((int32_t)a_ >> (n_ - 1u))) & 1u' if m == 'sar' else '(a_ >> (n_ - 1u)) & 1u'
                top = {'shl': 'sf != cf', 'shr': '(int)((v_ >> %d) & 1u) ^ sf' % (bits - 2), 'sar': '0'}[m]
                return ('{ uint32_t a_ = %s, n_ = %s; if (n_) { uint32_t v_ = %s; cf = (int)(%s); %s of = %s; %s } }'
                        % (a, cnt, v, c, self.flags('v_', size, 'none'), top, self.write(ops[0], 'v_')))
            if m == 'shl': v, c = 'a_ << n_', '(a_ >> (32u - n_)) & 1u'
            elif m == 'shr': v, c = 'a_ >> n_', '(a_ >> (n_ - 1u)) & 1u'
            else: v, c = '(uint32_t)((int32_t)a_ >> n_)', '((uint32_t)((int32_t)a_ >> (n_ - 1u))) & 1u'
            return ('{ uint32_t a_ = %s, n_ = %s; if (n_) { uint32_t v_ = %s; cf = (int)(%s); %s %s } }'
                    % (a, cnt, v, c, self.flags('v_', 4, m), self.write(ops[0], 'v_')))
        if m in ('imul', 'mul') and len(ops) == 1:
            assert ops[0].size == 4, i
            if m == 'imul':
                return ('{ int64_t p_ = (int64_t)(int32_t)eax * (int32_t)%s; eax = (uint32_t)p_; '
                        'edx = (uint32_t)((uint64_t)p_ >> 32); cf = of = p_ != (int64_t)(int32_t)eax; }' % self.read(ops[0]))
            return ('{ uint64_t p_ = (uint64_t)eax * %s; eax = (uint32_t)p_; edx = (uint32_t)(p_ >> 32); '
                    'cf = of = edx != 0; }' % self.read(ops[0]))
        if m in ('idiv', 'div'):
            assert ops[0].size == 4, i
            if m == 'idiv':
                return ('{ int64_t n_ = (int64_t)(((uint64_t)edx << 32) | eax); int32_t d_ = (int32_t)%s; '
                        'eax = (uint32_t)(int32_t)(n_ / d_); edx = (uint32_t)(int32_t)(n_ %% d_); }' % self.read(ops[0]))
            return ('{ uint64_t n_ = ((uint64_t)edx << 32) | eax; uint32_t d_ = %s; '
                    'eax = (uint32_t)(n_ / d_); edx = (uint32_t)(n_ %% d_); }' % self.read(ops[0]))
        if m == 'imul':
            if len(ops) == 2:
                return self.write(ops[0], '(uint32_t)((int32_t)%s * (int32_t)%s)' % (self.read(ops[0]), self.read(ops[1])))
            return self.write(ops[0], '(uint32_t)((int32_t)%s * (int32_t)%s)' % (self.read(ops[1]), self.read(ops[2], 4)))
        if m == 'cdq': return 'edx = ((int32_t)eax < 0) ? 0xFFFFFFFFu : 0u;'
        if m in ('movsx', 'movzx'):
            v = self.read(ops[1])
            if m == 'movsx': v = '(uint32_t)(int32_t)(%s)%s' % ({1: 'int8_t', 2: 'int16_t'}[ops[1].size], v)
            return self.write(ops[0], v)
        if m in ('neg', 'not'):
            size = ops[0].size
            if m == 'not': return '{ uint32_t a_ = %s; %s }' % (self.read(ops[0]), self.write(ops[0], '~a_'))
            return ('{ uint32_t a_ = 0u, b_ = %s; %s %s cf = (b_ & 0x%Xu) != 0; }'
                    % (self.read(ops[0]), self.flags('a_ - b_', size, 'sub', 'a_', 'b_'), self.write(ops[0], 'a_ - b_'),
                       (1 << (size * 8)) - 1))
        if m == 'rep movsd' or (m == 'rep' and 'movsd' in i.op_str) or (m == 'movsd' and i.prefix[0] == 0xF3):
            return ('{ int32_t s_ = g_df ? -4 : 4; for (; ecx; ecx--) { S32N(edi, L32(esi)); esi += (uint32_t)s_; '
                    'edi += (uint32_t)s_; } }')
        if m == 'rep movsb' or (m == 'rep' and 'movsb' in i.op_str) or (m == 'movsb' and i.prefix[0] == 0xF3):
            return ('{ int32_t s_ = g_df ? -1 : 1; for (; ecx; ecx--) { S8N(edi, L8(esi)); esi += (uint32_t)s_; '
                    'edi += (uint32_t)s_; } }')
        if m in ('movsd', 'movsw', 'movsb') and not i.prefix[0] and i.opcode[0] in (0xA4, 0xA5):
            k = {'movsd': 4, 'movsw': 2, 'movsb': 1}[m]
            return ('{ int32_t s_ = g_df ? -%d : %d; S%dN(edi, L%d(esi)); esi += (uint32_t)s_; edi += (uint32_t)s_; }'
                    % (k, k, k * 8, k * 8))
        if m.startswith('set') and 'j' + m[3:] in JCC:
            return self.write(ops[0], '(%s) ? 1u : 0u' % JCC['j' + m[3:]])
        if self.leaves(i): return (m in JCC and 'if (%s) ' % JCC[m] or '') + self.tail(d, self.leaves(i))
        if m in JCC: return 'if (%s) goto L_%X;' % (JCC[m], self.ins[self.target(i)].address)
        if m == 'jmp' and self.is_switch(i):
            reg, targets = self.switches[self.at[i.address]]
            cases = ' '.join('case %d: goto L_%X;' % (n, t) for n, t in enumerate(targets))
            return 'switch (%s) { %s default: goto L_%X; }' % (reg, cases, targets[0])
        if self.tail_icall(i):
            return '{ uint32_t t_ = %s; %s g_seh_ebp = ebp; nl_itail(t_); return; }' % (self.read(ops[0], 4), self.sync_out(d, True))
        if m == 'jmp': return 'goto L_%X;' % self.ins[self.target(i)].address
        if m == 'call':
            op = ops[0]
            if op.type != x86.X86_OP_IMM:
                # the target is read before the return address goes on the stack (it may be esp-relative)
                d2 = d + self.call_delta(i)
                return ('{ uint32_t t_ = %s, s_ = esp; esp -= 4; S32(esp, 0x%Xu); %s nl_icall(t_, s_, 0x%Xu); %s }'
                        % (self.read(op, 4), i.address + i.size, self.sync_out(d), i.address, self.sync_in(d2)))
            t = op.imm & 0xFFFFFFFF
            self.calls.add(t)
            d2 = d + self.call_delta(i)
            return ('esp -= 4; S32(esp, 0x%Xu); %s sub_%08X(); %s'
                    % (i.address + i.size, self.sync_out(d), t, self.sync_in(d2)))
        if m == 'ret':
            n = ops[0].imm if ops else 0
            # A float result is left in st(0): written back to the shared x87
            # stack like the live slots at a call (sync_out).
            return "esp += %du; %s return;" % (4 + n, self.sync_out(d, True))
        # Scalar SSE, on the shared XMM registers (g_xmmN) as the generated code
        # keeps them, with its helpers (XMM_RSQRT/XMM_RCP are exact, not the
        # host's approximations).
        if m == 'movss':
            dst, src = ops
            if dst.type == x86.X86_OP_REG and src.type == x86.X86_OP_MEM:
                return 'g_%s = XMM_SCALAR(LF(%s));' % (i.reg_name(dst.reg), self.addr(src))
            if dst.type == x86.X86_OP_MEM and src.type == x86.X86_OP_REG:
                return 'SF(%s, g_%s.f[0]);' % (self.addr(dst), i.reg_name(src.reg))
        if m in ('rsqrtps', 'rcpps') and all(o.type == x86.X86_OP_REG for o in ops):
            return 'g_%s = %s(g_%s, g_%s);' % (i.reg_name(ops[0].reg), 'XMM_RSQRT' if m == 'rsqrtps' else 'XMM_RCP',
                                               i.reg_name(ops[0].reg), i.reg_name(ops[1].reg))
        if m in ('stosd', 'stosw', 'stosb') and not i.prefix[0]:   # one
            k = {'stosd': 4, 'stosw': 2, 'stosb': 1}[m]
            return '{ S%dN(edi, eax); edi += g_df ? (uint32_t)-%d : %du; }' % (k * 8, k, k)
        if m == 'rep stosd' or (m == 'rep' and 'stosd' in i.op_str) or m == 'stosd':
            return '{ int32_t s_ = g_df ? -4 : 4; for (; ecx; ecx--) { S32N(edi, eax); edi += (uint32_t)s_; } }'
        if m == 'rep stosb' or (m == 'rep' and 'stosb' in i.op_str) or m == 'stosb':
            return '{ int32_t s_ = g_df ? -1 : 1; for (; ecx; ecx--) { S8N(edi, eax & 0xFFu); edi += (uint32_t)s_; } }'
        raise SystemExit('unknown %s %s at %x' % (m, i.op_str, i.address))

    def run(self):
        depth = self.depths()
        targets = set()
        for k, i in enumerate(self.ins):
            if i.mnemonic == 'jmp' and self.is_switch(i):
                targets.update(self.switch(k))
            elif (i.mnemonic in JCC or i.mnemonic == 'jmp') and not self.leaves(i) and not self.tail_icall(i):
                targets.add(self.ins[self.target(i)].address)
        maxd = max(depth.values()) + max([0] + list(self.deltas.values()))
        last = self.ins[-1]
        falls = len(self.ins) - 1 in depth and last.mnemonic not in ('ret', 'jmp')
        body = []
        for k, i in enumerate(self.ins):
            if k not in depth: continue   # unreachable (padding)
            if i.address in targets: body.append('L_%X: ;' % i.address)
            if i.address in self.trace:
                d = depth[k]
                body.append('    lift_trace(0x%Xu, eax, ecx, edx, ebx, esi, edi, esp, %s, (int)((top0 - %d) & 7));'
                            % (i.address, 'f%d' % (d - 1) if d else 'g_fp_stack[top0 & 7]', d))
            body.append('    %s /* %08x %s %s [x87 %d] */' % (self.emit(i, depth[k]), i.address, i.mnemonic, i.op_str, depth[k]))
        if falls:
            body.append('    %s /* runs on */' % self.tail(depth[len(self.ins) - 1] + self.fp_effect(last), last.address + last.size))
        head = ['/* %s: lifted from guest 0x%08X-0x%08X by tools/x86_lift.py -- regenerate, do not edit. */'
                % (self.name, self.start, self.end)]
        if self.ordered: head.append('#define NL_ORDERED 1   /* --ordered: guest accesses in program order */')
        if self.shared: head.append('#define NL_SHARED 1   /* --shared: guest accesses in program order, but for its own stack */')
        head.append('#include "native/native_lift.h"')
        if self.trace:
            head.append('void lift_trace(uint32_t at, uint32_t a, uint32_t c, uint32_t d, uint32_t b, uint32_t s, '
                        'uint32_t i, uint32_t sp, double top, int fp_top);')
            head.append('void lift_store(uint32_t address, uint32_t value);')
            head.append('static void S32T(uint32_t a, uint32_t v) { S32(a, v); lift_store(a, v); }')
            head.append('static void S16T(uint32_t a, uint32_t v) { S16(a, v); lift_store(a, v & 0xFFFFu); }')
            head.append('static void S8T(uint32_t a, uint32_t v) { S8(a, v); lift_store(a, v & 0xFFu); }')
            head.append('static void SFT(uint32_t a, float v) { SF(a, v); lift_store(a, L32(a)); }')
            head.append('#define S32 S32T')
            head.append('#define S16 S16T')
            head.append('#define S8 S8T')
            head.append('#define SF SFT')
        for t in sorted(self.calls): head.append('extern void sub_%08X(void);' % t)
        head.append('void %s(void)\n{' % self.name)
        head.append('    uint32_t eax, ecx, edx, ebx, esi, edi, esp, ebp = %s, top0;'
                    % ('g_ebp' if self.frame or self.ins[0].op_str == 'ebp' and self.ins[0].mnemonic == 'push' else 'g_seh_ebp'))
        head.append('    int zf = 0, sf = 0, cf = 0, of = 0, pf = 0, pc24;')
        head.append('    uint16_t fcc;')
        head.append('    double ' + ', '.join('f%d = 0' % k for k in range(max(1, min(8, maxd + 1)))) + ';')
        head.append('    ' + self.sync_in(self.entry))
        head.append('    (void)ebp; (void)of; (void)sf; (void)pf; (void)cf; (void)zf;')
        return '\n'.join(head + body + ['}', ''])

def main():
    xbe, start, end, name, out = sys.argv[1:6]
    deltas, trace, ordered, shared, entry = {}, [], False, False, 0
    for a in sys.argv[6:]:
        if a == '--ordered':
            ordered = True
            continue
        if a == '--shared':
            shared = True
            continue
        if a.startswith('--entry='):
            entry = int(a[8:])
            continue
        if a.startswith('--trace='):
            trace = [int(x, 16) for x in open(a[8:]).read().split()]
            continue
        k, v = a.split('=')
        deltas[int(k, 16)] = int(v)
    lift = Lift(load_xbe(xbe), int(start, 16), int(end, 16), name, deltas, trace, ordered, shared, entry)
    text = lift.run()
    open(out, 'w', newline='\n').write(text)
    print('%s: %d instructions, calls %s' % (name, len(lift.ins), ' '.join('%X' % c for c in sorted(lift.calls))))

if __name__ == '__main__':
    main()
