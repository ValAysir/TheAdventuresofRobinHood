"""Static recompiler: ISOVGA.EXE (unpacked, 16-bit real mode) -> C++.

Every routine reachable from the entry point, the interrupt handlers and the
jump tables becomes a C++ function f_XXXX(Cpu&) operating on emulated
registers and a flat 1 MB memory. Hardware access (int, in/out, far calls to
the sound driver) is routed to the Cpu's host hooks. See docs/RECOMP.md.

usage:
  recomp.py ISOVGA.EXE entries.txt out_dir                       (main program)
  recomp.py FILE.OVL - out_dir --module NAME --entries 0[,..]     (driver overlay
            loaded at offset 0 of its own segment) [--computed AT=T1,T2,..]
"""
import struct, sys, os, re
import capstone as C
from capstone import x86

def unpack(exe):
    hdr = struct.unpack('<2sHHHHHHHHHHH', exe[:24])
    lastp, np_, hparas, cs = hdr[1], hdr[2], hdr[4], hdr[11]
    img = bytearray(exe[hparas * 16:(np_ - 1) * 512 + (lastp or 512)])
    h = img[cs * 16:]
    rip, rcs, mem, esz, rsp, rss, dlen, skip, sig = struct.unpack('<8H2s', h[:18])
    assert sig == b'RB', 'not EXEPACK'
    src = cs * 16 - (skip - 1) * 16
    buf = bytearray(max(dlen * 16, src)); buf[:src] = img[:src]; dst = dlen * 16
    for _ in range(16):
        if buf[src - 1] == 0xFF: src -= 1
        else: break
    while True:
        cmd = buf[src - 1]; n = buf[src - 3] | (buf[src - 2] << 8); src -= 3
        if cmd & 0xFE == 0xB0:
            b = buf[src - 1]; src -= 1; dst -= n; buf[dst:dst + n] = bytes([b]) * n
        else:
            src -= n; dst -= n; buf[dst:dst + n] = bytes(buf[src:src + n])
        if cmd & 1: break
    return bytes(buf)

import argparse
ap = argparse.ArgumentParser()
ap.add_argument('image'); ap.add_argument('entries'); ap.add_argument('out')
ap.add_argument('--module', default='')
ap.add_argument('--computed', action='append', default=[])
ap.add_argument('--extra-entries', default='')
ap.add_argument('--check-stack', action='store_true', help='debug: verify SP after every call')
ap.add_argument('--hooks', default='', help='comma-separated addresses that call Host::hook before executing')
ARGS = ap.parse_args()
IMG = open(ARGS.image, 'rb').read()
if IMG[:2] == b'MZ':
    IMG = unpack(IMG)
OUT = ARGS.out
MAIN = not ARGS.module
CS = 0x80 if MAIN else 0          # linear base of the code segment in IMG = CS*16
P = 'f_' if MAIN else ARGS.module + '_'               # function prefix
DISPATCH = 'dispatch' if MAIN else ARGS.module + '_dispatch'
HAS = 'hasFunction' if MAIN else ARGS.module + '_has'
FILEBASE = 'recomp' if MAIN else 'recomp_' + ARGS.module
HOOKS = {int(h, 16) for h in ARGS.hooks.split(',') if h}
COMPUTED = {}
for spec in ARGS.computed:
    at, ts = spec.split('=')
    COMPUTED[int(at, 16)] = [int(t, 16) for t in ts.split(',')]
md = C.Cs(C.CS_ARCH_X86, C.CS_MODE_16)
md.detail = True

_cache = {}
def ins_at(off):
    off &= 0xFFFF
    if off not in _cache:
        lin = CS * 16 + off
        _cache[off] = next(md.disasm(IMG[lin:lin + 16], off), None)
    return _cache[off]

def w16(o):
    return struct.unpack('<H', IMG[CS * 16 + o:CS * 16 + o + 2])[0]

# ---------------------------------------------------------------- discovery
entries = set()
if MAIN:
    for tok in open(ARGS.entries).read().split():
        s, o = tok.split(':')
        if int(s, 16) == CS:
            entries.add(int(o, 16))
    entries.add(0x23BB)
    for base, n in ((0x670A, 50), (0x676E, 102), (0x5E06, 16)):
        for k in range(n):
            entries.add(w16(base + 2 * k))
    for k in range(11):
        entries.add(w16(0x5E9A + 2 * k))
