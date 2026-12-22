"""Classify rule-VM condition/action handlers by the operands they read (ISOVGA tables 670A/676E)."""
import struct,sys,capstone as C
img=open(sys.argv[1],'rb').read()
md=C.Cs(C.CS_ARCH_X86,C.CS_MODE_16)
w=lambda o: struct.unpack('<H',img[0x800+o:0x802+o])[0]
NAMED={0x6aa2:'C',0x6ae3:'L',0x77cc:'W'}
memo={}
def ins_at(off):
    return next(md.disasm(img[0x800+off:0x800+off+16],off),None)
CACHE={}
def paths(off,depth=0,stack=frozenset()):
    """set of operand signatures over all paths from off to ret (memoised per address)"""
    if (off,depth) in CACHE: return CACHE[(off,depth)]
    if off in stack: return {''}
    stack=stack|{off}
    i=ins_at(off)
    if i is None: return {'?'}
    m,o=i.mnemonic,i.op_str; nxt=off+i.size; sig=''
    dst=o.split(',')[0].strip()
    if 'es:[di]' in o and m in('mov','cmp','add','sub','and','or','test','xchg') and dst in('ax','bx','cx','dx','si','bp','al','ah','bl','cl','dl','dh','bh','ch'):
        sig='w'
    if m=='call' and o.startswith('0x'):
        t=int(o,16)
        if t in NAMED: sig+=NAMED[t]
        elif depth<2:
            sub=paths(t,depth+1)
            sub={x for x in sub if x!='?'} or {''}
            sig+=next(iter(sub)) if len(sub)==1 else '{'+'|'.join(sorted(sub))+'}'
    if m in('ret','retf','iret'): r={sig}
    elif m=='jmp' and o.startswith('0x'): r={sig+x for x in paths(int(o,16),depth,stack)}
    elif m=='jmp': r={sig+'<ind>'}
    elif (m.startswith('j') or m.startswith('loop')) and o.startswith('0x'):
        r={sig+x for x in paths(int(o,16),depth,stack)|paths(nxt,depth,stack)}
    else: r={sig+x for x in paths(nxt,depth,stack)}
    if len(r)>12: r=set(sorted(r,key=len)[:6]+sorted(r,key=len)[-6:])
    CACHE[(off,depth)]=r
    return r
for name,base,n in (('cond',0x670a,50),('act',0x676e,102)):
    for k in range(n):
        h=w(base+2*k)
        try: p=paths(h)
        except RecursionError: p={'recursion'}
        p={x.replace('*loop*','') for x in p}
        print(f'{name}{k:3d} @{h:04x}: '+' | '.join(sorted(p)))
