"""Disassemble the motion-program library (RULES.PRG block 2) - ISOVGA 0080:5E26."""
import struct,sys
sys.path.insert(0,__file__.rsplit('/',1)[0]); import rules
SUB=['anim','fwd2','fwd4','back2','turnA','turnB','up1','up2','down1','down2','fwd3']
def fmt(w):
    hi,lo=w>>8,w&0xff; op=hi>>4; n=hi&15
    if op==0: return f'{SUB[n] if n<len(SUB) else "sub%d"%n}(B[{lo}])'
    if op==1: return f'face{n&3}(B[{lo}])'
    if op==10: return f'follow loop-{n}'
    if op==11: return f'sound {lo}'
    if op==12: return f'walkto loop-{n}'
    if op==13: return f'ability {lo:#x}'
    if op==14: return f'repeat {lo&15 or lo} back {n}' if lo else f'jump back {n}'
    if op==15: return 'end'
    return f'nop{op}({w:#06x})'
def programs(blk):
    ws=struct.unpack('<%dH'%(len(blk)//2),blk); cur=[]; out=[]
    for w in ws:
        if w==0xffff: out.append(cur); cur=[]
        else: cur.append(w)
    return out
if __name__=='__main__':
    P=rules.parse(open(sys.argv[1],'rb').read())
    for i,p in enumerate(programs(P['blk2176'])): print(f'{i:3d}: '+'; '.join(fmt(w) for w in p))