for tok in ARGS.extra_entries.split(','):
    if tok: entries.add(int(tok, 16))

WARN = []
funcs = {}
todo = sorted(entries)
while todo:
    f = todo.pop()
    if f in funcs:
        continue
    body = {}
    stack = [f]
    while stack:
        a = stack.pop()
        while a not in body:
            i = ins_at(a)
            if i is None:
                WARN.append(f'undecodable {a:04x} in f_{f:04x}')
                break
            body[a] = i
            m = i.mnemonic
            nxt = (a + i.size) & 0xFFFF
            ops = i.operands
            if m == 'call' and ops[0].type == x86.X86_OP_IMM:
                t = ops[0].imm & 0xFFFF
                if t not in funcs:
                    todo.append(t)
            if m == 'lcall' and ops and ops[0].type == x86.X86_OP_IMM:
                seg, off = [int(x, 16) for x in i.op_str.split(',')]
                if MAIN and seg == CS and off not in funcs:
                    todo.append(off)
            if m in ('ret', 'retf', 'iret', 'hlt'):
                break
            if m == 'jmp':
                if ops[0].type == x86.X86_OP_IMM:
                    a = ops[0].imm & 0xFFFF
                    continue
                if a in COMPUTED:
                    stack.extend(COMPUTED[a])
                break  # indirect: tail dispatch
            if m.startswith('j') or m.startswith('loop'):
                stack.append(ops[0].imm & 0xFFFF)
            # 'mov sp, [0x214a]; jmp 23fd' is the quit path: stop there
            if m == 'mov' and i.op_str == 'sp, word ptr [0x214a]':
                break
            a = nxt
    funcs[f] = body

# ---------------------------------------------------------------- operands
R16 = {'ax', 'bx', 'cx', 'dx', 'si', 'di', 'bp', 'sp'}
R8 = {'al': ('ax', 'l'), 'ah': ('ax', 'h'), 'bl': ('bx', 'l'), 'bh': ('bx', 'h'),
      'cl': ('cx', 'l'), 'ch': ('cx', 'h'), 'dl': ('dx', 'l'), 'dh': ('dx', 'h')}
SEGS = {'es', 'cs', 'ss', 'ds'}

def regname(i, r):
    return i.reg_name(r)

def ea(i, op):
    """(segment expr, offset expr) for a memory operand"""
    mem = op.mem
    parts = []
    base = regname(i, mem.base) if mem.base else None
    idx = regname(i, mem.index) if mem.index else None
    if base: parts.append(f'c.{base}')
    if idx: parts.append(f'c.{idx}')
    if mem.disp or not parts: parts.append(f'0x{mem.disp & 0xFFFF:x}')
    off = 'uint16_t(' + ' + '.join(parts) + ')'
    if mem.segment:
        seg = 'c.' + regname(i, mem.segment)
    elif base == 'bp':
        seg = 'c.ss'
    else:
        seg = 'c.ds'
    return seg, off

def rd(i, op, size=None):
    size = size or op.size
    if op.type == x86.X86_OP_REG:
        n = regname(i, op.reg)
        if n in R8:
            r, p = R8[n]
            return f'c.{r}{p}()'
        return f'c.{n}'
    if op.type == x86.X86_OP_IMM:
        return f'uint{8*size}_t(0x{op.imm & ((1 << (8*size)) - 1):x})'
    seg, off = ea(i, op)
    return f'c.rd{8*size}({seg}, {off})'

def wr(i, op, val, size=None):
    size = size or op.size
    if op.type == x86.X86_OP_REG:
        n = regname(i, op.reg)
        if n in R8:
            r, p = R8[n]
            return f'c.set_{r}{p}(uint8_t({val}));'
        if n in SEGS:
            return f'c.{n} = uint16_t({val});'
        return f'c.{n} = uint16_t({val});'
    seg, off = ea(i, op)
    return f'c.wr{8*size}({seg}, {off}, uint{8*size}_t({val}));'

COND = {
    'je': 'c.zf', 'jne': '!c.zf', 'jb': 'c.cf', 'jae': '!c.cf', 'jbe': '(c.cf || c.zf)', 'ja': '(!c.cf && !c.zf)',
    'jl': '(c.sf != c.of)', 'jge': '(c.sf == c.of)', 'jle': '(c.zf || c.sf != c.of)', 'jg': '(!c.zf && c.sf == c.of)',
    'js': 'c.sf', 'jns': '!c.sf', 'jo': 'c.of', 'jno': '!c.of', 'jcxz': '(c.cx == 0)',
}

