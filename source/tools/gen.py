"""Generate C for a whole NSO module.

Usage: gen.py <name> <nso> <base> <outdir> [--hle hle_symbols.txt] [--chunk N] [--simd asm|c]

--simd: FP/SIMD/CRC32 as AArch64 inline asm (default on arm64 hosts) or portable C (default elsewhere).
"""
import argparse
import bisect
import os
import platform
import re
import struct
import sys
import time
from collections import Counter

import unicorn as uc
from unicorn import arm64_const as A

from analyze import eh_frame_functions
from lifter import Insn, Lifter, Unsupported, bits, emit_asm_batch, hx, sext
from nso import Nso, R_AARCH64_RELATIVE

SCRATCH_MEM = 0x7300000000


def sext26(w):
    v = w & 0x03FFFFFF
    return v - 0x04000000 if v & 0x02000000 else v


def fname(a):
    return f'f_{a:x}'


def sanitize(sym):
    return 'hle_' + re.sub(r'[^A-Za-z0-9_]', '_', sym)


class Module:
    def __init__(self, name, path, base, simd='asm'):
        self.name = name
        self.nso = Nso(path)
        self.base = base
        n = self.nso
        self.lo = base + n.text[0]
        self.hi = base + n.text[0] + n.text[1]
        self.words = struct.unpack(f'<{n.text[1] // 4}I', bytes(n.image[n.text[0]:n.text[0] + n.text[1]]))
        self.lifter = Lifter(base, simd)
        self.cache = {}
        self.stats = Counter()
        self.mu = None
        self.static_tables = True  # (jump tables read from the image when the emulation fails: _jump_table_static)
        # functions whose generated text a d3_gen_patch change anchors on as it was with the fallback (main+0x361870: the
        # main menu button handler, P7 - its anchor uses a label only the all-instruction fallback made)
        self.no_static_tables = {0x361870}
        self.unconfirmed = set()  # br sites whose table only the emulation resolved

    def in_text(self, a):
        return self.lo <= a < self.hi and a % 4 == 0

    def word(self, a):
        return self.words[(a - self.lo) // 4]

    def lift(self, a):
        ins = self.cache.get(a)
        if ins is None:
            try:
                ins = self.lifter.lift(self.word(a), a)
            except Unsupported as e:
                self.stats['unsupported'] += 1
                ins = Insn('trap', f'rt_udf(c, {hx(a)}); /* {e} */')
            self.cache[a] = ins
        return ins

    def boundaries(self):
        n, b = self.nso, self.base
        starts = set()
        for a in eh_frame_functions(n):
            starts.add(b + a)
        for name, info, shndx, value, size in n.syms:
            if shndx and (info & 0xF) == 2:
                starts.add(b + value)
        for off, typ, sym, add in n.relocs:
            if typ == R_AARCH64_RELATIVE:
                starts.add(b + add)
        starts = sorted(a for a in starts if self.in_text(a))
        return starts

    # ------------------------------------------------------------ jump tables

    def emu(self):
        if self.mu is None:
            mu = uc.Uc(uc.UC_ARCH_ARM64, uc.UC_MODE_ARM)
            n = self.nso
            mu.mem_map(self.base, len(n.image))
            mu.mem_write(self.base, bytes(n.image))
            mu.mem_map(SCRATCH_MEM, 0x100000)
            mu.reg_write(A.UC_ARM64_REG_CPACR_EL1, 0x300000)
            self.mu = mu
        return self.mu

    def jump_table(self, br_pc, entry, end):
        """Resolve `br xN` targets from a bounds-checked jump table, or None."""
        r = self._jump_table_fallthrough(br_pc, entry, end)
        if r is None:
            r = self._jump_table_taken(br_pc, entry, end)
        # The table read from the image wins: the emulation can miss an index recomputed after the bound check (sdk
        # main+0x451654: ubfx x8, x28 again -> every index gave the same single target, 1 case of 5). A table only the
        # emulation resolved is unconfirmed: its function keeps the all-instruction fallback (emit_function).
        st = self._jump_table_static(br_pc, entry, end) if self.static_tables else None
        if st is not None:
            self.stats['jumptables_static' if r is None else
                       'jumptables_confirmed' if r == st else 'jumptables_emulation_wrong'] += 1
            return st
        if r is not None:
            self.unconfirmed.add(br_pc)
            self.stats['jumptables_unconfirmed'] += 1
        return r

    def _jump_table_static(self, br_pc, entry, end):
        """The common table shape read straight from the image, for tables the emulation trips over (stores to the
        stack, a loop around the lookup, a long window): `cmp wI, #N; b.hi/b.hs ...; [mov copies of wI];
        adrp xB / add xB, xB, #lo; [mov xB2, xB]; ldrsw xL, [xB, xI, lsl #2]; add xT, xL, xB|xB2; br xT`
        (work/install_speed). The bound may also be reached by a branch (cbz between cmp and b.hi, or a b.hi that only
        a cbz jumps to), and the base may be set once far up the function."""
        if entry - self.base in self.no_static_tables:
            return None
        plain = lambda a: self.lift(a).kind in ('op', 'asm')
        is_cb = lambda w: (w & 0x7E000000) in (0x34000000, 0x36000000)  # cbz/cbnz/tbz/tbnz: no flags
        rt = bits(self.word(br_pc), 5, 5)
        add_at = ldr_at = None
        a = br_pc - 4
        while a >= entry and br_pc - a <= 4 * 16:  # add xT, xL, xB (64-bit, no shift)
            w = self.word(a)
            if not plain(a):
                return None
            if (w & 31) == rt:
                if (w & 0xFF20FC00) != 0x8B000000:
                    return None
                add_at = a
                break
            a -= 4
        if add_at is None:
            return None
        w = self.word(add_at)
        pair = (bits(w, 5, 5), bits(w, 16, 5))
        a = add_at - 4
        lr = br = ir = None
        while a >= entry and add_at - a <= 4 * 16:  # ldrsw xL, [xB, xI, lsl #2] (LSL / UXTW / SXTW, scaled)
            w = self.word(a)
            if not plain(a):
                return None
            if (w & 31) in pair:
                if (w & 0xFFE00C00) != 0xB8A00800 or not bits(w, 12, 1) or bits(w, 13, 3) not in (2, 3, 6):
                    return None
                lr, br, ir = w & 31, bits(w, 5, 5), bits(w, 16, 5)
                ldr_at = a
                break
            a -= 4
        if ldr_at is None or lr not in pair or ir == br or br == lr and pair[0] == pair[1]:
            return None
        other = pair[0] if pair[1] == lr else pair[1]
        if other != br:  # the add uses a copy of the base: mov xO, xB after the base is set, nothing else writes xO
            ok = False
            a = ldr_at - 4
            while a >= entry and ldr_at - a <= 4 * 16:
                w = self.word(a)
                if (w & 31) == other:
                    ok = (w & 0xFFE0FFE0) == 0xAA0003E0 and bits(w, 16, 5) == br and plain(a)
                    break
                a -= 4
            if not ok:
                return None
            for a2 in range(a + 4, add_at, 4):
                if (self.word(a2) & 31) == other:
                    return None
        base = None
        a = ldr_at - 4
        while a >= entry:  # the base: the closest write of xB is add #lo after adrp
            w = self.word(a)
            if (w & 31) == br and plain(a) and not ((w & 0x3B000000) == 0x39000000 and not bits(w, 22, 1)):
                if (w & 0xFF800000) != 0x91000000 or bits(w, 5, 5) != br:
                    return None
                lo = bits(w, 10, 12) << (12 if bits(w, 22, 1) else 0)
                a2 = a - 4
                while a2 >= entry and a - a2 <= 4 * 16:
                    w2 = self.word(a2)
                    if (w2 & 31) == br:
                        if (w2 & 0x9F000000) != 0x90000000:
                            return None
                        imm = (bits(w2, 29, 2) | bits(w2, 5, 19) << 2)
                        imm = imm - (1 << 21) if imm & (1 << 20) else imm
                        base = (a2 & ~0xFFF) + (imm << 12) + lo
                        break
                    a2 -= 4
                if base is not None and ldr_at - a > 4 * 64:
                    # far up the function: only if nothing else in the whole function writes xB (a callee-saved
                    # register holding the table address for the whole function)
                    for a3 in range(entry, end, 4):
                        w3 = self.word(a3)
                        if a3 in (a, a2) or (w3 & 31) != br:
                            continue
                        if (w3 & 0x3B000000) == 0x39000000 and not bits(w3, 22, 1):
                            continue  # (a store of xB)
                        if (w3 & 0x7FC00000) in (0x29000000, 0x29800000, 0x28800000) or is_cb(w3) or \
                                (w3 & 0xFF000010) == 0x54000000 or (w3 & 0x7F800000) == 0x71000000 and (w3 & 31) == 31:
                            continue  # (stp of xB, branches, cmp)
                        return None
                break
            a -= 4
        if base is None:
            return None

        def bound_before(at, limit):
            """cmp wC, #N closest before `at` with only moves / loads / stores / cb* between: (cmp address)"""
            a = at - 4
            while a >= entry and at - a <= limit:
                w = self.word(a)
                if (w & 0x7F80001F) == 0x7100001F and not bits(w, 22, 1):
                    return a
                if not ((w & 0x7FE0FFE0) == 0x2A0003E0 or (w & 0x0A000000) == 0x08000000 or
                        (w & 0x7F000000) in (0x11000000, 0x51000000) or is_cb(w)):
                    return None
                a -= 4
            return None
        guard = None
        a = ldr_at - 4
        while a >= entry and ldr_at - a <= 4 * 16:  # the bound: b.hi / b.hs
            w = self.word(a)
            if (w & 0xFF000010) == 0x54000000 and bits(w, 0, 4) in (8, 2):
                guard = a
                break
            if not plain(a):
                return None
            a -= 4
        if guard is None:
            return None
        cmps = []
        pw = self.word(guard - 4)
        if self.lift(guard - 4).kind in ('b', 'br', 'ret'):  # only reached by branches: each must come from a cmp
            for a in range(entry, end, 4):
                w = self.word(a)
                if is_cb(w):
                    t = a + sext(bits(w, 5, 19 if (w & 0x7E000000) == 0x34000000 else 14),
                                 19 if (w & 0x7E000000) == 0x34000000 else 14) * 4
                elif (w & 0xFC000000) == 0x14000000 or (w & 0xFF000010) == 0x54000000:
                    if (w & 0xFC000000) == 0x14000000:
                        t = a + sext(bits(w, 0, 26), 26) * 4
                    else:
                        t = a + sext(bits(w, 5, 19), 19) * 4
                    if t == guard:
                        return None  # (b / b.cond into the bound: flags from somewhere else)
                    continue
                else:
                    continue
                if t == guard:
                    c = bound_before(a, 4 * 8)
                    if c is None:
                        return None
                    cmps.append((c, a))
            if not cmps:
                return None
        else:
            c = bound_before(guard, 4 * 8)
            if c is None:
                return None
            cmps.append((c, guard - 4))
        bounds = {(bits(self.word(c), 5, 5), bits(self.word(c), 10, 12)) for c, _ in cmps}
        if len(bounds) != 1:
            return None
        cr, limit = bounds.pop()
        count = limit + 1 if bits(self.word(guard), 0, 4) == 8 else limit
        if count < 2 or count > 4096:
            return None
        for cmp, src in cmps:  # the index: wC or a plain copy, written by nothing else on the way to the load
            path = list(range(cmp + 4, src + 4, 4)) + list(range(guard + 4, ldr_at, 4))  # (cmp..src, guard..ldr)
            # (copies: mov, or uxtw / sxtw - UBFM / SBFM #0, #31 - of a register holding the bounded value)
            copy = lambda w: (bits(w, 16, 5) if (w & 0x7FE0FFE0) == 0x2A0003E0 else
                              bits(w, 5, 5) if (w & 0x7F800000) in (0x53000000, 0x13000000) and
                              bits(w, 16, 6) == 0 and bits(w, 10, 6) == 31 else None)
            regs = {cr}
            for a in path:  # (in order: a register written by anything else stops holding the value)
                w = self.word(a)
                rd, c = w & 31, copy(w)
                if c is not None and c in regs:
                    regs.add(rd)
                elif rd in regs and not ((w & 0xFF000010) == 0x54000000 or is_cb(w) or
                                         (w & 0x3B000000) == 0x39000000 and not bits(w, 22, 1)):
                    regs.discard(rd)
            if ir not in regs:
                return None
            for a in path:
                w = self.word(a)
                if (w & 31) != ir:
                    continue
                c = copy(w)
                if c is not None and (c == cr or c in regs):
                    continue
                if (w & 0xFF000010) == 0x54000000 or is_cb(w) or \
                        (w & 0x3B000000) == 0x39000000 and not bits(w, 22, 1):
                    continue  # (b.cond / cb*: no write; str/strb/strh: their low bits are the stored register)
                return None
        off = base - self.base
        img = self.nso.image
        if off < 0 or off + 4 * count > len(img):
            return None
        targets = set()
        for k in range(count):
            e = struct.unpack_from('<i', img, off + 4 * k)[0]
            t = base + e
            if not (entry <= t < end) or t % 4:
                return None
            targets.add(t)
        return sorted(targets)

    def _index_regs(self, start, at, idx):
        """The index register plus registers holding the same value in start..at: sources it was
        copied/masked from, and copies of those (the table lookup sometimes recomputes the index
        from another copy after the bounds check)."""
        def copy_src(w):
            if (w & 0x7F800000) == 0x12000000:  # AND (imm)
                return bits(w, 5, 5)
            if (w & 0x7FE0FFE0) == 0x2A0003E0:  # MOV (ORR with zr)
                return bits(w, 16, 5)
            if (w & 0x7F800000) in (0x53000000, 0x13000000):  # UBFM/SBFM (uxtb, uxth, sxtw...)
                return bits(w, 5, 5)
            return None
        regs = {idx}
        changed = True
        while changed:
            changed = False
            for a in range(start, at, 4):
                w = self.word(a)
                rd, src = w & 31, copy_src(w)
                if src is None or src >= 31 or rd >= 31:
                    continue
                for x, y in ((rd, src), (src, rd)):
                    if x in regs and y not in regs:
                        regs.add(y)
                        changed = True
        return sorted(regs)

    def _set_index(self, mu, regs, i):
        for r in regs:
            mu.reg_write(A.UC_ARM64_REG_X0 + r if r < 29 else A.UC_ARM64_REG_X29, i)

    def _emulate_table(self, br_pc, entry, end, start, idx, count, set_at):
        """Run start..br for each index value (set at address set_at), collect targets."""
        mu = self.emu()
        rn = bits(self.word(br_pc), 5, 5)

        def step_to(frm, to):
            pc = frm
            for _ in range(64):
                if pc == to:
                    return True
                mu.emu_start(pc, 0, count=1)
                pc = mu.reg_read(A.UC_ARM64_REG_PC)
            return False

        targets = []
        try:
            for i in range(count):
                for r in range(29):
                    mu.reg_write(A.UC_ARM64_REG_X0 + r, SCRATCH_MEM + 0x80000)
                mu.reg_write(A.UC_ARM64_REG_SP, SCRATCH_MEM + 0x80000)
                a2 = entry
                while a2 < start:
                    w2 = self.word(a2)
                    if (w2 & 0x1F000000) == 0x10000000 or (w2 & 0xFF800000) == 0x91000000:
                        mu.emu_start(a2, 0, count=1)
                    a2 += 4
                if set_at != start and not step_to(start, set_at):
                    return None
                self._set_index(mu, [idx], i)
                if not step_to(set_at, br_pc):
                    return None
                t = mu.reg_read(A.UC_ARM64_REG_X0 + rn if rn < 29 else
                                (A.UC_ARM64_REG_X29 if rn == 29 else A.UC_ARM64_REG_X30))
                if not (entry <= t < end) or t % 4:
                    return None
                targets.append(t)
        except uc.UcError:
            return None
        return sorted(set(targets))

    def _jump_table_taken(self, br_pc, entry, end):
        """Form: cmp idx, #N ; b.ls/b.lo table ... table: <address math> ; br"""
        # start of the block holding the br
        s = br_pc
        while s - 4 >= entry and br_pc - (s - 4) <= 4 * 12 and self.lift(s - 4).kind in ('op', 'asm'):
            s -= 4
        for g in range(entry, end, 4):
            w = self.word(g)
            if (w & 0xFF000010) != 0x54000000 or bits(w, 0, 4) not in (9, 3):
                continue
            t = g + sext(bits(w, 5, 19), 19) * 4
            if t != s:
                continue
            cw = self.word(g - 4) if g - 4 >= entry else 0
            if (cw & 0x7F80001F) != 0x7100001F or bits(cw, 22, 1):
                continue
            limit = bits(cw, 10, 12)
            count = limit + 1 if bits(w, 0, 4) == 9 else limit
            if count <= 0 or count > 4096:
                continue
            return self._emulate_table(br_pc, entry, end, s, bits(cw, 5, 5), count, s)
        return None

    def _jump_table_fallthrough(self, br_pc, entry, end):
        rn = bits(self.word(br_pc), 5, 5)
        # find the guarding b.hi / b.hs and its cmp, scanning backwards
        a = br_pc - 4
        guard = cmp = None
        while a >= entry and br_pc - a <= 4 * 16:
            w = self.word(a)
            if (w & 0xFF000010) == 0x54000000 and bits(w, 0, 4) in (8, 2):
                guard = a
                break
            if self.lift(a).kind in ('b', 'bl', 'blr', 'br', 'ret', 'trap'):
                return None
            a -= 4
        if guard is None:
            return None
        a = guard - 4
        while a >= entry and guard - a <= 4 * 8:
            w = self.word(a)
            # SUBS (imm) with Rd = zr, i.e. CMP #imm
            if (w & 0x7F80001F) == 0x7100001F:
                cmp = a
                break
            if self.lift(a).kind != 'op':
                return None
            a -= 4
        if cmp is None:
            return None
        w = self.word(cmp)
        if bits(w, 22, 1):
            return None
        limit = bits(w, 10, 12)
        count = limit + 1 if bits(self.word(guard), 0, 4) == 8 else limit
        if count <= 0 or count > 4096:
            return None
        idx = bits(w, 5, 5)
        # window start: back from cmp to the first control-flow instruction
        start = cmp
        while start - 4 >= entry and cmp - (start - 4) <= 4 * 12 and self.lift(start - 4).kind in ('op', 'asm'):
            start -= 4
        idx_regs = self._index_regs(start, cmp, idx)
        mu = self.emu()
        targets = []

        def step_to(frm, to):
            # single-step: Unicorn's `until` is unreliable mid translation-block
            pc = frm
            for _ in range(64):
                if pc == to:
                    return True
                mu.emu_start(pc, 0, count=1)
                pc = mu.reg_read(A.UC_ARM64_REG_PC)
            return False

        try:
            for i in range(count):
                for r in range(29):
                    mu.reg_write(A.UC_ARM64_REG_X0 + r, SCRATCH_MEM + 0x80000)
                mu.reg_write(A.UC_ARM64_REG_SP, SCRATCH_MEM + 0x80000)
                # replay address materialization (ADRP/ADR/ADD-imm) from the function entry, so table
                # bases computed before loops or branches are known
                a2 = entry
                while a2 < start:
                    w2 = self.word(a2)
                    if (w2 & 0x1F000000) == 0x10000000 or (w2 & 0xFF800000) == 0x91000000:
                        mu.emu_start(a2, 0, count=1)
                    a2 += 4
                if not step_to(start, cmp):
                    return None
                self._set_index(mu, idx_regs, i)
                if not step_to(cmp, br_pc):
                    return None
                t = mu.reg_read(A.UC_ARM64_REG_X0 + rn if rn < 29 else
                                (A.UC_ARM64_REG_X29 if rn == 29 else A.UC_ARM64_REG_X30))
                if not (entry <= t < end) or t % 4:
                    return None
                targets.append(t)
        except uc.UcError:
            return None
        return sorted(set(targets))

    # ------------------------------------------------------------ functions

    def computed_target(self, br_pc, entry):
        """True if the br register comes from address arithmetic (a table) rather than a load."""
        rn = bits(self.word(br_pc), 5, 5)
        a = br_pc - 4
        while a >= entry and br_pc - a <= 4 * 16:
            w = self.word(a)
            if self.lift(a).kind not in ('op', 'asm'):
                return False
            if (w & 31) == rn:
                if (w & 0x1F000000) == 0x0B000000:  # ADD/SUB (shifted or extended register)
                    return True
                if (w & 0x9F000000) == 0x10000000:  # ADR
                    return True
                return False
            a -= 4
        return False

    def scan(self, entry, end):
        """Collect labels and external entries referenced by a function."""
        labels, ext, tables = {entry}, set(), {}
        terminated = False
        for a in range(entry, end, 4):
            ins = self.lift(a)
            if ins.kind in ('b', 'bcond'):
                t = ins.target
                if entry <= t < end:
                    labels.add(t)
                elif self.in_text(t):
                    ext.add(t)
            elif ins.kind == 'bl':
                if self.in_text(ins.target):
                    ext.add(ins.target)
            elif ins.kind == 'br':
                jt = self.jump_table(a, entry, end)
                if jt:
                    tables[a] = jt
                    labels.update(jt)
                    self.stats['jumptables'] += 1
                elif self.computed_target(a, entry):
                    # unresolved table jump: allow jumping to any instruction of the function
                    tables[a] = 'all'
                    self.stats['br_all_labels'] += 1
                else:
                    self.stats['br_dispatch'] += 1
            terminated = ins.kind in ('b', 'br', 'ret', 'trap')
        if not terminated and end < self.hi:
            ext.add(end)
        return labels, ext, tables

    def render_single(self, ins, a, jump, refs):
        """C for one lifted instruction (no batching); used for patch variants."""
        k = ins.kind
        if k == 'asm':
            return [emit_asm_batch([ins.asm])]
        if k in ('op', 'trap'):
            return [ins.code]
        if k == 'b':
            return [jump(ins.target)]
        if k == 'bcond':
            return [f'if ({ins.cond}) {{ {jump(ins.target)} }}']
        if k == 'bl':
            t = ins.target
            if self.in_text(t):
                refs.add(t)
                return [f'c->x[30] = {hx(a + 4)}; {fname(t)}(c);']
            return [f'c->x[30] = {hx(a + 4)}; c->pc = {hx(t)}; rt_dispatch(c);']
        if k == 'blr':
            return [f'c->pc = {ins.target}; c->x[30] = {hx(a + 4)}; rt_dispatch(c);']
        if k == 'br':
            return [f'c->pc = {ins.target}; __attribute__((musttail)) return rt_dispatch(c);']
        if k == 'ret':
            return ['return;']
        raise Unsupported(k)

    def emit_function(self, entry, end, labels, tables, hle):
        out = [f'void {fname(entry)}(Cpu *c) {{']
        if entry in hle:
            out.append(f'    {sanitize(hle[entry])}(c);')
            out.append('}')
            return out
        out.append(f'    FN_ENTER({hx(entry)});')
        if entry - self.base in D3_ENTRY:  # (Diablo III mods: the runtime may answer the whole function - hle/d3_mods.c)
            out.append(f'    if (d3_mods_fn(c, {hx(entry)})) return;')
        batch = []
        refs = set()

        def flush():
            if batch:
                out.append('    ' + emit_asm_batch(batch))
                batch.clear()

        def jump(t):
            if entry <= t < end:
                return f'goto L_{t:x};'
            if not self.in_text(t):
                return f'c->pc = {hx(t)}; __attribute__((musttail)) return rt_dispatch(c);'
            refs.add(t)
            return f'__attribute__((musttail)) return {fname(t)}(c);'

        # Functions with a jump the generator couldn't resolve ('all') get the all-instruction fallback: a label on every
        # instruction and a switch over them. It used to go to every function with a jump table, resolved or not; for
        # LLVM that made the function one huge loop - main+0x1c9b40 (Character Details' stat list, 3880 labels for one
        # resolved 5-case table) took ~45 min to compile on a laptop, 2.6 s without it (work/install_speed/proposal.md).
        # Unconfirmed tables (emulation only, see jump_table) keep it too. A function whose tables were all read from the
        # image has none: a table's default reports the miss (rt_table_miss) before the dispatcher.
        all_labels = any(v == 'all' for v in tables.values()) or any(a in self.unconfirmed for a in tables)
        if all_labels:
            labels = set(range(entry, end, 4))
        rando_here = [a for a in range(entry, end, 4) if a - self.base in RANDO_CODE]
        if rando_here:
            labels = set(labels)
            for a in rando_here:
                for w in RANDO_CODE[a - self.base]:
                    if isinstance(w, tuple):
                        continue
                    v = self.lifter.lift(w, a)
                    if v.kind in ('b', 'bcond') and isinstance(v.target, int) and entry <= v.target < end:
                        labels.add(v.target)
        hooks_here = [a for a in range(entry, end, 4) if a in HOOKS]
        if hooks_here:  # (a hook's jump targets need their labels)
            labels = set(labels)
            for a in hooks_here:
                for t in HOOKS[a][1]:
                    if not entry <= t < end:
                        raise ValueError(f'hook {a:#x}: target {t:#x} is outside its function')
                    labels.add(t)
        last = None
        for a in range(entry, end, 4):
            ins = self.lift(a)
            if a in labels:
                flush()
                out.append(f'L_{a:x}:;')
            if a - self.base in RANDO_CODE:  # randomizer patch site: the active seed picks the instruction
                flush()
                out.append(f'    {{ extern uint32_t {VARIANT_FN}(uint64_t); uint32_t rw = {VARIANT_FN}({hx(a)});')
                first = True
                for w in RANDO_CODE[a - self.base]:
                    if isinstance(w, tuple):  # (Diablo III mods: C written by hand, picked by its number - d3_gen_patch.py)
                        code = w[1]
                        w = w[0]
                    else:
                        code = ' '.join(self.render_single(self.lifter.lift(w, a), a, jump, refs))
                    out.append(f'    {"if" if first else "else if"} (rw == {hx(w)}) {{ ' + code + ' }')
                    first = False
                out.append('    else { ' + ' '.join(self.render_single(ins, a, jump, refs)) + ' } }')
                last = 'op'
                continue
            if a in HOOKS:  # hook site (tools/patches.py HOOKS): the runtime decides, the instruction stays as it is
                flush()
                word, targets, _ = HOOKS[a]
                w = struct.unpack_from('<I', self.nso.image, a - self.base)[0]
                if w != word:
                    raise ValueError(f'hook {a:#x}: instruction {w:#010x}, expected {word:#010x}')
                body = ' '.join(self.render_single(ins, a, jump, refs))
                jumps = ' '.join(f'else if (h_ == {k + 2}) goto L_{t:x};' for k, t in enumerate(targets))
                out.append(f'    {{ int h_ = rt_hook(c, {hx(a)}); if (h_ == 0) {{ {body} }} {jumps} }}'
                           f'  /* {a:#x}: hook (runtime/hle/hooks.c) */')
                last = 'op'
                continue
            if a in PATCHES:  # hand-written replacement for one instruction (tools/patches.py)
                flush()
                out.append('    ' + PATCHES[a](self, a))
                last = 'op'
                continue
            k = ins.kind
            if k == 'asm':
                if len(batch) >= 24:
                    flush()
                batch.append(ins.asm)
                try:
                    emit_asm_batch(batch)
                except Unsupported:
                    batch.pop()
                    flush()
                    batch.append(ins.asm)
                last = k
                continue
            flush()
            if k == 'op' or k == 'trap':
                out.append('    ' + ins.code)
            elif k == 'b':
                out.append('    ' + jump(ins.target))
            elif k == 'bcond':
                out.append(f'    if ({ins.cond}) {{ {jump(ins.target)} }}')
            elif k == 'bl':
                t = ins.target
                if self.in_text(t):
                    refs.add(t)
                    out.append(f'    c->x[30] = {hx(a + 4)}; {fname(t)}(c);')
                else:
                    out.append(f'    c->x[30] = {hx(a + 4)}; c->pc = {hx(t)}; rt_dispatch(c);')
            elif k == 'blr':
                out.append(f'    c->pc = {ins.target}; c->x[30] = {hx(a + 4)}; rt_dispatch(c);')
            elif k == 'br':
                jt = tables.get(a)
                if jt == 'all':
                    out.append(f'    c->pc = {ins.target}; goto L_dispatch;')
                    continue
                if jt:
                    cases = ' '.join(f'case {hx(t)}: goto L_{t:x};' for t in jt)
                    out.append(f'    switch ({ins.target}) {{ {cases} default: break; }}')
                    if all_labels:
                        # (an unconfirmed table's miss is logged too: the fallback then takes it where it goes)
                        miss = f'rt_table_miss(c, {hx(a)}); ' if a in self.unconfirmed else ''
                        out.append(f'    c->pc = {ins.target}; {miss}goto L_dispatch;')
                    else:
                        out.append(f'    c->pc = {ins.target}; rt_table_miss(c, {hx(a)}); '
                                   f'__attribute__((musttail)) return rt_dispatch(c);')
                    continue
                out.append(f'    c->pc = {ins.target}; __attribute__((musttail)) return rt_dispatch(c);')
            elif k == 'ret':
                out.append('    return;')
            last = k
        flush()
        if last not in ('b', 'br', 'ret', 'trap'):
            out.append('    ' + jump(end) if end < self.hi else f'    rt_udf(c, {hx(end)});')
        if all_labels:
            # The fallback jump re-enters the function at its top (RESUME, put in after the patches by
            # write_if_changed): pc tagged with bit 63, tail call through a pointer LLVM can't see through, then the
            # switch over every instruction. Same jumps as a switch here at the bottom, but no loop around the whole
            # function: with the switch here, LLVM's loop passes took ~40 min at -O1 on PCRE compile (main+0x217b0,
            # 15388 instructions). The body has no locals of its own (all state is in c), so a new frame is the same.
            out.append('L_dispatch:')
            out.append(f'    {{ void (*volatile re_)(Cpu *) = {fname(entry)}; c->pc |= 1ull << 63; '
                       f'__attribute__((musttail)) return re_(c); }}')
            cases = ' '.join(f'case {hx(t)}: goto L_{t:x};' for t in range(entry, end, 4))
            RESUME[fname(entry)] = (
                f'    if (__builtin_expect(c->pc >> 63, 0)) {{  /* re-entry from L_dispatch (gen.py) */\n'
                f'        c->pc &= ~(1ull << 63);\n'
                f'        switch (c->pc) {{ {cases} default: break; }}\n'
                f'        __attribute__((musttail)) return rt_dispatch(c);\n'
                f'    }}\n')
        out.append('}')
        self._refs = refs
        return out


# tools/patches.py, for the main module only (its sites are main addresses): loaded in main() once the game version
# is known from the NSO's build ID (tools/game_addresses.py; an unknown build ID stops the generator)
HOOKS, PATCHES = {}, {}

# Diablo III: Eternal Collection 2.7.7 (update v1441792) main program build ID
D3_MAIN_BUILD_ID = '2607A74F5DF7754CC0357B5DF7E496931355D8CA'

import json as _json
import os as _os
_rv = _os.path.join(_os.path.dirname(_os.path.abspath(__file__)), 'rando', 'patch_variants.json')
RANDO_CODE = {}
VARIANT_FN = 'rando_word'  # (the runtime function that picks a variant: Diablo III's mods use d3_mods_word)
D3_ENTRY = set()  # (Diablo III: functions whose entry asks d3_mods_fn first)
if _os.path.exists(_rv):
    for _a, _ws in _json.load(open(_rv))['code'].items():
        RANDO_CODE[int(_a, 16)] = [int(_w, 16) for _w in _ws]


D3_PATCH = None  # (Diablo III: tools/d3_gen_patch.py, applied to each chunk as it is written)


RESUME = {}  # function name -> its fallback's re-entry switch, first thing in the function (emit_function)


def write_if_changed(path, text):
    """Leaves unchanged chunks untouched so make only recompiles what a patch affected."""
    if D3_PATCH and path.endswith('.c'):
        text = D3_PATCH.apply_text(os.path.basename(path), text)
    if path.endswith('.c'):  # (after the patches: their anchors are the function's first lines as emitted)
        for fn in re.findall(r'^void (f_[0-9a-f]+)\(Cpu \*c\) \{$', text, re.M):
            if fn in RESUME:
                head = f'void {fn}(Cpu *c) {{\n'
                if text.count(head) != 1:
                    raise ValueError(f'resume: {fn} not found once')
                text = text.replace(head, head + RESUME.pop(fn))
    try:
        with open(path) as f:
            if f.read() == text:
                return
    except FileNotFoundError:
        pass
    with open(path, 'w') as f:
        f.write(text)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('name')
    ap.add_argument('nso')
    ap.add_argument('base', type=lambda s: int(s, 0))
    ap.add_argument('outdir')
    ap.add_argument('--hle')
    ap.add_argument('--chunk', type=int, default=1500)  # functions per file at most
    ap.add_argument('--chunk-bytes', type=int, default=1500000)  # and about this much C (even compile times)
    ap.add_argument('--big-fn', type=int, default=100000)  # bytes of C from which a function gets its own file
    # Diablo III: files are cut by guest code bytes instead (C size moves with every patch, so a file boundary - and
    # everything after it - moved and players recompiled far more than the patched functions; work/install_speed)
    ap.add_argument('--chunk-guest', type=int, default=96 * 1024)  # about this much guest code per file
    ap.add_argument('--big-fn-guest', type=int, default=6400)  # guest bytes from which a function gets its own file
    ap.add_argument('--limit', type=int, default=0)
    ap.add_argument('--simd', choices=('asm', 'c'),
                    default='asm' if platform.machine().lower() in ('arm64', 'aarch64') else 'c')
    args = ap.parse_args()

    t0 = time.time()
    m = Module(args.name, args.nso, args.base, args.simd)
    d3 = args.name == 'main' and m.nso.build_id.upper().startswith(D3_MAIN_BUILD_ID)
    if d3:  # Diablo III: no Link's Awakening address table or patches; its own small ones (d3_gen_patch.py)
        global D3_PATCH, RANDO_CODE, VARIANT_FN, D3_ENTRY
        version = None
        import d3_gen_patch
        D3_PATCH = d3_gen_patch
        # mods (hle/d3_mods.c): switchable instruction variants (the randomizer's mechanism, not its Link's Awakening
        # sites) and function entries; every original word is checked, so a wrong address stops here
        RANDO_CODE, VARIANT_FN, D3_ENTRY = {}, 'd3_mods_word', set(d3_gen_patch.MOD_ENTRIES)
        for off, (orig, alts) in d3_gen_patch.MOD_VARIANTS.items():
            w = m.nso.u32(off)
            if w != orig:
                sys.exit(f'{args.name}: mod site main+{off:#x} is {w:#010x}, expected {orig:#010x}')
            RANDO_CODE[off] = alts
        print(f'{args.name}: Diablo III (build {m.nso.build_id[:16]}), Diablo III patches', file=sys.stderr)
    elif args.name == 'main':
        global HOOKS, PATCHES
        import game_addresses
        try:
            version = game_addresses.select_build_id(m.nso.build_id)
        except game_addresses.UnknownGameVersion as e:
            sys.exit(f'{args.name}: {e}')
        import patches
        HOOKS, PATCHES = patches.HOOKS, patches.PATCHES
        label, build_id = game_addresses.VERSIONS[version]
        print(f'{args.name}: game version {label} (build {build_id[:16]}), address table {version}', file=sys.stderr)
    starts = m.boundaries()
    hle = {}
    if args.hle and os.path.exists(args.hle):
        want = {l.strip() for l in open(args.hle) if l.strip() and not l.startswith('#')}
        for name, info, shndx, value, size in m.nso.syms:
            if shndx and name in want:
                hle[args.base + value] = name

    # Partition text into functions; any branch/call target outside its function becomes a new
    # boundary (splitting the containing function) until a fixpoint is reached.
    start_set = set(starts)
    for i, w in enumerate(m.words):
        if (w & 0xFC000000) == 0x94000000:
            t = m.lo + i * 4 + sext26(w) * 4
            if m.in_text(t):
                start_set.add(t)
    # Code addresses materialized in registers (callbacks, vtables built at runtime): ADR, or
    # ADRP followed shortly by ADD on the same register.
    adrp_regs = {}
    for i, w in enumerate(m.words):
        pc = m.lo + i * 4
        if (w & 0x9F000000) == 0x10000000:  # ADR
            imm = ((w >> 5) & 0x7FFFF) << 2 | ((w >> 29) & 3)
            if imm & (1 << 20):
                imm -= 1 << 21
            if m.in_text(pc + imm):
                start_set.add(pc + imm)
        elif (w & 0x9F000000) == 0x90000000:  # ADRP
            imm = ((w >> 5) & 0x7FFFF) << 2 | ((w >> 29) & 3)
            if imm & (1 << 20):
                imm -= 1 << 21
            adrp_regs[w & 31] = ((pc & ~0xFFF) + (imm << 12), i)
        elif (w & 0xFFC00000) == 0x91000000:  # ADD (imm, 64-bit, no shift)
            rn, rd = (w >> 5) & 31, w & 31
            if rn in adrp_regs and i - adrp_regs[rn][1] <= 8:
                t = adrp_regs[rn][0] + ((w >> 10) & 0xFFF)
                if m.in_text(t):
                    start_set.add(t)
    scanned = {}
    rounds = 0
    while True:
        rounds += 1
        order = sorted(start_set)
        new = set()
        for i, a in enumerate(order):
            end = order[i + 1] if i + 1 < len(order) else m.hi
            key = (a, end)
            if key not in scanned:
                scanned[key] = m.scan(a, end)
            new |= scanned[key][1] - start_set
        if not new:
            break
        start_set |= new
    entries = {}
    for i, a in enumerate(order):
        end = order[i + 1] if i + 1 < len(order) else m.hi
        labels, ext, tables = scanned[(a, end)]
        entries[a] = (end, labels, tables)
    print(f'{args.name}: {len(starts)} boundaries, {len(entries)} functions, {rounds} rounds, {dict(m.stats)}, '
          f'{time.time() - t0:.0f}s', file=sys.stderr)

    os.makedirs(args.outdir, exist_ok=True)
    order = sorted(entries)
    if args.limit:
        order = order[:args.limit]
    nchunks = 0
    ci = 0
    pending = None  # (address, lines, refs) of a big function that starts the next file
    while ci < len(order) or pending:
        body, refs, size, fns = [], set(), 0, []
        gsize = 0
        by_guest = d3
        while (pending or ci < len(order)) and len(fns) < args.chunk and (
                gsize < args.chunk_guest if by_guest else size < args.chunk_bytes):
            if pending:
                a, lines, r = pending
                pending = None
            else:
                a = order[ci]
                ci += 1
                end, labels, tables = entries[a]
                lines = m.emit_function(a, end, labels, tables, hle)
                r = getattr(m, '_refs', set())
                m._refs = set()
            n = sum(len(l) + 1 for l in lines)
            g = entries[a][0] - a
            big = g > args.big_fn_guest if by_guest else n > args.big_fn
            if big and fns:  # (a big function gets a file of its own: they compile in parallel)
                pending = (a, lines, r)
                break
            body += lines
            size += n
            gsize += g
            fns.append(a)
            refs |= r
            if big:
                break
        path = os.path.join(args.outdir, f'{args.name}_{nchunks:03d}.c')
        text = ['#include "cpu.h"\n' + ('#include "simd.h"\n' if m.lifter.sc else '')]
        if any(a - m.base in D3_ENTRY for a in fns):
            text.append('int d3_mods_fn(Cpu *c, uint64_t addr);\n')
        text += [f'void {fname(r)}(Cpu *c);\n' for r in sorted(refs)]
        text += [f'void {sanitize(hle[a])}(Cpu *c);\n' for a in sorted(set(hle) & set(fns))]
        text += ['\n'.join(body), '\n']
        write_if_changed(path, ''.join(text))
        nchunks += 1
        # (the start screen's setup reads these for its progress bar: runtime/gamebuild.c)
        print(f'{args.name}: progress {ci}/{len(order)} files {nchunks}', file=sys.stderr, flush=True)
    if RESUME:
        raise ValueError(f'resume: not put in: {sorted(RESUME)[:5]}')
    for fn in os.listdir(args.outdir):  # an earlier run's extra chunks
        mm = re.fullmatch(re.escape(args.name) + r'_(\d{3})\.c', fn)
        if mm and int(mm.group(1)) >= nchunks:
            os.remove(os.path.join(args.outdir, fn))
    import io
    with io.StringIO() as f:
        f.write('#include "cpu.h"\n')
        for a in order:
            f.write(f'void {fname(a)}(Cpu *c);\n')
        f.write(f'const uint64_t {args.name}_fn_addrs[] = {{\n')
        f.write(',\n'.join(hx(a) for a in order))
        f.write('};\n')
        f.write(f'const GuestFn {args.name}_fn_ptrs[] = {{\n')
        f.write(',\n'.join(fname(a) for a in order))
        f.write('};\n')
        f.write(f'const uint64_t {args.name}_fn_count = {len(order)};\n')
        write_if_changed(os.path.join(args.outdir, f'{args.name}_table.c'), f.getvalue())
    if d3:
        D3_PATCH.check_applied()
        write_if_changed(os.path.join(args.outdir, 'main_build_id.txt'), D3_MAIN_BUILD_ID + '\n')
    elif args.name == 'main':  # (what this code was generated from: the Makefile's game code library id, GAMELIB_BUILD_ID)
        write_if_changed(os.path.join(args.outdir, 'main_build_id.txt'), game_addresses.VERSIONS[version][1] + '\n')
    print(f'{args.name}: wrote {nchunks} chunks, {time.time() - t0:.0f}s total', file=sys.stderr)


if __name__ == '__main__':
    main()