ALU = {'add': 'add', 'adc': 'adc', 'sub': 'sub', 'sbb': 'sbb', 'and': 'and_', 'or': 'or_', 'xor': 'xor_'}

def lbl(a):
    return f'L_{a:04x}'

def emit_ins(f, i, body, out):
    m = i.mnemonic
    rep = ''
    if ' ' in m:  # capstone folds rep/repe/repne into the mnemonic
        rep, m = m.split(' ', 1)
        if rep == 'rep' and m[:4] in ('scas', 'cmps'):
            rep = 'repe'
    ops = i.operands
    a = i.address
    nxt = (a + i.size) & 0xFFFF
    E = out.append
    sz = ops[0].size if ops else 0
    if m in ALU:
        r = f'c.{ALU[m]}{8*sz}({rd(i, ops[0])}, {rd(i, ops[1], sz)})'
        E(wr(i, ops[0], r))
    elif m == 'cmp':
        E(f'c.sub{8*sz}({rd(i, ops[0])}, {rd(i, ops[1], sz)});')
    elif m == 'test':
        E(f'c.and_{8*sz}({rd(i, ops[0])}, {rd(i, ops[1], sz)});')
    elif m == 'mov':
        if MAIN and i.op_str == 'sp, word ptr [0x214a]':
            E('throw QuitGame{};')
            return
        E(wr(i, ops[0], rd(i, ops[1], sz)))
    elif m in ('inc', 'dec'):
        E(wr(i, ops[0], f'c.{m}{8*sz}({rd(i, ops[0])})'))
    elif m == 'neg':
        E(wr(i, ops[0], f'c.sub{8*sz}(0, {rd(i, ops[0])})'))
    elif m == 'not':
        E(wr(i, ops[0], f'~{rd(i, ops[0])}'))
    elif m in ('shl', 'sal', 'shr', 'sar', 'rol', 'ror', 'rcl', 'rcr'):
        cnt = rd(i, ops[1], 1) if len(ops) > 1 else '1'
        mm = 'shl' if m == 'sal' else m
        E(wr(i, ops[0], f'c.{mm}{8*sz}({rd(i, ops[0])}, uint8_t({cnt}))'))
    elif m == 'xchg':
        E(f'{{ auto t0 = {rd(i, ops[0])}; auto t1 = {rd(i, ops[1])}; {wr(i, ops[0], "t1")} {wr(i, ops[1], "t0")} }}')
    elif m == 'lea':
        seg, off = ea(i, ops[1])
        E(wr(i, ops[0], off))
    elif m in ('les', 'lds'):
        seg, off = ea(i, ops[1])
        sreg = 'es' if m == 'les' else 'ds'
        E(f'{{ uint16_t o = {off}; uint16_t s = {seg}; {wr(i, ops[0], "c.rd16(s, o)")} c.{sreg} = c.rd16(s, uint16_t(o + 2)); }}')
    elif m == 'push':
        E(f'c.push({rd(i, ops[0])});')
    elif m == 'pop':
        E(wr(i, ops[0], 'c.pop()'))
    elif m == 'pushf':
        E('c.push(c.flags());')
    elif m == 'popf':
        E('c.setFlags(c.pop());')
    elif m == 'cwde':  # capstone's name for cbw in 16-bit mode
        E('c.ax = uint16_t(int16_t(int8_t(c.axl())));')
    elif m == 'cwd':
        E('c.dx = (c.ax & 0x8000) ? 0xFFFF : 0;')
    elif m == 'xlatb':
        E('c.set_axl(c.rd8(c.ds, uint16_t(c.bx + c.axl())));')
    elif m in ('mul', 'imul', 'div', 'idiv') and len(ops) == 1:
        E(f'c.{m}{8*sz}({rd(i, ops[0])});')
    elif m in ('clc', 'stc', 'cld', 'std', 'cli', 'sti', 'cmc'):
        E({'clc': 'c.cf = false;', 'stc': 'c.cf = true;', 'cmc': 'c.cf = !c.cf;', 'cld': 'c.df = false;',
           'std': 'c.df = true;', 'cli': 'c.ifl = false;', 'sti': 'c.ifl = true;'}[m])
    elif m == 'nop':
        pass
    elif m in ('lodsb', 'lodsw', 'stosb', 'stosw', 'movsb', 'movsw', 'scasb', 'scasw', 'cmpsb', 'cmpsw'):
        seg = 'c.ds'
        for op in ops:  # segment override on source
            if op.type == x86.X86_OP_MEM and op.mem.segment and regname(i, op.mem.base) == 'si':
                seg = 'c.' + regname(i, op.mem.segment)
        E(f'c.str_{m}({seg}, StrRep::{rep or "none"});')
    elif m == 'in':
        port = rd(i, ops[1]) if ops[1].type == x86.X86_OP_IMM else 'c.dx'
        if ops[0].size == 1: E(f'c.set_axl(c.host->in8(c, uint16_t({port})));')
        else: E(f'c.ax = c.host->in16(c, uint16_t({port}));')
    elif m == 'out':
        port = rd(i, ops[0]) if ops[0].type == x86.X86_OP_IMM else 'c.dx'
        E(f'c.host->out8(c, uint16_t({port}), c.axl());')
    elif m == 'int':
        E(f'c.host->interrupt(c, 0x{ops[0].imm:x});')
    elif m == 'call':
        if ops[0].type == x86.X86_OP_IMM:
            call = f'c.push(0x{nxt:x}); {P}{ops[0].imm & 0xFFFF:04x}(c);'
        else:
            call = f'c.push(0x{nxt:x}); {DISPATCH}(c, {rd(i, ops[0], 2)});'
        call += ' if (c.unwind) { --c.unwind; return; }'
        if ARGS.check_stack:
            allowed = {0}
            if ops[0].type == x86.X86_OP_IMM:
                tgt = ops[0].imm & 0xFFFF
                allowed = {ins.operands[0].imm if ins.operands else 0 for ins in funcs.get(tgt, {}).values()
                           if ins.mnemonic == 'ret'} or {0}
            cond = ' && '.join(f'c.sp != uint16_t(s0 + {n})' for n in sorted(allowed))
            call = f'{{ const uint16_t s0 = c.sp; {call} if ({cond}) c.stackFault(0x{a:04x}, s0); }}'
        E(call)
    elif m == 'lcall':
        if ops[0].type == x86.X86_OP_IMM:
            seg, off = [int(x, 16) for x in i.op_str.split(',')]
            E(f'c.push(c.cs); c.push(0x{nxt:x}); {P}{off:04x}(c); if (c.unwind) {{ --c.unwind; return; }}')
        else:
            seg, off = ea(i, ops[0])
            E(f'{{ uint16_t o = {off}; uint16_t s = {seg}; c.farCall(c.rd16(s, uint16_t(o + 2)), c.rd16(s, o), 0x{nxt:x}); }} if (c.unwind) {{ --c.unwind; return; }}')
    elif m in ('ret', 'retf'):
        # If SP is above the entry SP the routine discarded its own return
        # address (e.g. 0080:7540 'pop ax; ret'): this RET then returns to the
        # caller's caller, so ask the caller to return too (Cpu::unwind).
        n = ops[0].imm if ops else 0
        pops = 'c.pop();' if m == 'ret' else 'c.pop(); c.pop();'
        adj = f' c.sp += {n};' if n else ''
        E(f'if (c.sp != entrySp) ++c.unwind; {pops}{adj} return;')
    elif m == 'iret':
        E('c.pop(); c.pop(); c.setFlags(c.pop()); return;')
    elif m == 'jmp':
        if ops[0].type == x86.X86_OP_IMM:
            t = ops[0].imm & 0xFFFF
            back = '' if t > a else f'c.poll(0x{a:04x}); '
            E(f'{back}goto {lbl(t)};')
        elif a in COMPUTED:
            E(f'switch (uint16_t({rd(i, ops[0], 2)})) {{')
            for t in COMPUTED[a]:
                E(f'  case 0x{t:x}: goto {lbl(t)};')
            E(f'  default: c.badDispatch(uint16_t({rd(i, ops[0], 2)})); return;')
            E('}')
        else:
            E(f'{DISPATCH}(c, {rd(i, ops[0], 2)}); return;  // tail jump (unwind passes through)')
        return
    elif m in COND or m.startswith('loop'):
        t = ops[0].imm & 0xFFFF
        back = '' if t > a else f'c.poll(0x{a:04x}); '
        if m == 'loop': cond = '--c.cx != 0'
        elif m == 'loope': cond = '--c.cx != 0 && c.zf'
        elif m == 'loopne': cond = '--c.cx != 0 && !c.zf'
        else: cond = COND[m]
        E(f'if ({cond}) {{ {back}goto {lbl(t)}; }}')
    elif m == 'hlt':
        E('c.host->halt(c); return;')
    else:
        E(f'c.unimplemented(0x{a:04x}, "{m} {i.op_str}");')
        WARN.append(f'unimplemented {m} {i.op_str} at {a:04x}')
    # fall-through into an instruction that isn't next in emission order
    if m not in ('ret', 'retf', 'iret', 'hlt'):
        out.append(f'@@FALL {nxt}')

def emit_func(f, body):
    lines = [f'void {P}{f:04x}(Cpu& c) {{', '  const uint16_t entrySp = c.sp; (void)entrySp;']
    order = sorted(body)
    # entry first if not lowest
    if order[0] != f:
        lines.append(f'  goto {lbl(f)};')
    targets = set()
    code = []
    for idx, a in enumerate(order):
        i = body[a]
        out = []
        emit_ins(f, i, body, out)
        code.append((a, i, out))
    # resolve fall-through markers
    final = []
    for idx, (a, i, out) in enumerate(code):
        final.append((a, f'  // {a:04x} {i.mnemonic} {i.op_str}'))
        if a in HOOKS:  # hooks fire at the address, wherever its code is inlined
            final.append((a, f'  c.host->hook(c, 0x{a:04x});'))
        for l in out:
            if l.startswith('@@FALL'):
                n = int(l.split()[1])
                nxt_emitted = code[idx + 1][0] if idx + 1 < len(code) else None
                if n != nxt_emitted:
                    final.append((a, f'  goto {lbl(n)};'))
                    targets.add(n)
            else:
                final.append((a, '  ' + l))
                for t in re.findall(r'goto L_([0-9a-f]{4})', l):
                    targets.add(int(t, 16))
    targets.add(f)
    seen_label = set()
    for a, l in final:
        if a in targets and a not in seen_label and l.startswith('  //'):
            lines.append(f'{lbl(a)}:;')
            seen_label.add(a)
        lines.append(l)
    lines.append('}')
    return '\n'.join(lines)

os.makedirs(OUT, exist_ok=True)
names = sorted(funcs)
HDR = FILEBASE.replace('recomp', 'recomp') + '_funcs.h' if not MAIN else 'recomp_funcs.h'
with open(os.path.join(OUT, HDR), 'w') as h:
    h.write('// Generated by tools/recomp.py - do not edit.\n#pragma once\n#include "recomp/cpu.h"\n\nnamespace rh::recomp {\n')
    for f in names:
        h.write(f'void {P}{f:04x}(Cpu& c);\n')
    h.write(f'void {DISPATCH}(Cpu& c, uint16_t target);\nbool {HAS}(uint16_t target);\n}}  // namespace rh::recomp\n')

CHUNK = 60
for k in range(0, len(names), CHUNK):
    with open(os.path.join(OUT, f'{FILEBASE}_{k // CHUNK:02d}.cpp'), 'w') as o:
        o.write(f'// Generated by tools/recomp.py - do not edit.\n#include "{HDR}"\n\nnamespace rh::recomp {{\n\n')
        for f in names[k:k + CHUNK]:
            o.write(emit_func(f, funcs[f]) + '\n\n')
        o.write('}  // namespace rh::recomp\n')

with open(os.path.join(OUT, f'{FILEBASE}_dispatch.cpp'), 'w') as o:
    o.write(f'// Generated by tools/recomp.py - do not edit.\n#include "{HDR}"\n\nnamespace rh::recomp {{\n')
    o.write(f'void {DISPATCH}(Cpu& c, uint16_t t) {{\n  switch (t) {{\n')
    for f in names:
        o.write(f'    case 0x{f:04x}: {P}{f:04x}(c); return;\n')
    o.write('    default: c.badDispatch(t);\n  }\n}\n')
    o.write(f'bool {HAS}(uint16_t t) {{\n  switch (t) {{\n')
    for f in names:
        o.write(f'    case 0x{f:04x}:\n')
    o.write('      return true;\n    default: return false;\n  }\n}\n}  // namespace rh::recomp\n')

tot = sum(len(b) for b in funcs.values())
print(f'{len(funcs)} functions, {tot} instructions emitted (with sharing), '
      f'{len(set(a for b in funcs.values() for a in b))} unique')
for w in sorted(set(WARN)):
    print('WARN', w)
